// User-level behaviour scenarios, one test function per stable case id, one data row per variant:
//
//   timeline.header.resize   timelineHeaderResize
//   search.voice-isolation   searchVoiceIsolation
//   voice.preview.cancel     voicePreviewCancel
//   project.edit.roundtrip   projectEditRoundtrip
//   workspace.switch         workspaceSwitch
//   startup.theme            startupTheme
//   export.cancel            exportCancel
//
// Run one row with `verify.py quick --suite Scenarios --case <function>:<row>`.
//
// The Drift QML module is linked into the drift executable, so this process cannot `import Drift`
// the way the app does. The resize case loads the shipped TrackHeaderResizeHandle.qml,
// TimelineCursorRequest.qml and HandleKnob.qml from the source tree against a Drift module
// registered here: the real AppController as EditorState, the real ThemeManager, ToolCursor and
// DragSession, and a Theme with only the properties those files read, taken line for line from
// Theme.qml.

#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/editor/ExportGadgets.h"
#include "app/editor/PreferencesController.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/SearchIndex.h"
#include "app/editor/WorkspaceStore.h"
#include "app/jobs/audio/VoiceIsolationController.h"
#include "core/base/Time.h"
#include "core/project/Project.h"
#include "core/project/media/MediaAsset.h"
#include "engine/decode/probe/MediaProbe.h"
#include "ui/manip/DragSession.h"
#include "ui/preview/ToolCursor.h"
#include "ui/theme/ThemeManager.h"
#include "ui/theme/backdrop/WindowBackdrop.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QPointingDevice>
#include <QProcess>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QSurfaceFormat>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#include <memory>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace {

// --- QML diagnostics ----------------------------------------------------------------------------

QStringList g_qmlDiagnostics;
QtMessageHandler g_previousHandler = nullptr;

// QQmlEngine reports binding loops, type errors and failed creations through qWarning with the
// file URL in the text; console output from QML comes in on the "qml"/"js" categories.
void collectQmlDiagnostics(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    const QLatin1StringView category(context.category ? context.category : "");
    const bool qml = message.contains(QLatin1String(".qml:")) || category.startsWith(QLatin1String("qml"))
                     || category.startsWith(QLatin1String("js")) || message.contains(QLatin1String("Binding loop"));
    if (qml && type != QtDebugMsg && type != QtInfoMsg)
        g_qmlDiagnostics.append(message);
    if (g_previousHandler)
        g_previousHandler(type, context, message);
}

// --- Drift QML module stand-in ------------------------------------------------------------------

AppController *g_editorState = nullptr;

QString qmlSource(const QString &relative)
{
    return QDir(QStringLiteral(DRIFT_QML_DIR)).filePath(relative);
}

// The Theme properties TrackHeaderResizeHandle, HandleKnob and TimelineCursorRequest read, copied
// from the shipped Theme.qml so the defaults under test are the app's. touchInput is pinned to
// pointer mode; the knob decides mouse vs touch per press, not from it.
QByteArray themeShim(QString *error)
{
    QFile file(qmlSource(QStringLiteral("Theme.qml")));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        *error = QStringLiteral("cannot read Theme.qml");
        return {};
    }
    const QString source = QString::fromUtf8(file.readAll());
    QString body;
    for (const char *name : {"trackLabelsWidth", "androidTrackLabelsWidth", "androidMinTouchTarget", "durationFast"}) {
        const QRegularExpression line(QStringLiteral("^\\s*readonly property \\w+ %1:.*$").arg(QLatin1String(name)),
                                      QRegularExpression::MultilineOption);
        const QRegularExpressionMatch m = line.match(source);
        if (!m.hasMatch()) {
            *error = QStringLiteral("Theme.qml has no %1 line").arg(QLatin1String(name));
            return {};
        }
        body += m.captured(0) + QLatin1Char('\n');
    }
    return (QStringLiteral("pragma Singleton\nimport QtQuick\nimport Drift\nQtObject {\n") + body
            + QStringLiteral("    readonly property var c: ThemeManager.tokens.components\n"
                             "    readonly property int easing: Easing.OutCubic\n"
                             "    readonly property bool touchInput: false\n}\n"))
        .toUtf8();
}

bool registerDriftModule(const QString &shimPath)
{
    static bool done = false;
    if (done)
        return true;
    done = true;
    qmlRegisterSingletonType<AppController>("Drift", 1, 0, "EditorState", [](QQmlEngine *, QJSEngine *) -> AppController * {
        QJSEngine::setObjectOwnership(g_editorState, QJSEngine::CppOwnership);
        return g_editorState;
    });
    qmlRegisterSingletonType<ThemeManager>("Drift", 1, 0, "ThemeManager", [](QQmlEngine *, QJSEngine *) -> ThemeManager * {
        QJSEngine::setObjectOwnership(ThemeManager::shared(), QJSEngine::CppOwnership);
        return ThemeManager::shared();
    });
    qmlRegisterUncreatableType<drift::manip::DragSession>("Drift", 1, 0, "DragSession", QStringLiteral("Use EditorState.drag"));
    qmlRegisterType<ToolCursor>("Drift", 1, 0, "ToolCursor");
    qmlRegisterType(QUrl::fromLocalFile(qmlSource(QStringLiteral("components/manip/HandleKnob.qml"))), "Drift", 1, 0,
                    "HandleKnob");
    qmlRegisterSingletonType(QUrl::fromLocalFile(shimPath), "Drift", 1, 0, "Theme");
    return true;
}

// The column TrackHeaderColumn gives the handle: labelsWidth from the preference the handle writes,
// and setDragPointer. A control on the column's left stands in for the header toggles next to the
// handle. Esc reaches EditorState.drag.cancel() the way Main.qml's dispatch routes it.
const char kResizeHost[] = R"(import QtQuick
import Drift

Item {
    id: host
    width: 480
    height: 160
    focus: true
    property bool phone: false
    property int neighbourClicks: 0
    Keys.onEscapePressed: if (EditorState.drag.interacting) EditorState.drag.cancel()

    Item {
        id: column
        objectName: "column"
        height: parent.height
        width: labelsWidth
        readonly property real labelsWidth: host.phone ? EditorState.preferences.androidTrackLabelsWidth
                                                       : EditorState.preferences.trackLabelsWidth
        function setDragPointer(sceneX, sceneY) {}

        MouseArea {
            x: 8
            y: 8
            width: 30
            height: 30
            onClicked: host.neighbourClicks++
        }

        TrackHeaderResizeHandle {
            objectName: "handle"
            resizable: true
            phone: host.phone
        }
    }
}
)";

// --- media and files ----------------------------------------------------------------------------

// 16-bit stereo silence. The voice isolation fake never decodes it; the controller only needs a
// clip with a path and a source range.
bool writeSilentWav(const QString &path, int seconds)
{
    constexpr int rate = 48000;
    constexpr int channels = 2;
    const quint32 dataBytes = quint32(seconds) * rate * channels * 2;
    QByteArray header;
    const auto le32 = [&](quint32 v) { char b[4]; qToLittleEndian(v, b); header.append(b, 4); };
    const auto le16 = [&](quint16 v) { char b[2]; qToLittleEndian(v, b); header.append(b, 2); };
    header.append("RIFF");
    le32(36 + dataBytes);
    header.append("WAVEfmt ");
    le32(16);
    le16(1);
    le16(channels);
    le32(rate);
    le32(rate * channels * 2);
    le16(channels * 2);
    le16(16);
    header.append("data");
    le32(dataBytes);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(header);
    file.write(QByteArray(qsizetype(dataBytes), '\0'));
    return file.error() == QFile::NoError;
}

// A 160x90 30 fps H.264 + AAC clip from the ffmpeg CLI, the fixture source the other suites use.
QString makeClip(const QTemporaryDir &dir, const QString &name, int seconds, QString *error)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty()) {
        *error = QStringLiteral("ffmpeg not on PATH");
        return {};
    }
    const QString path = dir.filePath(name);
    QProcess process;
    process.start(ffmpeg, {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                           QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                           QStringLiteral("testsrc2=size=160x90:rate=30:duration=%1").arg(seconds),
                           QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                           QStringLiteral("sine=frequency=440:sample_rate=48000:duration=%1").arg(seconds),
                           QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-preset"),
                           QStringLiteral("ultrafast"), QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                           QStringLiteral("-c:a"), QStringLiteral("aac"), QStringLiteral("-shortest"), path});
    if (!process.waitForFinished(60000) || process.exitCode() != 0) {
        *error = QString::fromUtf8(process.readAllStandardError());
        return {};
    }
    return path;
}

int countVideoPackets(const QString &path)
{
    AVFormatContext *fmt = nullptr;
    if (openMediaInput(&fmt, path) < 0)
        return -1;
    const auto close = qScopeGuard([&] { avformat_close_input(&fmt); });
    if (avformat_find_stream_info(fmt, nullptr) < 0)
        return -1;
    const int video = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (video < 0)
        return -1;
    AVPacket *packet = av_packet_alloc();
    int count = 0;
    while (av_read_frame(fmt, packet) >= 0) {
        if (packet->stream_index == video)
            ++count;
        av_packet_unref(packet);
    }
    av_packet_free(&packet);
    return count;
}

// Imports through the bin, as a drop or the file picker does, and waits for the probe.
QString importMedia(AppController &state, AssetLibrary &library, const QString &path)
{
    QSignalSpy finished(&library, &AssetLibrary::importFinished);
    if (!library.importUrlsAsync({QUrl::fromLocalFile(path)}) || !finished.wait(30000))
        return {};
    for (const QString &id : state.project()->assetOrder()) {
        const drift::MediaAsset *asset = state.project()->asset(id);
        if (asset && QFileInfo(asset->path) == QFileInfo(path)) {
            if (!QTest::qWaitFor([&] { return !library.isImportPending(id); }, 30000))
                return {};
            return id;
        }
    }
    return {};
}

// The read rule for a fade shape (glz::meta<drift::FadeShape>): an empty point list loads as the
// default diagonal, which gainAt() treats the same way.
QJsonValue normalizedShape(const QJsonValue &value)
{
    if (!value.isArray() || !value.toArray().isEmpty())
        return value;
    return QJsonArray{QJsonObject{{QStringLiteral("g"), 0}, {QStringLiteral("t"), 0}},
                      QJsonObject{{QStringLiteral("g"), 1}, {QStringLiteral("t"), 1}}};
}

// Paths at which two JSON values differ, skipping the cache files a session derives on its own.
void jsonDiff(const QJsonValue &a, const QJsonValue &b, const QString &at, QStringList &out)
{
    static const QSet<QString> derived{
        QStringLiteral("filmstripPath"), QStringLiteral("thumbnailPath"), QStringLiteral("variableFrameRate")};
    if (a.isObject() && b.isObject()) {
        const QJsonObject oa = a.toObject();
        const QJsonObject ob = b.toObject();
        QStringList keys = oa.keys() + ob.keys();
        keys.removeDuplicates();
        for (const QString &key : std::as_const(keys)) {
            if (derived.contains(key))
                continue;
            if (key.endsWith(QLatin1String("Shape")))
                jsonDiff(normalizedShape(oa.value(key)), normalizedShape(ob.value(key)), at + QLatin1Char('.') + key, out);
            else
                jsonDiff(oa.value(key), ob.value(key), at + QLatin1Char('.') + key, out);
        }
    } else if (a.isArray() && b.isArray() && a.toArray().size() == b.toArray().size()) {
        for (qsizetype i = 0; i < a.toArray().size(); ++i)
            jsonDiff(a.toArray().at(i), b.toArray().at(i), at + QStringLiteral("[%1]").arg(i), out);
    } else if (a != b) {
        out << QStringLiteral("%1: %2 -> %3")
                   .arg(at, QString::fromUtf8(QJsonDocument(QJsonArray{a}).toJson(QJsonDocument::Compact)),
                        QString::fromUtf8(QJsonDocument(QJsonArray{b}).toJson(QJsonDocument::Compact)));
    }
}

struct ClipAt
{
    int track = -1;
    int clip = -1;
};

ClipAt findClip(const drift::Project &project, const std::function<bool(const drift::Clip &)> &match)
{
    for (int t = 0; t < project.tracks().size(); ++t) {
        const drift::Track &track = project.tracks().at(t);
        for (int c = 0; c < track.clips.size(); ++c) {
            if (match(track.clips.at(c)))
                return {t, c};
        }
    }
    return {};
}

QList<int> tracksWithClips(const drift::Project &project)
{
    QList<int> out;
    for (int t = 0; t < project.tracks().size(); ++t) {
        if (!project.tracks().at(t).clips.isEmpty())
            out.append(t);
    }
    return out;
}

// --- voice isolation fake -----------------------------------------------------------------------

// Stands in for drift::separateStemRange. Each job reports once, then blocks until the test
// releases `gate`; a cancel requested by then is honoured after the outputs are half-written,
// so the controller's own cleanup is what removes them.
struct FakeSeparator
{
    QSemaphore gate;
    QAtomicInt started = 0;
    QMutex mutex;
    QList<QStringList> jobs; // per job: vocals, accompaniment, original

    QStringList job(int index)
    {
        QMutexLocker lock(&mutex);
        return jobs.value(index);
    }

    static VoiceIsolationController::Separator bind(const std::shared_ptr<FakeSeparator> &fake)
    {
        return [fake](const QString &, drift::TimeUs, drift::TimeUs, const QString &vocals, const QString &accompaniment,
                      const std::function<bool(double)> &onProgress, const QString &original) -> Expected<> {
            {
                QMutexLocker lock(&fake->mutex);
                fake->jobs.append({vocals, accompaniment, original});
            }
            onProgress(0.1);
            fake->started.fetchAndAddOrdered(1);
            fake->gate.acquire();
            for (const QString &path : {vocals, accompaniment, original}) {
                if (path.isEmpty())
                    continue;
                QFile file(path);
                if (!file.open(QIODevice::WriteOnly))
                    return std::unexpected(QStringLiteral("cannot write %1").arg(path));
                file.write("fake");
            }
            if (!onProgress(0.5))
                return std::unexpected(QStringLiteral("Voice isolation cancelled"));
            onProgress(1.0);
            return {};
        };
    }
};

// An audio clip on the timeline, added from a bin asset the way a drop adds it.
ClipAt addAudioClip(AppController &state, AssetLibrary &library, const QString &wavPath, int seconds)
{
    drift::MediaAsset asset;
    asset.id = QStringLiteral("voice-asset");
    asset.name = QStringLiteral("voice.wav");
    asset.path = wavPath;
    asset.kind = drift::MediaKind::Audio;
    asset.durationUs = drift::secondsToUs(seconds);
    asset.sampleRate = 48000;
    asset.channels = 2;
    state.project()->assets().insert(asset.id, asset);
    state.project()->assetOrder().append(asset.id);
    library.syncToProject();
    state.addClipsFromAssets({asset.id});
    return findClip(*state.project(), [&](const drift::Clip &c) { return c.path == wavPath; });
}

} // namespace

class ScenariosTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();

    void timelineHeaderResize_data();
    void timelineHeaderResize();
    void searchVoiceIsolation_data();
    void searchVoiceIsolation();
    void voicePreviewCancel_data();
    void voicePreviewCancel();
    void projectEditRoundtrip_data();
    void projectEditRoundtrip();
    void workspaceSwitch_data();
    void workspaceSwitch();
    void startupTheme_data();
    void startupTheme();
    void exportCancel_data();
    void exportCancel();

private:
    QTemporaryDir m_shimDir;
    QPointingDevice *m_touch = nullptr;
};

void ScenariosTest::initTestCase()
{
    g_previousHandler = qInstallMessageHandler(collectQmlDiagnostics);
    QVERIFY(m_shimDir.isValid());
    QString error;
    const QByteArray shim = themeShim(&error);
    QVERIFY2(!shim.isEmpty(), qPrintable(error));
    const QString shimPath = m_shimDir.filePath(QStringLiteral("Theme.qml"));
    QFile file(shimPath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(shim);
    file.close();
    QVERIFY(registerDriftModule(shimPath));
    m_touch = QTest::createTouchDevice();
}

void ScenariosTest::cleanupTestCase()
{
    delete m_touch;
    m_touch = nullptr;
    qInstallMessageHandler(g_previousHandler);
}

void ScenariosTest::init()
{
    g_qmlDiagnostics.clear();
}

// --- timeline.header.resize ---------------------------------------------------------------------

void ScenariosTest::timelineHeaderResize_data()
{
    QTest::addColumn<bool>("phone");
    QTest::addColumn<bool>("touch");
    QTest::addColumn<QString>("action");
    for (const char *action : {"cancel", "commit", "reset"}) {
        QTest::addRow("mouse-%s", action) << false << false << QString::fromLatin1(action);
        QTest::addRow("touch-%s", action) << false << true << QString::fromLatin1(action);
        QTest::addRow("phone-touch-%s", action) << true << true << QString::fromLatin1(action);
    }
}

void ScenariosTest::timelineHeaderResize()
{
    QFETCH(bool, phone);
    QFETCH(bool, touch);
    QFETCH(QString, action);

    AssetLibrary library;
    AppController state(&library);
    g_editorState = &state;
    PreferencesController *prefs = state.preferences();

    const qreal desktopDefault = ThemeManager::shared()->token(QStringLiteral("metrics.timeline.trackLabelsWidth")).toReal();
    const qreal phoneDefault = ThemeManager::shared()->token(QStringLiteral("metrics.android.trackLabelsWidth")).toReal();
    QVERIFY(desktopDefault > 0 && phoneDefault > 0);
    // Off the default, so a reset that does nothing cannot pass.
    prefs->setTrackLabelsWidth(desktopDefault + 30);
    prefs->setAndroidTrackLabelsWidth(phoneDefault + 30);
    const qreal otherBefore = phone ? prefs->trackLabelsWidth() : prefs->androidTrackLabelsWidth();
    const auto width = [&] { return phone ? prefs->androidTrackLabelsWidth() : prefs->trackLabelsWidth(); };
    const auto otherWidth = [&] { return phone ? prefs->trackLabelsWidth() : prefs->androidTrackLabelsWidth(); };
    const qreal start = width();

    auto engine = std::make_unique<QQmlEngine>();
    QQmlComponent component(engine.get());
    // Based in the timeline folder, so the handle and TimelineCursorRequest resolve from it.
    component.setData(kResizeHost, QUrl::fromLocalFile(qmlSource(QStringLiteral("components/timeline/ScenarioHost.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> created(component.createWithInitialProperties({{QStringLiteral("phone"), phone}}));
    auto *host = qobject_cast<QQuickItem *>(created.get());
    QVERIFY2(host, qPrintable(component.errorString()));
    auto *handle = host->findChild<QQuickItem *>(QStringLiteral("handle"));
    auto *column = host->findChild<QQuickItem *>(QStringLiteral("column"));
    QVERIFY(handle && column);
    QCOMPARE(handle->property("defaultWidth").toReal(), phone ? phoneDefault : desktopDefault);

    QQuickWindow window;
    window.resize(480, 160);
    host->setParentItem(window.contentItem());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    host->forceActiveFocus();
    QCOMPARE(column->width(), start);

    const auto press = [&](QPoint p) {
        if (touch)
            QTest::touchEvent(&window, m_touch).press(0, p, &window);
        else
            QTest::mousePress(&window, Qt::LeftButton, {}, p);
    };
    const auto move = [&](QPoint p) {
        if (touch)
            QTest::touchEvent(&window, m_touch).move(0, p, &window);
        else
            QTest::mouseMove(&window, p);
    };
    const auto release = [&](QPoint p) {
        if (touch)
            QTest::touchEvent(&window, m_touch).release(0, p, &window);
        else
            QTest::mouseRelease(&window, Qt::LeftButton, {}, p);
    };
    const auto tap = [&](QPoint p) {
        press(p);
        release(p);
    };

    // The desktop divider is the column's last 4 px; the phone grip is centred 3 px inside the edge.
    const QPoint grip(int(start) - (phone ? 3 : 2), 80);
    if (action == QLatin1String("reset")) {
        tap(grip);
        tap(grip);
        QCOMPARE(width(), phone ? phoneDefault : desktopDefault);
        QCOMPARE(column->width(), width());
    } else {
        const qreal lo = phone ? 56 : 64;
        const qreal hi = phone ? 200 : 360;
        press(grip);
        QVERIFY(state.drag()->interacting());
        QCOMPARE(state.drag()->device(),
                 touch ? drift::manip::DragSession::Device::Touch : drift::manip::DragSession::Device::Mouse);
        for (const int dx : {15, 40}) {
            move(grip + QPoint(dx, 0));
            // Qt Quick holds touch moves back and delivers them, compressed, with the next frame.
            QTRY_COMPARE(width(), qBound(lo, start + dx, hi));
            QCOMPARE(column->width(), width());
        }
        if (action == QLatin1String("cancel")) {
            QTest::keyClick(&window, Qt::Key_Escape);
            QVERIFY(!state.drag()->interacting());
            QCOMPARE(width(), start);
            release(grip + QPoint(40, 0));
            QCOMPARE(width(), start);
        } else {
            release(grip + QPoint(40, 0));
            QVERIFY(!state.drag()->interacting());
            QCOMPARE(width(), qBound(lo, start + 40, hi));
            QCOMPARE(QSettings().value(phone ? QStringLiteral("ui/androidTrackLabelsWidth")
                                             : QStringLiteral("ui/trackLabelsWidth")).toReal(),
                     width());
        }
    }
    QCOMPARE(otherWidth(), otherBefore);
    QVERIFY(!state.drag()->interacting());

    const qreal settled = width();
    tap(QPoint(23, 23));
    QCOMPARE(host->property("neighbourClicks").toInt(), 1);
    QCOMPARE(width(), settled);

    created.reset();
    engine.reset();
    g_editorState = nullptr;
    QVERIFY2(g_qmlDiagnostics.isEmpty(), qPrintable(g_qmlDiagnostics.join(QLatin1Char('\n'))));
}

// --- search.voice-isolation ---------------------------------------------------------------------

void ScenariosTest::searchVoiceIsolation_data()
{
    QTest::addColumn<QString>("selection");
    QTest::addColumn<bool>("modelInstalled");
    QTest::addRow("eligible-audio") << QStringLiteral("audio") << true;
    QTest::addRow("eligible-audio-missing-addon") << QStringLiteral("audio") << false;
    QTest::addRow("ineligible-text") << QStringLiteral("text") << true;
}

void ScenariosTest::searchVoiceIsolation()
{
    QFETCH(QString, selection);
    QFETCH(bool, modelInstalled);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    // StemSeparator::modelPresent only checks that both files exist; the fake does the work.
    const QByteArray previousModelDir = qgetenv("DRIFT_STEM_MODEL_DIR");
    const auto restoreEnv = qScopeGuard([&] {
        if (previousModelDir.isEmpty())
            qunsetenv("DRIFT_STEM_MODEL_DIR");
        else
            qputenv("DRIFT_STEM_MODEL_DIR", previousModelDir);
    });
    if (modelInstalled) {
        const QString modelDir = dir.filePath(QStringLiteral("kim-vocal-2"));
        QVERIFY(QDir().mkpath(modelDir));
        for (const char *name : {"stem-vocals.onnx", "config.json"}) {
            QFile file(QDir(modelDir).filePath(QLatin1String(name)));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        qputenv("DRIFT_STEM_MODEL_DIR", modelDir.toUtf8());
    } else {
        qunsetenv("DRIFT_STEM_MODEL_DIR");
    }

    AssetLibrary library;
    AppController state(&library);
    WorkspaceStore workspaces;
    VoiceIsolationController *voice = state.voiceIsolation();
    auto fake = std::make_shared<FakeSeparator>();
    if (modelInstalled)
        voice->setSeparator(FakeSeparator::bind(fake));

    const QString wav = dir.filePath(QStringLiteral("voice.wav"));
    QVERIFY(writeSilentWav(wav, 10));
    QVERIFY(addAudioClip(state, library, wav, 10).track >= 0);
    state.addTextClip(QStringLiteral("Title"), 0.0);
    // Looked up after both edits: the text clip's track can shift the audio one.
    const ClipAt audio = findClip(*state.project(), [&](const drift::Clip &c) { return c.path == wav; });
    QVERIFY(audio.track >= 0);
    const ClipAt text = findClip(*state.project(), [](const drift::Clip &c) { return c.type == drift::ClipType::Text; });
    QVERIFY(text.track >= 0);
    const ClipAt picked = selection == QLatin1String("audio") ? audio : text;
    state.selectClip(picked.track, picked.clip);
    QCOMPARE(state.selectedTrack(), picked.track);
    QCOMPARE(state.selectedClip(), picked.clip);

    // Ctrl+K: the panel row comes first for its own name, is offered whatever is selected, and
    // activating it asks the shell for the panel.
    SearchIndex index;
    index.setSources(&state, &workspaces, nullptr, nullptr);
    index.rebuild();
    index.setQuery(QStringLiteral("voice isolation"));
    QVERIFY(index.rowCount() > 0);
    QCOMPARE(index.data(index.index(0, 0), SearchIndex::TargetRole).toString(), QStringLiteral("panel:voiceIsolation"));
    QCOMPARE(index.data(index.index(0, 0), SearchIndex::KindRole).toString(), QStringLiteral("panel"));
    QVERIFY(index.data(index.index(0, 0), SearchIndex::EnabledRole).toBool());
    QSignalSpy navigate(&index, &SearchIndex::navigateRequested);
    QVERIFY(index.activate(0));
    QCOMPARE(navigate.count(), 1);
    QCOMPARE(navigate.at(0).at(0).toString(), QStringLiteral("panel:voiceIsolation"));

    // What the panel then runs for the selection.
    QCOMPARE(voice->available(), modelInstalled);
    const QByteArray before = state.project()->toCompactJson();
    QSignalSpy ready(voice, &VoiceIsolationController::previewReady);
    QSignalSpy finished(voice, &VoiceIsolationController::finished);
    voice->preview(picked.track, picked.clip, 0.0);

    if (selection == QLatin1String("text")) {
        QVERIFY(!voice->running());
        QCOMPARE(state.lastMessage(), QStringLiteral("Select a video or audio clip"));
        QCOMPARE(state.lastMessageSeverity(), QStringLiteral("warning"));
        QCoreApplication::processEvents();
        QCOMPARE(fake->started.loadAcquire(), 0);
        QCOMPARE(ready.count(), 0);
        QCOMPARE(finished.count(), 0);
    } else if (!modelInstalled) {
        QVERIFY(finished.wait(30000));
        QCOMPARE(finished.at(0).at(0).toBool(), false);
        // Without the stem model (or the AI runtime before it) the job fails visibly with the
        // loader's reason, and the panel keeps offering the install.
        const QString reason = finished.at(0).at(1).toString();
        QVERIFY(!reason.isEmpty());
        QCOMPARE(voice->status(), reason);
        QCOMPARE(state.lastMessage(), reason);
        QCOMPARE(state.lastMessageSeverity(), QStringLiteral("error"));
        QCOMPARE(ready.count(), 0);
        QVERIFY(!voice->running());
    } else {
        QTRY_COMPARE(fake->started.loadAcquire(), 1);
        fake->gate.release();
        QVERIFY(ready.wait(30000));
        for (const QVariant &path : ready.at(0))
            QVERIFY2(QFileInfo::exists(path.toString()), qPrintable(path.toString()));
        QCOMPARE(finished.count(), 0);
        QVERIFY(!voice->running());
        QVERIFY(state.lastMessageSeverity() != QLatin1String("error"));
        for (const QString &path : fake->job(0))
            QFile::remove(path);
    }
    QCOMPARE(state.project()->toCompactJson(), before);
}

// --- voice.preview.cancel -----------------------------------------------------------------------

void ScenariosTest::voicePreviewCancel_data()
{
    QTest::addColumn<QString>("flow");
    QTest::addRow("apply-after-clip-deleted") << QStringLiteral("apply-after-clip-deleted");
    QTest::addRow("preview-replaced") << QStringLiteral("preview-replaced");
    QTest::addRow("apply-cancelled") << QStringLiteral("apply-cancelled");
    QTest::addRow("preview-cancelled") << QStringLiteral("preview-cancelled");
}

void ScenariosTest::voicePreviewCancel()
{
    QFETCH(QString, flow);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString wav = dir.filePath(QStringLiteral("voice.wav"));
    QVERIFY(writeSilentWav(wav, 20));

    AssetLibrary library;
    AppController state(&library);
    VoiceIsolationController *voice = state.voiceIsolation();
    auto fake = std::make_shared<FakeSeparator>();
    voice->setSeparator(FakeSeparator::bind(fake));
    const ClipAt clip = addAudioClip(state, library, wav, 20);
    QVERIFY(clip.track >= 0);

    QSignalSpy ready(voice, &VoiceIsolationController::previewReady);
    QSignalSpy finished(voice, &VoiceIsolationController::finished);
    const auto exists = [](const QStringList &paths) {
        QStringList out;
        for (const QString &p : paths) {
            if (!p.isEmpty() && QFileInfo::exists(p))
                out << p;
        }
        return out;
    };
    const auto cleanup = qScopeGuard([&] {
        for (int i = 0; i < fake->jobs.size(); ++i) {
            for (const QString &path : fake->job(i))
                QFile::remove(path);
        }
    });

    if (flow == QLatin1String("apply-after-clip-deleted")) {
        voice->apply(clip.track, clip.clip, QStringLiteral("vocals"));
        QVERIFY(voice->running());
        QTRY_COMPARE(fake->started.loadAcquire(), 1);
        state.selectClip(clip.track, clip.clip);
        state.deleteSelectedClip();
        QVERIFY(findClip(*state.project(), [&](const drift::Clip &c) { return c.path == wav; }).track < 0);
        const QByteArray afterDelete = state.project()->toCompactJson();
        fake->gate.release();
        QVERIFY(finished.wait(30000));
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toBool(), false);
        QCOMPARE(finished.at(0).at(1).toString(), QStringLiteral("The clip no longer exists"));
        // Nothing attached anywhere, and the rendered stem is not left in the cache.
        QCOMPARE(state.project()->toCompactJson(), afterDelete);
        QVERIFY(exists(fake->job(0)).isEmpty());
        // The undo step is the deletion's, not a voice isolation edit.
        state.undo();
        QVERIFY(findClip(*state.project(), [&](const drift::Clip &c) { return c.path == wav; }).track >= 0);
        QCOMPARE(tracksWithClips(*state.project()).size(), 1);
        return;
    }

    const QByteArray before = state.project()->toCompactJson();
    if (flow == QLatin1String("preview-replaced")) {
        voice->preview(clip.track, clip.clip, 0.0);
        QTRY_COMPARE(fake->started.loadAcquire(), 1);
        fake->gate.release();
        QVERIFY(ready.wait(30000));
        const QStringList first = fake->job(0);
        QCOMPARE(exists(first).size(), 3);

        voice->preview(clip.track, clip.clip, 9.0);
        QTRY_COMPARE(fake->started.loadAcquire(), 2);
        // The first trio stays on offer until the second is on disk.
        QCOMPARE(exists(first).size(), 3);
        fake->gate.release();
        QVERIFY(ready.wait(30000));
        QCOMPARE(ready.count(), 2);
        const QStringList second = fake->job(1);
        QVERIFY(exists(first).isEmpty());
        QCOMPARE(exists(second).size(), 3);
        QCOMPARE((QStringList{ready.at(1).at(1).toString(), ready.at(1).at(2).toString(), ready.at(1).at(0).toString()}),
                 second);
        QCOMPARE(finished.count(), 0);
    } else {
        const bool apply = flow == QLatin1String("apply-cancelled");
        if (apply)
            voice->apply(clip.track, clip.clip, QStringLiteral("accompaniment"));
        else
            voice->preview(clip.track, clip.clip, 0.0);
        QTRY_COMPARE(fake->started.loadAcquire(), 1);
        voice->cancel();
        fake->gate.release();
        QVERIFY(finished.wait(30000));
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toBool(), false);
        QCOMPARE(finished.at(0).at(1).toString(), QStringLiteral("Voice isolation cancelled"));
        QCOMPARE(ready.count(), 0);
        QVERIFY(!voice->running());
        // The fake had half-written its outputs; the controller removes them.
        QVERIFY(exists(fake->job(0)).isEmpty());
    }
    QCOMPARE(state.project()->toCompactJson(), before);
    QCOMPARE(tracksWithClips(*state.project()).size(), 1);
}

// --- project.edit.roundtrip ---------------------------------------------------------------------

void ScenariosTest::projectEditRoundtrip_data()
{
    QTest::addColumn<double>("splitAt");
    QTest::addColumn<int>("trimFrames");
    QTest::addRow("split-trim-undo-redo-save-reopen") << 1.2 << -18;
}

void ScenariosTest::projectEditRoundtrip()
{
    QFETCH(double, splitAt);
    QFETCH(int, trimFrames);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QString error;
    const QString media = makeClip(dir, QStringLiteral("tiny.mp4"), 2, &error);
    if (media.isEmpty())
        QSKIP(qPrintable(error));

    AssetLibrary library;
    AppController state(&library);
    state.projectFile()->setProjectSetup(160, 90, 30);
    // Titled: an untitled project deliberately opens named after its file.
    state.projectFile()->setProjectMetadata(QStringLiteral("Roundtrip"), QString(), QString());
    state.setRippleEnabled(false);
    const QString assetId = importMedia(state, library, media);
    QVERIFY2(!assetId.isEmpty(), qPrintable(state.lastMessage()));
    state.addClipsFromAssets({assetId});

    const drift::Project &project = *state.project();
    const QList<int> media0 = tracksWithClips(project);
    QVERIFY(!media0.isEmpty());
    const ClipAt video = findClip(project, [](const drift::Clip &c) { return c.type == drift::ClipType::Video; });
    QVERIFY(video.track >= 0);
    // Imported with its sound: every clip of the import is one linked group. The probed length
    // carries the container's AAC padding, so it is read back rather than assumed.
    QHash<int, drift::TimeUs> length;
    for (const int t : media0) {
        QCOMPARE(project.tracks().at(t).clips.size(), 1);
        length.insert(t, project.tracks().at(t).clips.at(0).timelineDuration);
        QVERIFY(qAbs(length.value(t) - drift::secondsToUs(2.0)) < drift::secondsToUs(0.1));
    }

    const drift::TimeUs cut = drift::secondsToUs(splitAt);
    state.splitClipAt(video.track, video.clip, splitAt);
    for (const int t : media0) {
        const QList<drift::Clip> &clips = project.tracks().at(t).clips;
        QCOMPARE(clips.size(), 2);
        QCOMPARE(clips.at(0).timelineStart, drift::TimeUs(0));
        QCOMPARE(clips.at(0).timelineDuration, cut);
        QCOMPARE(clips.at(1).timelineStart, cut);
        QCOMPARE(clips.at(1).timelineDuration, length.value(t) - cut);
        QCOMPARE(clips.at(1).srcIn, clips.at(0).srcIn + cut);
    }
    const QByteArray afterSplit = project.toCompactJson();

    const drift::TimeUs trimmed = cut + drift::TimeUs(trimFrames) * drift::kUsPerSecond / 30;
    QCOMPARE(state.nudgeTrimEdge(video.track, video.clip, 1, trimFrames), int(AppController::TrimMoved));
    for (const int t : media0) {
        const QList<drift::Clip> &clips = project.tracks().at(t).clips;
        QCOMPARE(clips.size(), 2);
        QCOMPARE(clips.at(0).timelineDuration, trimmed);
        QCOMPARE(clips.at(1).timelineStart, cut);
    }
    const QByteArray afterTrim = project.toCompactJson();

    state.undo();
    QCOMPARE(project.toCompactJson(), afterSplit);
    state.redo();
    QCOMPARE(project.toCompactJson(), afterTrim);

    const QString path = dir.filePath(QStringLiteral("roundtrip.drift"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QVERIFY(state.lastMessageSeverity() != QLatin1String("error"));
    // As written: the save stamps modifiedAt.
    const QByteArray saved = project.toCompactJson();

    AppController reopened(&library);
    reopened.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY_WITH_TIMEOUT(!reopened.projectFile()->projectLoadPending(), 30000);
    QVERIFY2(reopened.lastMessageSeverity() != QLatin1String("error"), qPrintable(reopened.lastMessage()));
    const drift::Project &loaded = *reopened.project();
    QCOMPARE(tracksWithClips(loaded), media0);
    for (const int t : media0) {
        const QList<drift::Clip> &a = project.tracks().at(t).clips;
        const QList<drift::Clip> &b = loaded.tracks().at(t).clips;
        QCOMPARE(b.size(), a.size());
        for (int c = 0; c < a.size(); ++c) {
            QCOMPARE(b.at(c).id, a.at(c).id);
            QCOMPARE(b.at(c).linkId, a.at(c).linkId);
            QCOMPARE(b.at(c).timelineStart, a.at(c).timelineStart);
            QCOMPARE(b.at(c).timelineDuration, a.at(c).timelineDuration);
            QCOMPARE(b.at(c).srcIn, a.at(c).srcIn);
            QCOMPARE(b.at(c).srcOut, a.at(c).srcOut);
        }
    }
    // The whole document, as undo and history snapshots see it, less the cache files a session
    // derives in the background (thumbnails and filmstrips are made again on open) and with the
    // file format's own normalisation of empty fade shapes.
    QStringList differences;
    jsonDiff(QJsonDocument::fromJson(saved).object(), QJsonDocument::fromJson(loaded.toCompactJson()).object(),
             QString(), differences);
    QVERIFY2(differences.isEmpty(), qPrintable(differences.join(QLatin1Char('\n'))));
    QVERIFY(!reopened.projectFile()->hasUnsavedChanges());
}

// --- workspace.switch ---------------------------------------------------------------------------

namespace {
void collectPanelTypes(const QVariantMap &node, QStringList &out)
{
    for (const QVariant &child : node.value(QStringLiteral("children")).toList())
        collectPanelTypes(child.toMap(), out);
    for (const QVariant &panel : node.value(QStringLiteral("panels")).toList())
        out << panel.toMap().value(QStringLiteral("type")).toString();
}

QStringList workspacePanelTypes(const QVariantMap &ws)
{
    QStringList out;
    for (const QVariant &window : ws.value(QStringLiteral("windows")).toList())
        collectPanelTypes(window.toMap().value(QStringLiteral("root")).toMap(), out);
    return out;
}

// No QML panels are created here, so the editor's own object tree should not move at all.
constexpr int kLiveObjectTolerance = 0;
} // namespace

void ScenariosTest::workspaceSwitch_data()
{
    QTest::addColumn<QString>("id");
    WorkspaceStore store;
    for (const QVariant &v : store.workspaces()) {
        const QString id = v.toMap().value(QStringLiteral("id")).toString();
        QTest::newRow(qPrintable(id)) << id;
    }
}

void ScenariosTest::workspaceSwitch()
{
    QFETCH(QString, id);

    AssetLibrary library;
    AppController state(&library);
    WorkspaceStore store;
    store.setActiveId(QStringLiteral("edit"));
    const auto liveObjects = [&] {
        return int(state.findChildren<QObject *>().size() + store.findChildren<QObject *>().size()
                   + library.findChildren<QObject *>().size());
    };
    const int before = liveObjects();

    QSet<QString> known;
    for (const QVariant &v : store.panelTypes())
        known.insert(v.toMap().value(QStringLiteral("type")).toString());

    QSignalSpy changed(&store, &WorkspaceStore::activeIdChanged);
    store.setActiveId(id);
    QCOMPARE(store.activeId(), id);
    const QVariantMap ws = store.workspace(id);
    QCOMPARE(store.validate(ws), QString());
    const QStringList panels = workspacePanelTypes(ws);
    QVERIFY(!panels.isEmpty());
    for (const QString &type : panels)
        QVERIFY2(known.contains(type), qPrintable(type));
    // PreviewPanel is moved between hosts, never destroyed: at most one slot may claim it.
    QVERIFY(panels.count(QStringLiteral("preview")) <= 1);

    store.setActiveId(QStringLiteral("edit"));
    QCOMPARE(store.activeId(), QStringLiteral("edit"));
    if (id != QLatin1String("edit"))
        QCOMPARE(QSettings().value(QStringLiteral("ui/workspaces/active")).toString(), QStringLiteral("edit"));
    const QStringList edit = workspacePanelTypes(store.workspace(QStringLiteral("edit")));
    QCOMPARE(edit.count(QStringLiteral("preview")), 1);
    QCOMPARE(edit.count(QStringLiteral("timeline")), 1);
    QCOMPARE(changed.count(), id == QLatin1String("edit") ? 0 : 2);

    const int after = liveObjects();
    qInfo("live objects for %s: %d before, %d after", qPrintable(id), before, after);
    QVERIFY(qAbs(after - before) <= kLiveObjectTolerance);
}

// --- startup.theme ------------------------------------------------------------------------------

void ScenariosTest::startupTheme_data()
{
    QTest::addColumn<QString>("theme");
    QTest::addColumn<bool>("transparent");
    for (const char *theme : {"dark", "light"}) {
        QTest::addRow("%s-transparent", theme) << QString::fromLatin1(theme) << true;
        QTest::addRow("%s-opaque", theme) << QString::fromLatin1(theme) << false;
    }
}

// main(): WindowBackdrop::applyStartupSurfaceFormat before any window, then
// ThemeManager::applyEnvironmentOverride for DRIFT_THEME.
void ScenariosTest::startupTheme()
{
    QFETCH(QString, theme);
    QFETCH(bool, transparent);
    const QString saved = theme == QLatin1String("dark") ? QStringLiteral("light") : QStringLiteral("dark");

    const QSurfaceFormat savedFormat = QSurfaceFormat::defaultFormat();
    const bool savedAlpha = QQuickWindow::hasDefaultAlphaBuffer();
    const auto restore = qScopeGuard([&] {
        QSurfaceFormat::setDefaultFormat(savedFormat);
        QQuickWindow::setDefaultAlphaBuffer(savedAlpha);
        WindowBackdrop::noteProcessTranslucency(false);
        QSettings().remove(QStringLiteral("Theme"));
        qunsetenv("DRIFT_THEME");
    });
    {
        QSettings settings;
        settings.remove(QStringLiteral("Theme"));
        settings.setValue(QStringLiteral("Theme/translucentWindows"), transparent);
        settings.setValue(QStringLiteral("Theme/selection"), saved);
        settings.sync();
    }
    QSurfaceFormat::setDefaultFormat(QSurfaceFormat());
    QQuickWindow::setDefaultAlphaBuffer(false);
    qputenv("DRIFT_THEME", theme.toUtf8());

    WindowBackdrop::applyStartupSurfaceFormat();
    ThemeManager manager;
    QVERIFY2(manager.applyEnvironmentOverride(), qPrintable(manager.lastError()));

#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS) || defined(Q_OS_WASM)
    const bool alpha = false;
#else
    const bool alpha = transparent;
    QCOMPARE(QSurfaceFormat::defaultFormat().renderableType(), QSurfaceFormat::OpenGL);
    QCOMPARE(QSurfaceFormat::defaultFormat().version(), qMakePair(3, 3));
    QCOMPARE(QSurfaceFormat::defaultFormat().profile(), QSurfaceFormat::CoreProfile);
#endif
    QCOMPARE(QSurfaceFormat::defaultFormat().alphaBufferSize() == 8, alpha);
    QCOMPARE(QQuickWindow::hasDefaultAlphaBuffer(), alpha);
    QCOMPARE(WindowBackdrop::shared()->translucencyActive(), alpha);
    QQuickWindow window;
    QCOMPARE(window.requestedFormat().alphaBufferSize() == 8, alpha);

    // Effective state: the session theme is in force and survives Theme.qml's startup setVariant.
    QCOMPARE(manager.currentTheme(), theme);
    QCOMPARE(manager.effectiveVariant(), theme);
    manager.setVariant(saved);
    QCOMPARE(manager.currentTheme(), theme);
    // A translucent token keeps its alpha only where the window has an alpha plane.
    const QColor token(10, 20, 30, 128);
    QCOMPARE(WindowBackdrop::shared()->windowBackground(token, 1.0).alpha(), alpha ? 128 : 255);

    // Nothing of the override is written back.
    QCOMPARE(manager.selection(), saved);
    QSettings settings;
    QCOMPARE(settings.value(QStringLiteral("Theme/selection")).toString(), saved);
    QCOMPARE(settings.value(QStringLiteral("Theme/translucentWindows")).toBool(), transparent);
}

// --- export.cancel ------------------------------------------------------------------------------

void ScenariosTest::exportCancel_data()
{
    QTest::addColumn<int>("sourceSeconds");
    QTest::addColumn<double>("secondSeconds");
    QTest::addRow("cancel-at-first-progress-then-export") << 20 << 2.0;
}

void ScenariosTest::exportCancel()
{
    QFETCH(int, sourceSeconds);
    QFETCH(double, secondSeconds);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QString error;
    const QString media = makeClip(dir, QStringLiteral("long.mp4"), sourceSeconds, &error);
    if (media.isEmpty())
        QSKIP(qPrintable(error));

    AssetLibrary library;
    AppController state(&library);
    state.projectFile()->setProjectSetup(160, 90, 30);
    const QString assetId = importMedia(state, library, media);
    QVERIFY2(!assetId.isEmpty(), qPrintable(state.lastMessage()));
    state.addClipsFromAssets({assetId});
    QVERIFY(qAbs(state.durationSeconds() - sourceSeconds) < 0.1);

    drift::ExportOptions settings;
    settings.videoCodecId = QStringLiteral("h264");
    settings.audioCodecId = QStringLiteral("aac");
    settings.useBakes = false;

    QSignalSpy finished(&state, &AppController::exportFinished);
    const QString first = dir.filePath(QStringLiteral("first.mp4"));
    state.exportWithSettings(QUrl::fromLocalFile(first), settings, false);
    QVERIFY(state.exportInProgress());
    // The first progress the worker reports is the boundary: cancel there, as the dialog's button does.
    double cancelledAt = -1;
    const QMetaObject::Connection cancelOnProgress =
        connect(&state, &AppController::exportProgressChanged, &state, [&] {
            if (cancelledAt < 0 && state.exportInProgress()) {
                cancelledAt = state.exportProgress();
                state.cancelExport();
            }
        });
    QVERIFY(finished.wait(120000));
    disconnect(cancelOnProgress);
    QVERIFY(cancelledAt >= 0 && cancelledAt < 1.0);
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.at(0).at(0).toBool(), false);
    QVERIFY(!state.exportInProgress());
    QCOMPARE(state.lastMessageSeverity(), QStringLiteral("info"));
    QVERIFY(state.lastLocalExport().isEmpty());
    QVERIFY(!QFileInfo::exists(first));

    settings.startUs = 0;
    settings.endUs = drift::secondsToUs(secondSeconds);
    const QString second = dir.filePath(QStringLiteral("second.mp4"));
    state.exportWithSettings(QUrl::fromLocalFile(second), settings, false);
    QVERIFY(state.exportInProgress());
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, 120000);
    QCOMPARE(finished.at(1).at(0).toBool(), true);
    QCOMPARE(state.lastMessageSeverity(), QStringLiteral("success"));
    QVERIFY(!QFileInfo::exists(first));

    const MediaInfo info = MediaProbe::probe(second);
    QVERIFY2(info.ok, qPrintable(info.errorString));
    const StreamInfo *videoStream = nullptr;
    const StreamInfo *audioStream = nullptr;
    for (const StreamInfo &s : info.streams) {
        if (s.type == StreamInfo::Type::Video && !s.attachedPicture)
            videoStream = &s;
        else if (s.type == StreamInfo::Type::Audio)
            audioStream = &s;
    }
    QVERIFY(videoStream && audioStream);
    QCOMPARE(videoStream->width, 160);
    QCOMPARE(videoStream->height, 90);
    QVERIFY(audioStream->channels > 0);
    QCOMPARE(countVideoPackets(second), qRound(secondSeconds * 30));
    // AAC priming and the last frame's length: within a frame of the requested range.
    QVERIFY2(qAbs(info.durationUs - drift::secondsToUs(secondSeconds)) <= drift::kUsPerSecond / 30 + 30000,
             qPrintable(QString::number(info.durationUs)));
}

int main(int argc, char *argv[])
{
    // ctest also gives the suite its own HOME and XDG directories; test mode keeps a direct run
    // off the real profile.
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftScenarioTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftScenarioTest"));
    QGuiApplication app(argc, argv);
    ScenariosTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_scenarios.moc"
