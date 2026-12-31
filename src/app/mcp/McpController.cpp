#include "core/project/media/SourceFrameFit.h"
#include "core/storage/StorageManager.h"
#include "app/mcp/McpController.h"
#include "app/editor/AppControllerDetail.h"
#include "app/mcp/ViewJson.h"
#include "app/bin/MediaBinController.h"
#include "core/project/media/ImageSequence.h"
#include "core/project/media/ImageSequence.h"
#include "core/project/ProjectDiff.h"
#include "core/project/parts/SaveParts.h"
#include "app/editor/ProjectFileController.h"
#include "app/jobs/vision/SceneDetectController.h"

#include "app/mcp/tools/McpCatalog.h"
#include "app/mcp/tools/McpWorkspace.h"
#ifndef Q_OS_WASM
#include "app/mcp/transport/McpServer.h"
#endif
#include "app/editor/AppController.h"
#include "app/editor/appcontroller/AppControllerInternal.h"
#include "ui/preview/PreviewController.h"
#include "app/mcp/McpDetail.h"
#include "app/online/downloads/DownloadCenter.h"
#include "app/jobs/JobRegistry.h"
#include "app/jobs/audio/TtsController.h"
#include "app/jobs/audio/AudioAlignController.h"
#include "app/jobs/audio/EqualizerController.h"
#include "app/jobs/audio/DenoiseController.h"
#include "app/jobs/audio/VoiceIsolationController.h"
#include "app/jobs/render/BakeController.h"
#include "app/jobs/vision/FaceTrackingController.h"
#include "app/jobs/vision/SegmentationController.h"
#include "app/jobs/vision/StabilizeController.h"
#include "app/jobs/vision/TrackingController.h"
#include "app/bin/MediaBinController.h"
#include "app/bin/SourceLabController.h"
#include "app/jobs/audio/VoiceLibrary.h"
#include "engine/audio/AudioMixer.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/compositor/FrameCompositor.h"
#include "engine/diagnostics/sheets/FrameSheet.h"
#include "engine/ml/vision/detection/SceneDetect.h"
#include "app/online/addons/AddonManager.h"
#include "app/bin/AssetLibrary.h"
#include "app/online/CloudProviders.h"
#include "core/edit/CutOps.h"
#include "core/edit/TimelineOps.h"
#include "engine/addons/AddonRegistry.h"
#include "engine/encode/writers/AudioFileWriter.h"
#include "engine/audio/analysis/RhythmAnalysis.h"
#include "engine/ml/audio/AudioTagging.h"
#include "engine/ml/audio/BeatThis.h"
#include "engine/ml/audio/StemSeparator.h"
#include "engine/ml/speech/transcription/CtcAligner.h"
#include "engine/ml/speech/DeepFilterDenoiser.h"
#include "engine/face/tracking/FaceLandmarker.h"
#include "engine/face/tracking/FaceTrack.h"
#include "engine/ml/speech/transcription/LocalTranscription.h"
#include "engine/audio/analysis/LoudnessMeter.h"
#include "engine/media/waveforms/MediaWaveform.h"
#include "engine/ml/runtime/OrtRuntime.h"
#include "engine/EngineTuning.h"
#include <array>
#include "app/editor/PreferencesController.h"
#include "engine/decode/readers/ClipReader.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "app/platform/ProcessMemory.h"
#include "engine/ml/vision/segmentation/RvmMatter.h"
#include "engine/ml/vision/segmentation/Sam2Segmenter.h"
#include "engine/ml/speech/transcription/SileroVad.h"
#include "engine/ml/speech/diarization/SpeakerDiarizer.h"
#include "engine/ml/speech/SpeechAudio.h"
#include "engine/ml/vision/depth/VdaDepth.h"
#include "engine/diagnostics/sheets/WaveformSheet.h"
#include "engine/diagnostics/sheets/AudioSheet.h"
#include "engine/audio/analysis/AudioEvents.h"
#include "engine/audio/analysis/AudioSync.h"
#include "engine/ml/speech/transcription/WhisperTranscriber.h"
#include "engine/render3d/scene/SceneCamera3d.h"
#include "engine/render3d/scene/SceneLights.h"
#include "app/mcp/protocol/McpJson.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QRegularExpression>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QThread>
#include <QFileInfo>
#include <QJsonArray>
#include <QTemporaryFile>

#include <filesystem>
#include <QStandardPaths>
#include <QUuid>
#include <QUrl>
#include <QtConcurrent>

#include <QClipboard>
#include <QFutureWatcher>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPointer>
#include <QSettings>
#include <QImage>
#include <QSet>
#include <QTimer>
#include <QVector>

#include <cmath>
#include <limits>
#include <vector>

#include <algorithm>
#include <iterator>

using drift::mcpdetail::blockingSourcePeaks;
using drift::mcpdetail::imageResult;
using drift::mcpdetail::reduceRawPeaks;
using drift::mcpdetail::round2;
using drift::mcpdetail::round3;
using drift::mcpdetail::findClipById;
using drift::mcpdetail::runBeatAnalysis;
using drift::mcpdetail::sceneRowsFromAnalysis;

template <>
struct glz::meta<AddonRow>
{
    using T = AddonRow;
    static constexpr auto modify = glz::object("requires", &T::requirements);
    static constexpr bool skip(std::string_view field, const glz::meta_context &)
    {
        return field == "fromFile";
    }
};

// Defined before the constructor: in C++23 unique_ptr's destructor is constexpr, and clang
// instantiates it there (to unwind m_rollback if the body throws), which needs the complete type.
// What apply({atomic:true}) puts back besides the project (setRollbackPoint).
struct McpController::RollbackPoint
{
    QStringList selectionIds;
    QString primaryId;
    QString transitionLeftClipId;
    bool dirty = false;
    drift::TimeUs playheadUs = 0;
    AppController::BeatState beats;
};

McpController::McpController(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
    , m_imageLog(new AgentImageLog(this))
{
#ifndef Q_OS_WASM
    m_mcp = std::make_unique<drift::mcp::McpServer>(m_app);
    connect(m_mcp.get(), &drift::mcp::McpServer::runningChanged, this,
            &McpController::runningChanged);
    // The token, URL and setup snippets all notify on runningChanged; a rotation
    // changes the same set.
    connect(m_mcp.get(), &drift::mcp::McpServer::tokenChanged, this,
            &McpController::runningChanged);
    connect(m_mcp.get(), &drift::mcp::McpServer::errorChanged, this, &McpController::errorChanged);
    connect(m_mcp.get(), &drift::mcp::McpServer::toolCallStarted, this,
            [this](int id, const QString &tool, const QString &summary) {
                constexpr int kMaxToolLog = 500;
                m_toolLog.append(drift::mcp::ToolLogEntry{.id = id,
                                                          .time = QDateTime::currentMSecsSinceEpoch(),
                                                          .tool = tool,
                                                          .summary = summary,
                                                          .source = {},
                                                          .pending = true,
                                                          .ok = true,
                                                          .error = {},
                                                          .ms = 0});
                while (m_toolLog.size() > kMaxToolLog)
                    m_toolLog.removeFirst();
                emit toolLogChanged();
                emit toolCallStarted(tool);
            });
    connect(m_mcp.get(), &drift::mcp::McpServer::toolCallFinished, this,
            [this](int id, bool ok, const QString &error, qint64 ms) {
                for (int i = m_toolLog.size() - 1; i >= 0; --i) {
                    drift::mcp::ToolLogEntry &entry = m_toolLog[i];
                    if (entry.id != id)
                        continue;
                    entry.pending = false;
                    entry.ok = ok;
                    entry.error = error;
                    entry.ms = ms;
                    emit toolLogChanged();
                    break;
                }
            });
    connect(m_mcp.get(), &drift::mcp::McpServer::toolCallResult, m_imageLog, &AgentImageLog::recordResult);
#endif
    // Loaded here so the property already reads correctly for anything constructed on
    // this object, but NOT acted on here — headless mode constructs the same
    // AppController/EditorState and configures the MCP server itself from CLI args
    // (port, token, transport); starting it early with the defaults would make that
    // later start() a no-op against the wrong port/token, and would start HTTP even
    // for a stdio-only headless run. applyStartOnLaunch() is the GUI-only opt-in,
    // called once from Main.qml's own startup sequence.
    m_mcpStartOnLaunch =
        QSettings().value(QStringLiteral("mcp/startOnLaunch"), false).toBool();
}

McpController::~McpController()
{
#ifndef Q_OS_WASM
    if (m_mcp)
        m_mcp->stop();
#endif
}

void McpController::logLocalCall(const QString &source, const QString &tool, const QJsonObject &args, bool ok,
                                 const QString &error, qint64 ms)
{
    constexpr int kMaxToolLog = 500;
    QString summary = QStringLiteral("[%1] ").arg(source)
                      + QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
    if (summary.size() > 120)
        summary = summary.left(119) + QChar(0x2026);
    m_toolLog.append(drift::mcp::ToolLogEntry{.id = --m_localCallSeq,
                                              .time = QDateTime::currentMSecsSinceEpoch(),
                                              .tool = tool,
                                              .summary = summary,
                                              .source = source,
                                              .pending = false,
                                              .ok = ok,
                                              .error = error,
                                              .ms = ms});
    while (m_toolLog.size() > kMaxToolLog)
        m_toolLog.removeFirst();
    emit toolLogChanged();
}

void McpController::clearToolLog()
{
    if (m_toolLog.isEmpty())
        return;
    m_toolLog.clear();
    emit toolLogChanged();
}

bool McpController::running() const
{
#ifndef Q_OS_WASM
    return m_mcp && m_mcp->running();
#else
    return false;
#endif
}

QString McpController::url() const
{
#ifndef Q_OS_WASM
    return m_mcp ? m_mcp->url() : QString();
#else
    return QString();
#endif
}

QString McpController::token() const
{
#ifndef Q_OS_WASM
    return m_mcp ? m_mcp->token() : QString();
#else
    return QString();
#endif
}

int McpController::port() const
{
#ifndef Q_OS_WASM
    return m_mcp ? int(m_mcp->port()) : 0;
#else
    return 0;
#endif
}

QString McpController::error() const
{
#ifndef Q_OS_WASM
    return m_mcp ? m_mcp->error() : QString();
#else
    return QString();
#endif
}

QString McpController::cursorSnippet() const
{
#ifndef Q_OS_WASM
    return m_mcp ? m_mcp->cursorSnippet() : QString();
#else
    return QString();
#endif
}

const QStringList &McpController::backgroundKinds()
{
    static const QStringList kinds{
        QStringLiteral("probe"),      QStringLiteral("thumbnails"), QStringLiteral("proxy"),
        QStringLiteral("filmstrips"), QStringLiteral("waveforms"),  QStringLiteral("export"),
        QStringLiteral("project"),    QStringLiteral("subtitles"),  QStringLiteral("reverse"),
        QStringLiteral("scenes"),     QStringLiteral("beats"),      QStringLiteral("stabilize"),
        QStringLiteral("segmentation"), QStringLiteral("denoise"),  QStringLiteral("voiceIsolation"),
        QStringLiteral("faces"),      QStringLiteral("tracking"),   QStringLiteral("tts"),
        QStringLiteral("align"),      QStringLiteral("bake"),       QStringLiteral("source_lab"),
        QStringLiteral("loudness"),   QStringLiteral("bin_edit"),   QStringLiteral("downloads"),
        QStringLiteral("jobs"),
        // Job kinds of their own (JobRegistry), each also counted under `jobs`.
        QStringLiteral("transcribe"), QStringLiteral("diarize"),    QStringLiteral("depth"),
        QStringLiteral("restore"),    QStringLiteral("sfx"),        QStringLiteral("repair"),
    };
    return kinds;
}

QJsonObject McpController::backgroundWork(const QStringList &only, QStringList *suspended) const
{
    QJsonObject busy;
    const auto add = [&](const QString &kind, int count) {
        if (count > 0 && (only.isEmpty() || only.contains(kind)))
            busy.insert(kind, busy.value(kind).toInt() + count);
    };
    // Decoding paused (playback, a source preview) won't finish until it resumes.
    const auto addCache = [&](const QString &kind, int count, bool paused) {
        if (count <= 0 || !(only.isEmpty() || only.contains(kind)))
            return;
        if (paused) {
            if (suspended)
                suspended->append(kind);
        } else {
            add(kind, count);
        }
    };
    const AppController *app = m_app;
    if (const AssetLibrary *lib = app->assetLibrary()) {
        // A copy into the bin, a folder walk or a replace comes before the probe it ends in.
        int probes = lib->pendingProbeCount() + (lib->importing() ? 1 : 0);
        if (const MediaBinController *bin = app->bin())
            probes += (bin->importingFolder() ? 1 : 0) + (bin->replacingAssetId().isEmpty() ? 0 : 1);
        add(QStringLiteral("probe"), probes);
        add(QStringLiteral("thumbnails"), lib->pendingThumbnailCount());
        add(QStringLiteral("proxy"), lib->pendingProxyCount());
    }
    addCache(QStringLiteral("filmstrips"), app->m_filmstripTiles.pendingCount(), app->m_filmstripTiles.isSuspended());
    addCache(QStringLiteral("waveforms"), app->m_waveformBlocks.pendingCount(), app->m_waveformBlocks.isSuspended());
    add(QStringLiteral("waveforms"), int(app->m_waveformPending.size() + app->m_subtitleWaveformPending.size()));
    add(QStringLiteral("export"), app->m_exportInProgress ? 1 : 0);
    const ProjectFileController *file = app->projectFile();
    add(QStringLiteral("project"), (file->packaging() ? 1 : 0) + (file->saveInFlight() ? 1 : 0)
                                       + (file->projectLoadPending() || file->startupProjectQueued() ? 1 : 0)
                                       + (file->collectingMedia() ? 1 : 0));
    add(QStringLiteral("subtitles"), app->subtitleGenerating() ? 1 : 0);
    add(QStringLiteral("reverse"), app->reverseRendering() ? 1 : 0);
    add(QStringLiteral("scenes"), app->scenes()->detecting() ? 1 : 0);
    add(QStringLiteral("beats"), app->m_beatAnalysisRunning ? 1 : 0);
    add(QStringLiteral("stabilize"), app->stabilize()->activeCount());
    add(QStringLiteral("segmentation"), app->segmentation()->running() || app->segmentation()->previewBusy() ? 1 : 0);
    add(QStringLiteral("denoise"), app->denoise()->running() ? 1 : 0);
    add(QStringLiteral("voiceIsolation"), app->voiceIsolation()->running() ? 1 : 0);
    add(QStringLiteral("faces"), app->faces()->detecting() ? 1 : 0);
    add(QStringLiteral("tracking"), app->tracking()->busy() ? 1 : 0);
    add(QStringLiteral("tts"), app->tts()->running() || app->tts()->loading() ? 1 : 0);
    add(QStringLiteral("align"), app->audioAlign()->running() ? 1 : 0);
    add(QStringLiteral("bake"), app->bakes()->busy() ? 1 : 0);
    add(QStringLiteral("source_lab"), app->sourceLab()->busy() || app->sourceLab()->previewBusy() ? 1 : 0);
    add(QStringLiteral("loudness"), app->loudnessBusy() ? 1 : 0);
    if (const MediaBinController *bin = app->bin())
        add(QStringLiteral("bin_edit"), bin->editing() ? 1 : 0);
    add(QStringLiteral("downloads"), DownloadCenter::instance()->activeCount());
    const QHash<QString, int> counts = app->m_jobs->activeCounts();
    // Cloud voice generation runs as a job without touching TtsController; the job kinds an agent
    // starts (transcribe, depth, ...) can be waited on by name.
    add(QStringLiteral("tts"), counts.value(QStringLiteral("tts")) + counts.value(QStringLiteral("tts-load")));
    for (const QString &kind : {QStringLiteral("transcribe"), QStringLiteral("diarize"), QStringLiteral("depth"),
                                QStringLiteral("sfx")})
        add(kind, counts.value(kind));
    add(QStringLiteral("restore"), counts.value(QStringLiteral("restore")) + counts.value(QStringLiteral("restore-preview")));
    add(QStringLiteral("repair"), counts.value(QStringLiteral("repair_scan")) + counts.value(QStringLiteral("repair_frames"))
                                      + counts.value(QStringLiteral("repair_rebuild")) + counts.value(QStringLiteral("repair_trim")));
    if (only.isEmpty() || only.contains(QStringLiteral("jobs"))) {
        QJsonObject jobs;
        for (auto it = counts.constBegin(); it != counts.constEnd(); ++it)
            jobs.insert(it.key(), it.value());
        if (!jobs.isEmpty())
            busy.insert(QStringLiteral("jobs"), jobs);
    }
    return busy;
}

QString McpController::claudeCommand() const
{
#ifndef Q_OS_WASM
    return m_mcp ? m_mcp->claudeCommand() : QString();
#else
    return QString();
#endif
}

QString McpController::stdioSnippet() const
{
    const QJsonObject server{
        {QStringLiteral("command"), QCoreApplication::applicationFilePath()},
        {QStringLiteral("args"), QJsonArray{QStringLiteral("--mcp-stdio")}},
    };
    const QJsonObject root{
        {QStringLiteral("mcpServers"), QJsonObject{{QStringLiteral("drift"), server}}},
    };
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented));
}

void McpController::setEnabled(bool enabled)
{
#ifndef Q_OS_WASM
    if (!m_mcp)
        return;
    if (enabled) {
        m_pendingStop = false;
        m_mcp->start();
    } else {
        if (!m_agentCalls.isEmpty()) {
            m_pendingStop = true;
            emit transportStopping();
        } else {
            m_mcp->stop();
        }
        // Turning access off is the security-relevant choice; carrying "start on
        // launch" past it would silently reopen access next launch that nobody
        // asked for at the time. Only a manual disable resets it — an error-driven
        // stop from inside McpServer never reaches this branch.
        setStartOnLaunch(false);
    }
#endif
}

void McpController::rotateToken()
{
#ifndef Q_OS_WASM
    if (!m_mcp)
        return;
    if (!m_agentCalls.isEmpty()) {
        m_pendingRotate = true;
        emit transportStopping();
        return;
    }
    m_mcp->rotateToken();
#endif
}

void McpController::applyPendingTransportChange()
{
#ifndef Q_OS_WASM
    if (!m_mcp || !m_agentCalls.isEmpty())
        return;
    // Both can be pending: the rotation still lands (it persists the new token while stopped).
    if (std::exchange(m_pendingStop, false))
        m_mcp->stop();
    if (std::exchange(m_pendingRotate, false))
        m_mcp->rotateToken();
#endif
}

void McpController::setStartOnLaunch(bool enabled)
{
    if (m_mcpStartOnLaunch == enabled)
        return;
    m_mcpStartOnLaunch = enabled;
    QSettings().setValue(QStringLiteral("mcp/startOnLaunch"), enabled);
    emit startOnLaunchChanged();
}

// GUI-only: called once from Main.qml's own startup sequence, never from headless
// (which configures and starts the server itself from CLI args). Keeping this out of
// the constructor is what stops the two from racing over the same server instance.
void McpController::applyStartOnLaunch()
{
#ifndef Q_OS_WASM
    if (m_mcpStartOnLaunch && m_mcp)
        m_mcp->start();
#endif
}

namespace {

void copyToClipboard(const QString &text)
{
    if (text.isEmpty())
        return;
    if (QClipboard *clip = QGuiApplication::clipboard())
        clip->setText(text);
}

} // namespace

void McpController::copyCursorSnippet()
{
    copyToClipboard(cursorSnippet());
}

void McpController::copyClaudeCommand()
{
    copyToClipboard(claudeCommand());
}

void McpController::copyStdioSnippet()
{
    copyToClipboard(stdioSnippet());
}

QString McpController::agentGuide() const
{
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
    QString guide = drift::mcp::agentGuideText();
    if (m_mcp && m_mcp->running()) {
        guide += QStringLiteral("\nThis session:\nURL: %1\nToken: %2\n")
                     .arg(url(), token());
    }
    return guide;
#else
    return {};
#endif
}

void McpController::copyAgentGuide()
{
    copyToClipboard(agentGuide());
}

void McpController::rebuildClipIndexIfNeeded() const
{
    if (m_clipIndexRevision == m_editRevision)
        return;
    m_clipIndex.clear();
    const QList<drift::Track> &tracks = m_app->m_project.tracks();
    for (int t = 0; t < tracks.size(); ++t) {
        const QList<drift::Clip> &clips = tracks.at(t).clips;
        for (int c = 0; c < clips.size(); ++c)
            m_clipIndex.insert(clips.at(c).id, {t, c});
    }
    m_clipIndexRevision = m_editRevision;
}

QPair<int, int> McpController::locateClip(const QString &id) const
{
    if (id.isEmpty())
        return {-1, -1};
    rebuildClipIndexIfNeeded();
    return m_clipIndex.value(id, {-1, -1});
}

QString McpController::clipId(int trackIndex, int clipIndex) const
{
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return {};
    return m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).id;
}

QPair<int, int> McpController::effectHostOf(const QString &clipId, bool audio) const
{
    const auto [track, clip] = locateClip(clipId);
    if (track < 0)
        return {-1, -1};
    const drift::Clip *host = m_app->effectHostClip(
        track, clip, audio ? drift::AdjustmentKind::AudioEffects : drift::AdjustmentKind::VideoEffects);
    return host ? locateClip(host->id) : QPair<int, int>{-1, -1};
}

namespace {

// Detail rows come from the inspector's clip view, which spells out every field for its
// bindings. Agents pay per token, so drop what a clip of this kind cannot use and what still
// sits at its default; an absent boolean reads as false. `verbose` returns the map untouched.
QJsonObject mcpDetailRow(const QVariantMap &clipMap, const QVariantMap &transform, bool verbose)
{
    if (verbose)
        return QJsonObject::fromVariantMap(clipMap);
    QVariantMap m = clipMap;
    const QString kind = m.value(QStringLiteral("kind")).toString();
    if (kind != QLatin1String("text") && kind != QLatin1String("subtitle")) {
        m.remove(QStringLiteral("textStyle"));
        m.remove(QStringLiteral("textContent"));
    } else {
        // The canonical style only: the flat v6 mirrors exist for the inspector, not for agents,
        // and an empty look or caret says nothing.
        QVariantMap style = m.value(QStringLiteral("textStyle")).toMap();
        for (const char *key : {"fillKind", "colorSecondary", "gradientAngle", "outlineEnabled", "outlineWidth",
                                "outlineColor", "shadowEnabled", "shadowOffsetX", "shadowOffsetY", "shadowBlur",
                                "shadowOpacity", "shadowColor", "glowEnabled", "glowColor", "glowRadius",
                                "glowOpacity", "animIn", "animOut"})
            style.remove(QLatin1String(key));
        if (style.value(QStringLiteral("lookId")).toString().isEmpty()) {
            style.remove(QStringLiteral("lookId"));
            style.remove(QStringLiteral("lookParams"));
        }
        if (!style.value(QStringLiteral("boxEnabled")).toBool()) {
            for (const char *key : {"boxEnabled", "boxColor", "boxPadding", "boxPaddingLeft", "boxPaddingTop",
                                    "boxPaddingRight", "boxPaddingBottom", "boxRadius", "boxBorder", "boxFrame"})
                style.remove(QLatin1String(key));
        }
        QVariantMap animation = style.value(QStringLiteral("animation")).toMap();
        if (!animation.value(QStringLiteral("caret")).toMap().value(QStringLiteral("enabled")).toBool())
            animation.remove(QStringLiteral("caret"));
        if (animation.value(QStringLiteral("anchorGrouping")).toString() == QLatin1String("character")) {
            animation.remove(QStringLiteral("anchorGrouping"));
            animation.remove(QStringLiteral("anchorAlignment"));
        }
        if (!animation.value(QStringLiteral("custom")).toBool())
            animation.remove(QStringLiteral("custom"));
        style.insert(QStringLiteral("animation"), animation);
        m.insert(QStringLiteral("textStyle"), style);
    }
    if (kind != QLatin1String("shape")) {
        m.remove(QStringLiteral("shapeStyle"));
    } else {
        // Agents read and write the outline as `path`; the structured form is the editor's.
        QVariantMap shape = m.value(QStringLiteral("shapeStyle")).toMap();
        shape.remove(QStringLiteral("contours"));
        if (!shape.value(QStringLiteral("pathAnimated")).toBool()) {
            shape.remove(QStringLiteral("pathAnimated"));
            shape.remove(QStringLiteral("pathKeyTimes"));
        }
        m.insert(QStringLiteral("shapeStyle"), shape);
    }
    if (kind != QLatin1String("adjustment"))
        m.remove(QStringLiteral("adjustmentKind"));

    QVariantMap mask = m.value(QStringLiteral("mask")).toMap();
    if (mask.value(QStringLiteral("shape")).toString() == QLatin1String("none")) {
        m.remove(QStringLiteral("mask"));
    } else {
        if (mask.value(QStringLiteral("mediaPath")).toString().isEmpty()
            && mask.value(QStringLiteral("shape")).toString() != QLatin1String("sequence")) {
            for (const char *key : {"mediaPath", "mediaFgrPath", "mediaSrcOffsetUs", "mediaFit",
                                    "mediaChannel", "mediaLoop", "mediaTimeBase", "sequenceId"})
                mask.remove(QLatin1String(key));
        }
        if (!mask.value(QStringLiteral("animated")).toBool())
            mask.remove(QStringLiteral("keyframes"));
        if (!mask.value(QStringLiteral("lockAspect")).toBool())
            mask.remove(QStringLiteral("lockAspect"));
        // The timeline a "Use as mask" clip renders: open_composite({sequence}) edits it. Adjustments
        // only: on a media clip the row shows its pinned mask, and a top-level sequenceId would read
        // as "this clip is a composite".
        if (kind == QLatin1String("adjustment") && m.value(QStringLiteral("adjustmentKind")).toString() == QLatin1String("mask")
            && mask.value(QStringLiteral("shape")).toString() == QLatin1String("sequence")
            && m.value(QStringLiteral("sequenceId")).toString().isEmpty())
            m.insert(QStringLiteral("sequenceId"), mask.value(QStringLiteral("sequenceId")));
        m.insert(QStringLiteral("mask"), mask);
    }

    const QVariantMap keyframes = m.value(QStringLiteral("keyframes")).toMap();
    QVariantMap animatedTracks;
    QStringList animated;
    for (auto it = keyframes.constBegin(); it != keyframes.constEnd(); ++it) {
        if (it.value().toMap().value(QStringLiteral("points")).toList().size() > 1) {
            animatedTracks.insert(it.key(), it.value());
            animated.append(it.key());
        }
    }
    m.remove(QStringLiteral("keyframes"));
    if (!animatedTracks.isEmpty()) {
        m.insert(QStringLiteral("keyframes"), animatedTracks);
        m.insert(QStringLiteral("animated"), animated);
    }
    m.insert(QStringLiteral("transform"), transform);

    if (!m.value(QStringLiteral("stabilized")).toBool() && !m.value(QStringLiteral("stabilizing")).toBool()) {
        for (const char *key : {"stabilizeMode", "stabilizeAppliedMode", "stabilizeSmoothing",
                                "stabilizeTripod", "stabilizeStale", "stabilizeProgress",
                                "stabilizeStatus"})
            m.remove(QLatin1String(key));
    }
    if (!m.value(QStringLiteral("motionBlur")).toBool()) {
        m.remove(QStringLiteral("motionBlurShutter"));
        m.remove(QStringLiteral("motionBlurQuality"));
    }
    for (const char *which : {"animIn", "animOut"}) {
        if (m.value(QLatin1String(which)).toMap().value(QStringLiteral("kind")).toString() == QLatin1String("none"))
            m.remove(QLatin1String(which));
    }
    for (const char *key : {"filmstripPath", "thumbnailPath", "canFaceTrack", "canDepth", "depthClipId", "hasEmbeddedAudio"})
        m.remove(QLatin1String(key));
    if (m.value(QStringLiteral("preservePitch")).toBool())
        m.remove(QStringLiteral("preservePitch"));
    if (!m.value(QStringLiteral("hasFaceTrack")).toBool()) {
        m.remove(QStringLiteral("faceTrackHasContours"));
        m.remove(QStringLiteral("faceTrackHasMesh"));
        m.remove(QStringLiteral("faceTrackFaceCount"));
    }
    for (const char *edge : {"fadeIn", "fadeOut"}) {
        if (m.value(QStringLiteral("%1Curve").arg(QLatin1String(edge))).toString() != QLatin1String("custom")) {
            m.remove(QStringLiteral("%1Shape").arg(QLatin1String(edge)));
            m.remove(QStringLiteral("%1Handles").arg(QLatin1String(edge)));
        }
    }
    // A QRectF has no JSON form; spell a real crop out as [x, y, w, h] (see get_clip_crop).
    const QRectF sourceFrame = m.take(QStringLiteral("sourceFrame")).toRectF();
    if (!sourceFrame.isNull() && sourceFrame != QRectF(0, 0, 1, 1))
        m.insert(QStringLiteral("crop"), drift::sourceFrameToJson(sourceFrame).toVariantList());
    // Straighten, likewise only when set: every clip map carries it, most of them at 0.
    if (const double angle = m.take(QStringLiteral("sourceFrameAngle")).toDouble(); angle != 0.0)
        m.insert(QStringLiteral("cropAngle"), angle);
    if (m.value(QStringLiteral("audioStreamIndex")).toInt() == 0)
        m.remove(QStringLiteral("audioStreamIndex"));
    if (m.value(QStringLiteral("pan")).toDouble() == 0.0)
        m.remove(QStringLiteral("pan"));
    if (m.value(QStringLiteral("assetIndex")).toInt() < 0)
        m.remove(QStringLiteral("assetIndex"));
    if (m.value(QStringLiteral("sourceDuration")).toDouble() <= 0.0)
        m.remove(QStringLiteral("sourceDuration"));
    if (m.value(QStringLiteral("fadeIn")).toDouble() == 0.0
        && m.value(QStringLiteral("fadeOut")).toDouble() == 0.0) {
        m.remove(QStringLiteral("fadeIn"));
        m.remove(QStringLiteral("fadeOut"));
        m.remove(QStringLiteral("fadeInCurve"));
        m.remove(QStringLiteral("fadeOutCurve"));
    }

    for (auto it = m.begin(); it != m.end();) {
        const QVariant &v = it.value();
        bool drop = false;
        switch (v.typeId()) {
        case QMetaType::Bool:
            drop = !v.toBool();
            break;
        case QMetaType::QString:
            drop = v.toString().isEmpty();
            break;
        case QMetaType::QVariantList:
        case QMetaType::QStringList:
            drop = v.toList().isEmpty();
            break;
        default:
            break;
        }
        it = drop ? m.erase(it) : std::next(it);
    }
    return QJsonObject::fromVariantMap(m);
}

} // namespace

QVariantMap McpController::compactClip(int trackIndex, int clipIndex, bool includeCanvas) const
{
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return {};
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    QVariantMap out{
        {QStringLiteral("id"), clip.id},
        {QStringLiteral("kind"), drift::clipTypeToString(clip.type)},
        {QStringLiteral("name"), clip.name},
        {QStringLiteral("start"), drift::usToSeconds(clip.timelineStart)},
        {QStringLiteral("duration"), drift::usToSeconds(clip.timelineDuration)},
        {QStringLiteral("inPoint"), drift::usToSeconds(clip.srcIn)},
        {QStringLiteral("outPoint"), drift::usToSeconds(clip.srcOut)},
        {QStringLiteral("assetId"), clip.assetId},
    };
    if (!clip.label.isEmpty())
        out.insert(QStringLiteral("label"), clip.label);
    if (!clip.sequenceId.isEmpty())
        out.insert(QStringLiteral("sequenceId"), clip.sequenceId);
    else if (clip.type == drift::ClipType::Adjustment && clip.adjustmentKind == drift::AdjustmentKind::Mask
             && clip.mask.isSequence())
        // The timeline a "Use as mask" clip renders: open_composite({sequence}) edits it.
        out.insert(QStringLiteral("sequenceId"), clip.mask.sequenceId);
    if (clip.type == drift::ClipType::Adjustment)
        out.insert(QStringLiteral("adjustmentKind"), drift::adjustmentKindToString(clip.adjustmentKind));
    // inPoint..outPoint repeats across the whole duration.
    if (clip.loops())
        out.insert(QStringLiteral("loop"), true);
    if (!clip.preservePitch)
        out.insert(QStringLiteral("preservePitch"), false);
    if (!clip.enabled)
        out.insert(QStringLiteral("enabled"), false);
    if (!includeCanvas)
        return out;

    const double at = m_app->playheadSeconds();
    if (drift::isEnvironmentClip(clip)) {
        out.insert(QStringLiteral("opacity"),
                   m_app->propertyValueAt(trackIndex, clipIndex, QStringLiteral("opacity"), at, 1));
        out.insert(QStringLiteral("environment"), environmentState(trackIndex, clipIndex, at).toVariantMap());
        return out;
    }
    for (const char *key : {"positionX", "positionY"}) {
        const QString k = QLatin1String(key);
        out.insert(k, m_app->propertyValueAt(trackIndex, clipIndex, k, at, 0));
    }
    if (!drift::isCameraClip(clip) && !drift::isLightClip(clip)) {
        for (const char *key : {"scaleX", "scaleY"}) {
            const QString k = QLatin1String(key);
            out.insert(k, m_app->propertyValueAt(trackIndex, clipIndex, k, at, 1));
        }
        const drift::TimeUs relative = qBound<drift::TimeUs>(0, drift::secondsToUs(at) - clip.timelineStart,
                                                             clip.timelineDuration);
        const drift::ClipLayout layout = drift::clipLayoutAt(
            clip, relative, QSizeF(m_app->m_project.width(), m_app->m_project.height()));
        out.insert(QStringLiteral("frameW"), layout.frameW);
        out.insert(QStringLiteral("frameH"), layout.frameH);
        const QRectF box = layout.box();
        out.insert(QStringLiteral("box"), QVariantMap{{QStringLiteral("x"), box.x()},
                                                      {QStringLiteral("y"), box.y()},
                                                      {QStringLiteral("w"), box.width()},
                                                      {QStringLiteral("h"), box.height()}});
        if (clip.type == drift::ClipType::Text) {
            const auto geometry = m_app->textGeometryAtPlayhead(clip);
            if (geometry.set) {
                const QRectF ink = geometry.set->ink.translated(geometry.layoutRect.topLeft());
                out.insert(QStringLiteral("textBounds"), QVariantMap{{QStringLiteral("x"), qRound(ink.x())},
                                                                     {QStringLiteral("y"), qRound(ink.y())},
                                                                     {QStringLiteral("w"), qRound(ink.width())},
                                                                     {QStringLiteral("h"), qRound(ink.height())}});
            }
        }
        if (!clip.anchorX.isEmpty())
            out.insert(QStringLiteral("anchorX"), layout.anchorX);
        if (!clip.anchorY.isEmpty())
            out.insert(QStringLiteral("anchorY"), layout.anchorY);
    }
    out.insert(QStringLiteral("rotation"),
               m_app->propertyValueAt(trackIndex, clipIndex, QStringLiteral("rotation"), at, 0));
    out.insert(QStringLiteral("opacity"),
               m_app->propertyValueAt(trackIndex, clipIndex, QStringLiteral("opacity"), at, 1));
    if (!(clip.motionBlur == drift::ClipMotionBlur{})) {
        out.insert(QStringLiteral("motionBlur"),
                   QVariantMap{{QStringLiteral("enabled"), clip.motionBlur.enabled},
                               {QStringLiteral("shutter_angle"), clip.motionBlur.shutterAngle},
                               {QStringLiteral("quality"), drift::motionBlurQualityToString(clip.motionBlur.quality)}});
    }
    if (clip.ignoreCamera)
        out.insert(QStringLiteral("ignoreCamera"), true);
    if (drift::takesSceneLights(clip)) {
        out.insert(QStringLiteral("sceneLighting"), drift::sceneLightingToString(clip.sceneLighting));
        out.insert(QStringLiteral("castShadow"), clip.castShadow);
    }
    if (drift::takesSceneToneMap(clip)) {
        out.insert(QStringLiteral("sceneToneMap"), drift::sceneToneMapToString(clip.sceneToneMap));
        out.insert(QStringLiteral("sceneExposure"), clip.sceneExposure);
    }
    if (drift::isLightClip(clip)) {
        out.insert(QStringLiteral("light"), lightState(trackIndex, clipIndex, at).toVariantMap());
        return out;
    }
    // Only when set, so the replies for a camera without lens settings stay as they were.
    if (drift::isCameraClip(clip) && !(clip.lens == drift::CameraLens{}))
        out.insert(QStringLiteral("lens"), lensState(trackIndex, clipIndex, at).toVariantMap());
    if (clip.layer3d) {
        out.insert(QStringLiteral("layer3d"), true);
        if (clip.depthOcclude)
            out.insert(QStringLiteral("depthOcclude"), true);
        for (const char *key : {"rotationX", "rotationY", "z", "perspective"}) {
            const QString k = QLatin1String(key);
            out.insert(k, m_app->propertyValueAt(trackIndex, clipIndex, k, at, 0));
        }
        if (!clip.anchorZ.isEmpty())
            out.insert(QStringLiteral("anchorZ"), m_app->propertyValueAt(trackIndex, clipIndex, QStringLiteral("anchorZ"), at, 0));
    }
    return out;
}

QJsonObject McpController::spatialAudioState() const
{
    const ProjectFileController *file = m_app->projectFile();
    QJsonArray sets;
    for (const QVariant &entry : file->earsSets()) {
        const QVariantMap set = entry.toMap();
        QJsonObject row{{QStringLiteral("id"), set.value(QStringLiteral("id")).toString()},
                        {QStringLiteral("name"), set.value(QStringLiteral("name")).toString()}};
        if (!set.value(QStringLiteral("builtin")).toBool())
            row.insert(QStringLiteral("imported"), true);
        sets.append(row);
    }
    QJsonObject state{{QStringLiteral("output"), file->spatialOutput()},
                      {QStringLiteral("room"), file->spatialRoom()},
                      {QStringLiteral("ears"), file->spatialEars()},
                      {QStringLiteral("ears_sets"), sets}};
    if (file->spatialEarsMissing())
        state.insert(QStringLiteral("ears_missing"), true);
    return state;
}

QJsonObject McpController::spatialState(int trackIndex, int clipIndex, std::optional<double> atSeconds) const
{
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return {};
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    if (!AppController::clipCarriesAudio(clip))
        return {};

    const drift::TimeUs at = atSeconds ? drift::secondsToUs(*atSeconds) : m_app->m_playheadUs;
    const drift::TimeUs relative = qBound<drift::TimeUs>(0, at - clip.timelineStart, clip.timelineDuration);
    const drift::ClipSpatial &spatial = clip.spatial;
    const drift::SphericalPosition aim = m_app->spatialAimAt(clip, relative);
    QJsonObject out{
        {QStringLiteral("id"), clip.id},
        {QStringLiteral("enabled"), spatial.enabled},
        {QStringLiteral("x"), round3(drift::spatialValueAt(spatial, drift::kSpatialParams[0], relative))},
        {QStringLiteral("y"), round3(drift::spatialValueAt(spatial, drift::kSpatialParams[1], relative))},
        {QStringLiteral("z"), round3(drift::spatialValueAt(spatial, drift::kSpatialParams[2], relative))},
        {QStringLiteral("direction"), round3(aim.azimuthDegrees)},
        {QStringLiteral("height"), round3(aim.elevationDegrees)},
        {QStringLiteral("distance"), round3(aim.distance)},
        {QStringLiteral("width"), round3(drift::spatialValueAt(spatial, drift::kSpatialParams[3], relative))},
        {QStringLiteral("room"), round3(drift::spatialValueAt(spatial, drift::kSpatialParams[4], relative))},
    };
    QJsonArray keyed;
    for (const drift::SpatialParam &param : drift::kSpatialParams) {
        if ((spatial.*param.track).isAnimated())
            keyed.append(QString::fromLatin1(param.key));
    }
    if (!keyed.isEmpty())
        out.insert(QStringLiteral("keyed"), keyed);
    if (spatial.orbit != drift::SpatialOrbitMotion{}) {
        out.insert(QStringLiteral("orbit"),
                   QJsonObject{{QStringLiteral("enabled"), spatial.orbit.enabled},
                               {QStringLiteral("secondsPerTurn"), round3(spatial.orbit.secondsPerTurn)},
                               {QStringLiteral("clockwise"), spatial.orbit.clockwise},
                               {QStringLiteral("phaseDegrees"), round3(spatial.orbit.phaseDegrees)}});
    }
    if (spatial.enabled && spatial.orbit.enabled) {
        const drift::Vec3 where = drift::clipSpatialPlacementAt(clip, clip.timelineStart + relative).position;
        out.insert(QStringLiteral("placement"), QJsonObject{{QStringLiteral("x"), round3(where.x)},
                                                           {QStringLiteral("y"), round3(where.y)},
                                                           {QStringLiteral("z"), round3(where.z)}});
    }
    return out;
}

QJsonObject McpController::lightState(int trackIndex, int clipIndex, double atSeconds) const
{
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::ClipLight light = drift::lightFromClip(clip, drift::secondsToUs(atSeconds),
                                                        QSizeF(m_app->m_project.width(), m_app->m_project.height()));
    const auto vec = [](const QVector3D &v) { return QJsonArray{v.x(), v.y(), v.z()}; };
    return {{QStringLiteral("type"), drift::lightTypeToString(light.type)},
            {QStringLiteral("color"), light.color.name()},
            {QStringLiteral("intensity"), light.intensity},
            {QStringLiteral("range"), light.range},
            {QStringLiteral("cone"), light.cone},
            {QStringLiteral("position"), vec(light.position)},
            {QStringLiteral("aim_at_target"), clip.aimAtTarget},
            {QStringLiteral("target"), vec(light.target)},
            {QStringLiteral("direction"), vec(light.direction)},
            {QStringLiteral("casts_shadow"), light.castsShadow},
            {QStringLiteral("shadow_area"), light.shadowArea}};
}

QJsonObject McpController::lensState(int trackIndex, int clipIndex, double atSeconds) const
{
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::SceneLens lens = drift::lensFromClip(clip, drift::secondsToUs(atSeconds), 1.0,
                                                      QSizeF(m_app->m_project.width(), m_app->m_project.height()));
    const drift::LensSharpRange sharp = drift::lensSharpRange(lens);
    return {{QStringLiteral("depth_of_field"), lens.depthOfField},
            {QStringLiteral("focus_distance"), lens.focusDistance},
            {QStringLiteral("f_stop"), lens.fStop},
            {QStringLiteral("near_sharp"), sharp.nearest},
            // JSON has no infinity: null is "everything behind the focus is sharp".
            {QStringLiteral("far_sharp"), std::isfinite(sharp.farthest) ? QJsonValue(sharp.farthest) : QJsonValue()},
            {QStringLiteral("fog"), lens.fog},
            {QStringLiteral("fog_color"), lens.fogColor.name()},
            {QStringLiteral("fog_start"), lens.fogStart},
            {QStringLiteral("fog_density"), lens.fogDensity}};
}

QJsonObject McpController::environmentState(int trackIndex, int clipIndex, double atSeconds) const
{
    const drift::ClipEnvironment environment = drift::environmentFromClip(
        m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex), drift::secondsToUs(atSeconds));
    QJsonObject out{{QStringLiteral("rig"), drift::environmentRigToString(environment.rig)},
                    {QStringLiteral("intensity"), environment.intensity},
                    {QStringLiteral("rotation"), environment.rotation}};
    if (environment.rig == drift::EnvironmentRig::File)
        out.insert(QStringLiteral("file"), environment.file);
    if (m_app->environmentLoading(trackIndex, clipIndex))
        out.insert(QStringLiteral("loading"), true);
    return out;
}

QJsonObject McpController::clipCrop(int trackIndex, int clipIndex) const
{
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return {};
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    if (clip.type != drift::ClipType::Video && clip.type != drift::ClipType::Image)
        return {};
    const QRectF &frame = clip.sourceFrame;
    QJsonObject out{
        {QStringLiteral("x"), frame.x()},
        {QStringLiteral("y"), frame.y()},
        {QStringLiteral("w"), frame.width()},
        {QStringLiteral("h"), frame.height()},
        {QStringLiteral("angle"), clip.sourceFrameAngle},
        {QStringLiteral("cropped"), frame != QRectF(0, 0, 1, 1) || clip.sourceFrameAngle != 0.0},
    };
    // The window is in the displayed source, so pixels are too. Display orientation is the file's
    // own tag plus this clip's correction, as the decoder applies it — not the bin's override.
    if (const drift::MediaAsset *asset = m_app->m_project.asset(clip.assetId)) {
        int sw = asset->width, sh = asset->height;
        if (qAbs(asset->rotationDegrees + clip.rotationCorrection) % 180 == 90)
            std::swap(sw, sh);
        if (sw > 0 && sh > 0) {
            out.insert(QStringLiteral("sourceWidth"), sw);
            out.insert(QStringLiteral("sourceHeight"), sh);
            out.insert(QStringLiteral("covered"),
                       drift::sourceFrameCovered(frame, clip.sourceFrameAngle, sw, sh));
            out.insert(QStringLiteral("pixels"),
                       QJsonObject{{QStringLiteral("x"), qRound(frame.x() * sw)},
                                   {QStringLiteral("y"), qRound(frame.y() * sh)},
                                   {QStringLiteral("width"), qRound(frame.width() * sw)},
                                   {QStringLiteral("height"), qRound(frame.height() * sh)}});
        }
    }
    return out;
}

QJsonObject McpController::inspect(const InspectOptions &options) const
{
    m_app->flushUndoHistoryTrim(); // history indices as they will stay
    using namespace drift::mcp;
    // dirty_detail can change without an edit (a save, a track's view), so it never short-circuits.
    if (options.since >= 0 && options.since == m_editRevision && !options.dirtyDetail)
        return ok({{QStringLiteral("unchanged"), true}, {QStringLiteral("revision"), m_editRevision}});

    const QList<drift::Track> &projectTracks = m_app->m_project.tracks();
    QPair<int, int> only{-1, -1};
    if (!options.clip.isEmpty()) {
        only = locateClip(options.clip);
        if (only.first < 0)
            return err("bad_args", QStringLiteral("clip %1 not found — re-read inspect({clips:true}); "
                                                  "ids change after set_speed_curve/undo")
                                       .arg(options.clip));
    } else if (options.track >= 0 && options.track >= projectTracks.size()) {
        return err("bad_args", QStringLiteral("track %1 does not exist; the timeline has %2 track(s)")
                                   .arg(options.track)
                                   .arg(projectTracks.size()));
    }
    QSet<int> onlyTracks;
    for (const int t : options.tracks) {
        if (t < 0 || t >= projectTracks.size())
            return err("bad_args", QStringLiteral("track %1 does not exist; the timeline has %2 track(s)")
                                       .arg(t)
                                       .arg(projectTracks.size()));
        onlyTracks.insert(t);
    }
    if (!onlyTracks.isEmpty() && options.track >= 0)
        onlyTracks.insert(options.track);
    const int onlyTrack = only.first >= 0 ? only.first : (onlyTracks.isEmpty() ? options.track : -1);
    // A clip row trimmed to the fields asked for; the id always stays so the row can be used.
    const auto trimmed = [&options](QJsonObject row) {
        if (options.fields.isEmpty())
            return row;
        QJsonObject out;
        for (auto it = row.constBegin(); it != row.constEnd(); ++it)
            if (it.key() == QLatin1String("id") || options.fields.contains(it.key()))
                out.insert(it.key(), it.value());
        return out;
    };
    const bool includeClips = options.clips || only.first >= 0;
    const bool detail = options.detail || only.first >= 0;
    const bool includeCues = options.cues;

    int clipCount = 0;
    QJsonArray trackRows;
    const QList<TrackView> trackModels = detail ? m_app->tracks() : QList<TrackView>{};
    for (int t = 0; t < projectTracks.size(); ++t) {
        const drift::Track &track = projectTracks.at(t);
        clipCount += track.clips.size();
        // clip=<uuid> already names its track, so tracks[] doesn't filter it away.
        if ((onlyTrack >= 0 && t != onlyTrack) || (only.first < 0 && !onlyTracks.isEmpty() && !onlyTracks.contains(t)))
            continue;
        QJsonObject row{
            {QStringLiteral("i"), t},
            {QStringLiteral("type"), drift::trackTypeToString(track.type)},
            // The name the timeline shows: the user's, else "Video 2" (stable, unlike `i`).
            {QStringLiteral("label"), drift::trackDefaultLabel(track)},
            {QStringLiteral("clips"), track.clips.size()},
            {QStringLiteral("muted"), track.muted},
            {QStringLiteral("hidden"), track.hidden},
            {QStringLiteral("locked"), track.locked},
        };
        // Only when set: while any track is soloed, the others are silent whatever their muted says.
        if (track.solo)
            row.insert(QStringLiteral("solo"), true);
        // Only when set: a review track that export leaves out.
        if (track.excludeFromExport)
            row.insert(QStringLiteral("exclude_from_export"), true);
        if (track.isAdjustment())
            row.insert(QStringLiteral("scope"), drift::adjustmentScopeToString(track.adjustmentScope));
        if (track.isAdjustmentLane())
            row.insert(QStringLiteral("parent"), drift::adjustmentLaneParentIndex(m_app->m_project, t));
        if (track.isTransformLayer()) {
            QJsonArray covers;
            for (const int i : drift::transformSpanTrackIndexes(projectTracks, t))
                covers.append(i);
            row.insert(QStringLiteral("span_end"), drift::transformSpanEndIndex(projectTracks, t));
            row.insert(QStringLiteral("covers"), covers);
        }
        {
            QJsonArray transformedBy;
            for (const int layer : drift::transformLayersCovering(projectTracks, t))
                transformedBy.append(layer);
            if (!transformedBy.isEmpty())
                row.insert(QStringLiteral("transformedBy"), transformedBy);
        }
        if (detail && t < trackModels.size()) {
            const TrackView &tm = trackModels.at(t);
            if (tm.clipDisplay == static_cast<int>(drift::Track::ClipDisplay::Waveform))
                row.insert(QStringLiteral("showWaveform"), true);
            if (tm.heightScale != 1.0)
                row.insert(QStringLiteral("heightScale"), tm.heightScale);
            QJsonArray trJson;
            for (const TransitionView &tr : tm.transitions)
                trJson.append(QJsonObject::fromVariantMap(drift::appcontroller_detail::transitionViewToVariant(tr).toMap()));
            if (!trJson.isEmpty())
                row.insert(QStringLiteral("transitions"), trJson);
        }
        if (includeClips) {
            QJsonArray clips;
            for (int c = 0; c < track.clips.size(); ++c) {
                if (only.second >= 0 && c != only.second)
                    continue;
                if (detail) {
                    // clipAt(), not the tracks() list: that one carries only what the timeline
                    // strip draws, and an inspect row is the whole clip — textStyle, mask,
                    // keyframes and all.
                    const ClipView fullClip = m_app->clipAt(t, c);
                    if (!fullClip.kind.isEmpty()) {
                        const QVariantMap canvas = compactClip(t, c, true);
                        QVariantMap transform;
                        for (const char *key : {"positionX", "positionY", "scaleX", "scaleY", "frameW", "frameH", "box", "textBounds",
                                                "rotation", "opacity", "layer3d", "rotationX",
                                                "rotationY", "z", "perspective", "anchorX", "anchorY",
                                                "anchorZ"}) {
                            if (canvas.contains(QLatin1String(key)))
                                transform.insert(QLatin1String(key), canvas.value(QLatin1String(key)));
                        }
                        QVariantMap clipMap = drift::appcontroller_detail::clipViewToVariant(fullClip);
                        if (track.clips.at(c).spatial != drift::ClipSpatial{}) {
                            const QJsonObject spatial = spatialState(t, c);
                            if (!spatial.isEmpty())
                                clipMap.insert(QStringLiteral("spatial"), spatial.toVariantMap());
                        }
                        // As the light tools and set_transform name them, not as the inspector does.
                        for (const char *key : {"light", "environment", "castShadow", "lens"}) {
                            if (canvas.contains(QLatin1String(key)))
                                clipMap.insert(QLatin1String(key), canvas.value(QLatin1String(key)));
                        }
                        clips.append(trimmed(mcpDetailRow(clipMap, transform, options.verbose)));
                    }
                } else {
                    const QVariantMap compact = compactClip(t, c, false);
                    QJsonObject clipRow = QJsonObject::fromVariantMap(compact);
                    if (includeCues) {
                        QJsonArray cues;
                        for (const drift::SubtitleCue &cue : track.clips.at(c).subtitleCues) {
                            cues.append(QJsonObject{
                                {QStringLiteral("start"), drift::usToSeconds(cue.startUs)},
                                {QStringLiteral("end"), drift::usToSeconds(cue.endUs)},
                                {QStringLiteral("text"), cue.text},
                            });
                        }
                        clipRow.insert(QStringLiteral("subtitleCues"), cues);
                    }
                    clips.append(trimmed(clipRow));
                }
            }
            row.insert(QStringLiteral("items"), clips);
        }
        trackRows.append(row);
    }

    QJsonArray assets;
    if (m_app->m_assetLibrary) {
        for (int i = 0; i < m_app->m_assetLibrary->count(); ++i) {
            const drift::AssetView a = m_app->m_assetLibrary->assetAt(i);
            assets.append(QJsonObject{
                {QStringLiteral("index"), i},
                {QStringLiteral("id"), a.id},
                {QStringLiteral("name"), a.name},
                {QStringLiteral("kind"), a.kind},
                {QStringLiteral("dur"), a.durationSeconds},
            });
        }
    }

    QJsonObject extra{
        {QStringLiteral("revision"), m_editRevision},
        {QStringLiteral("name"), m_app->m_project.name()},
        {QStringLiteral("w"), m_app->m_project.width()},
        {QStringLiteral("h"), m_app->m_project.height()},
        {QStringLiteral("fps"), m_app->m_project.fps()},
        {QStringLiteral("dur"), drift::usToSeconds(m_app->m_project.durationUs())},
        {QStringLiteral("playhead"), m_app->playheadSeconds()},
        {QStringLiteral("playing"), m_app->playing()},
        {QStringLiteral("preview_mode"),
         m_app->preview()->viewport3dOpen() ? QStringLiteral("3d") : QStringLiteral("2d")},
        {QStringLiteral("overlap"), m_app->m_allowClipOverlap},
        {QStringLiteral("clips"), clipCount},
        {QStringLiteral("tracks"), trackRows},
        {QStringLiteral("assets"), assets},
        {QStringLiteral("path"), m_app->projectFile()->currentProjectPath()},
        {QStringLiteral("dirty"), m_app->projectFile()->hasUnsavedChanges()},
        {QStringLiteral("background"), drift::json::toObject(m_app->projectFile()->background())},
        {QStringLiteral("export"),
         QJsonObject{{QStringLiteral("active"), m_app->m_exportInProgress},
                     {QStringLiteral("progress"), m_app->m_exportProgress}}},
    };
    if (m_app->m_project.spatialAudio() != drift::SpatialAudioSettings{}) {
        extra.insert(QStringLiteral("spatial_audio"),
                     spatialAudioState());
    }
    if (m_app->preview()->viewport3dOpen())
        extra.insert(QStringLiteral("look_through"), m_app->preview()->lookThrough());
    if (!m_app->activeSequenceId().isEmpty())
        extra.insert(QStringLiteral("open_sequence"), m_app->activeSequenceId());
    if (options.dirtyDetail)
        extra.insert(QStringLiteral("dirty_detail"), dirtyDetail());
    if (detail) {
        QJsonArray marks;
        for (const drift::Bookmark &b : m_app->bookmarks()) {
            marks.append(QJsonObject{
                {QStringLiteral("at"), b.seconds()},
                {QStringLiteral("label"), b.label},
            });
        }
        extra.insert(QStringLiteral("bookmarks"), marks);
        QJsonObject jobs;
        if (m_app->projectFile()->packaging()) {
            jobs.insert(QStringLiteral("package"),
                        QJsonObject{{QStringLiteral("active"), true},
                                    {QStringLiteral("progress"), m_app->projectFile()->packageProgress()}});
        }
        if (m_app->subtitleGenerating()) {
            jobs.insert(QStringLiteral("subtitleGen"),
                        QJsonObject{{QStringLiteral("active"), true},
                                    {QStringLiteral("progress"), m_app->subtitleGenProgress()},
                                    {QStringLiteral("status"), m_app->subtitleGenStatus()}});
        }
        if (m_app->reverseRendering()) {
            jobs.insert(QStringLiteral("reverseRender"),
                        QJsonObject{{QStringLiteral("active"), true},
                                    {QStringLiteral("progress"), m_app->reverseRenderProgress()},
                                    {QStringLiteral("status"), m_app->reverseRenderStatus()}});
        }
        // Scene state without the rows — list_scenes returns those. There is deliberately no
        // `stale` flag as there is for beats: this analysis describes the source file, not the
        // mix, so edits do not invalidate it.
        if (m_app->scenes()->detecting() || !m_app->scenes()->list().isEmpty()) {
            jobs.insert(QStringLiteral("sceneDetect"),
                        QJsonObject{{QStringLiteral("active"), m_app->scenes()->detecting()},
                                    {QStringLiteral("progress"), m_app->scenes()->progress()},
                                    {QStringLiteral("status"), m_app->scenes()->status()},
                                    {QStringLiteral("clip"), m_app->scenes()->clipId()},
                                    {QStringLiteral("scenes"), int(m_app->scenes()->list().size())}});
        }
        if (DownloadCenter::instance()->activeCount() > 0) {
            QJsonObject byKind;
            for (const DownloadJob &job : DownloadCenter::instance()->jobs()) {
                if (job.finished)
                    continue;
                byKind.insert(job.kind, byKind.value(job.kind).toInt() + 1);
            }
            jobs.insert(QStringLiteral("downloads"),
                        QJsonObject{{QStringLiteral("active"), DownloadCenter::instance()->activeCount()},
                                    {QStringLiteral("byKind"), byKind}});
        }
        const QJsonArray jobList = m_app->m_jobs->jobs();
        if (!jobList.isEmpty())
            jobs.insert(QStringLiteral("list"), jobList);
        if (!jobs.isEmpty())
            extra.insert(QStringLiteral("jobs"), jobs);
        // Beat state without the arrays — detect_beats returns those. `stale` only applies to a
        // mix analysis (no beat source clip): a source grid follows the clips and is never stale.
        QJsonObject beatState{
            {QStringLiteral("active"), m_app->m_beatAnalysisRunning},
            {QStringLiteral("analysed"), !m_app->m_beatAnalysis.isEmpty()},
            {QStringLiteral("gridVisible"), m_app->m_beatGridVisible},
            {QStringLiteral("onsetsVisible"), m_app->m_onsetsVisible},
        };
        if (!m_app->m_beatAnalysis.isEmpty()) {
            beatState.insert(QStringLiteral("bpm"), m_app->m_beatMap.bpm);
            beatState.insert(QStringLiteral("confidence"), m_app->m_beatMap.confidence);
            beatState.insert(QStringLiteral("rangeStart"),
                             m_app->m_beatAnalysis.rangeStart);
            beatState.insert(QStringLiteral("rangeDuration"),
                             m_app->m_beatAnalysis.rangeDuration);
            beatState.insert(QStringLiteral("n"), static_cast<int>(m_app->m_beatMap.beats.size()));
            beatState.insert(QStringLiteral("onsets"),
                             static_cast<int>(m_app->m_beatMap.onsets.size()));
            beatState.insert(QStringLiteral("stale"),
                             m_app->m_beatFromMix && m_app->m_beatAudioFingerprint != m_app->audioLayoutFingerprint());
            beatState.insert(QStringLiteral("mode"), m_app->m_beatFromMix ? QStringLiteral("mix") : QStringLiteral("source"));
        }
        if (const drift::Clip *source = m_app->beatSourceClip())
            beatState.insert(QStringLiteral("source"), source->id);
        if (m_app->m_beatAnalysisRunning || !m_app->m_beatAnalysis.isEmpty())
            extra.insert(QStringLiteral("beats"), beatState);
    }
    if (m_app->m_selectedTrack >= 0 && m_app->m_selectedClip >= 0
        && m_app->isValidClipIndex(m_app->m_selectedTrack, m_app->m_selectedClip)) {
        extra.insert(QStringLiteral("selection"),
                     QJsonObject{
                         {QStringLiteral("track"), m_app->m_selectedTrack},
                         {QStringLiteral("index"), m_app->m_selectedClip},
                         {QStringLiteral("clip"),
                          m_app->m_project.tracks().at(m_app->m_selectedTrack).clips.at(m_app->m_selectedClip).id},
                     });
    }
    extra.insert(QStringLiteral("undo"),
                 QJsonObject{{QStringLiteral("can"), m_app->m_undoStack.canUndo()},
                             {QStringLiteral("canRedo"), m_app->m_undoStack.canRedo()},
                             {QStringLiteral("depth"), m_app->m_undoStack.count()},
                             {QStringLiteral("index"), m_app->m_undoStack.index()},
                             {QStringLiteral("hash"), m_app->historyHashAt(m_app->m_undoStack.index()).left(12)}});
    if (detail && m_app->m_multicamActive) {
        extra.insert(QStringLiteral("multicam"),
                     QJsonObject{
                         {QStringLiteral("active"), true},
                         {QStringLiteral("activeAngle"), m_app->multicamActiveAngle()},
                         {QStringLiteral("angles"),
                          QJsonArray::fromVariantList(drift::json::toVariantList(m_app->multicamAngles()))},
                         {QStringLiteral("program"),
                          QJsonArray::fromVariantList(drift::json::toVariantList(m_app->multicamProgramClips()))},
                     });
    }
    if (m_app->m_project.hasWorkArea()) {
        extra.insert(QStringLiteral("work_in"), m_app->workAreaInSeconds());
        extra.insert(QStringLiteral("work_out"), m_app->workAreaOutSeconds());
    }
    return ok(extra);
}

bool McpController::setWorkArea(double inSeconds, double outSeconds)
{
    const drift::TimeUs inUs = qMax<drift::TimeUs>(0, drift::secondsToUs(inSeconds));
    const drift::TimeUs outUs = drift::secondsToUs(outSeconds);
    if (outUs <= inUs)
        return false;
    m_app->setWorkArea(drift::usToSeconds(inUs), drift::usToSeconds(outUs));
    return true;
}

// The agent's own corner of the settings store. An MCP export used to write straight into the
// export dialog's memory, so a scripted audio-only render silently changed what the user was
// offered the next time they opened the dialog.
void McpController::rememberExportSettings(const drift::ExportOptions &settings)
{
    QSettings store;
    store.beginGroup(QStringLiteral("export-agent"));
    store.setValue(QStringLiteral("settings"), drift::json::write(settings));
    store.endGroup();
}

drift::ExportOptions McpController::lastExportSettings() const
{
    QSettings store;
    store.beginGroup(QStringLiteral("export-agent"));
    const QByteArray stored = store.value(QStringLiteral("settings")).toByteArray();
    store.endGroup();
    // Nothing stored keeps the dialog's defaults.
    drift::ExportOptions out = m_app->exportDefaultSettings();
    if (stored.isEmpty())
        return out;
    const auto parsed = drift::json::read<drift::ExportOptions>(stored);
    if (!parsed) {
        qWarning() << "McpController: stored export settings unreadable:" << parsed.error();
        return out;
    }
    return *parsed;
}

Expected<> McpController::setClipCanvas(int trackIndex, int clipIndex, const QVariantMap &requested,
                                        double atSeconds)
{
    // `scale` is the uniform shorthand; an explicit scaleX/scaleY wins over it.
    QVariantMap patch = requested;
    if (patch.contains(QStringLiteral("scale"))) {
        const QVariant uniform = patch.take(QStringLiteral("scale"));
        if (!patch.contains(QStringLiteral("scaleX")))
            patch.insert(QStringLiteral("scaleX"), uniform);
        if (!patch.contains(QStringLiteral("scaleY")))
            patch.insert(QStringLiteral("scaleY"), uniform);
    }
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return std::unexpected(QString());

    drift::Track &track = m_app->m_project.tracks()[trackIndex];
    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type == drift::ClipType::Audio)
        return std::unexpected(QString());

    static const QList<QPair<QString, QString>> kProps{
        {QStringLiteral("positionX"), QStringLiteral("positionX")},
        {QStringLiteral("positionY"), QStringLiteral("positionY")},
        {QStringLiteral("scaleX"), QStringLiteral("scaleX")},
        {QStringLiteral("scaleY"), QStringLiteral("scaleY")},
        {QStringLiteral("rotation"), QStringLiteral("rotation")},
        {QStringLiteral("rotationX"), QStringLiteral("rotationX")},
        {QStringLiteral("rotationY"), QStringLiteral("rotationY")},
        {QStringLiteral("z"), QStringLiteral("z")},
        {QStringLiteral("perspective"), QStringLiteral("perspective")},
        {QStringLiteral("anchorX"), QStringLiteral("anchorX")},
        {QStringLiteral("anchorY"), QStringLiteral("anchorY")},
        {QStringLiteral("anchorZ"), QStringLiteral("anchorZ")},
        {QStringLiteral("opacity"), QStringLiteral("opacity")},
        {QStringLiteral("lightIntensity"), QStringLiteral("lightIntensity")},
        {QStringLiteral("lightRange"), QStringLiteral("lightRange")},
        {QStringLiteral("lightCone"), QStringLiteral("lightCone")},
        {QStringLiteral("environmentRotation"), QStringLiteral("environmentRotation")},
    };
    // Would any of these writes become a keyframe? Only then does the time matter. Mirrors
    // keyTrackValue: a parked track takes the value on its first key whatever the time.
    bool keyed = false;
    for (const auto &[patchKey, prop] : kProps) {
        if (!patch.contains(patchKey))
            continue;
        const drift::KeyframeTrack<double> *keys = m_app->transformTrack(clip, prop);
        if (keys && keys->isAnimated() && !keys->enabled())
            continue;
        keyed |= m_app->m_recordKeyframes || (keys && keys->isAnimated());
    }
    const drift::TimeUs atUs = atSeconds >= 0.0 ? drift::secondsToUs(atSeconds) : m_app->m_playheadUs;
    if (keyed && (atUs < clip.timelineStart || atUs > clip.timelineEnd())) {
        return std::unexpected(
            QStringLiteral("this write sets keyframes, and %1 (%2 s) is outside the clip (%3-%4 s); "
                           "seek into it or pass at")
                .arg(atSeconds >= 0.0 ? QStringLiteral("at") : QStringLiteral("the playhead"))
                .arg(drift::usToSeconds(atUs))
                .arg(drift::usToSeconds(clip.timelineStart))
                .arg(drift::usToSeconds(clip.timelineEnd())));
    }

    if (patch.value(QStringLiteral("depthOcclude")).toBool()) {
        // Same refusals as setClipDepthOcclude: a flat clip has no pose to sort by, and the
        // dest-reading blend modes copy the canvas aside before a depth test could see it.
        const bool always3d = clip.type == drift::ClipType::Model3d || clip.type == drift::ClipType::Procedural;
        const bool to3d = always3d ? clip.layer3d
                          : patch.contains(QStringLiteral("layer3d"))
                              ? patch.value(QStringLiteral("layer3d")).toBool()
                              : clip.layer3d || patch.contains(QStringLiteral("rotationX"))
                                    || patch.contains(QStringLiteral("rotationY"))
                                    || patch.contains(QStringLiteral("z"))
                                    || patch.contains(QStringLiteral("perspective"));
        if (!to3d || clip.blendMode != drift::BlendMode::Normal) {
            return std::unexpected(to3d ? QStringLiteral("depth_occlude needs blend mode Normal")
                                        : QStringLiteral("depth_occlude needs a 3D layer (layer3d:true)"));
        }
    }

    const bool blurPatch = patch.contains(QStringLiteral("motionBlur")) || patch.contains(QStringLiteral("shutterAngle"))
                           || patch.contains(QStringLiteral("motionBlurQuality"));
    // Same refusals as setClipMotionBlur.
    if (blurPatch
        && (clip.type == drift::ClipType::Model3d
            || (clip.type == drift::ClipType::Adjustment
                && (clip.adjustmentKind == drift::AdjustmentKind::Camera
                    || clip.adjustmentKind == drift::AdjustmentKind::Transform
                    || clip.adjustmentKind == drift::AdjustmentKind::Light
                    || clip.adjustmentKind == drift::AdjustmentKind::Environment)))) {
        return std::unexpected(QStringLiteral("motion blur is not available on this clip type"));
    }

    const bool solidClip = clip.type == drift::ClipType::Model3d || clip.type == drift::ClipType::Procedural;
    // Checked before any write so a refused call leaves the other fields untouched.
    if (solidClip && patch.contains(QStringLiteral("layer3d")) && !patch.value(QStringLiteral("layer3d")).toBool())
        return std::unexpected(QStringLiteral("model and procedural clips are always 3D layers"));
    // Same refusals as setClipIgnoreCamera: adjustment clips draw no pixels of their own.
    if (patch.contains(QStringLiteral("ignoreCamera")) && clip.type == drift::ClipType::Adjustment)
        return std::unexpected(QStringLiteral("ignore_camera is not available on adjustment clips"));
    if ((patch.contains(QStringLiteral("sceneLighting")) || patch.contains(QStringLiteral("castShadow")))
        && !drift::takesSceneLights(clip)) {
        return std::unexpected(
            QStringLiteral("scene_lighting and cast_shadow are only for model, 3D text and procedural clips"));
    }
    if ((patch.contains(QStringLiteral("sceneToneMap")) || patch.contains(QStringLiteral("sceneExposure")))
        && !drift::takesSceneToneMap(clip)) {
        return std::unexpected(clip.type == drift::ClipType::Procedural
                                   ? QStringLiteral("a 3D scene sets its own tone map and exposure in scene:output")
                                   : QStringLiteral("scene_tone_map and scene_exposure are only for model, 3D text "
                                                    "and splat clips"));
    }
    if (patch.contains(QStringLiteral("sceneExposure"))) {
        const double exposure = patch.value(QStringLiteral("sceneExposure")).toDouble();
        if (!(exposure >= 0.0 && exposure <= drift::kMaxSceneExposure))
            return std::unexpected(QStringLiteral("scene_exposure must be 0 to 8"));
    }

    const drift::Project before = m_app->m_project;
    // Inside the clip by the check above whenever the write keys; a constant write ignores it.
    const drift::TimeUs relative = qBound<drift::TimeUs>(0, atUs - clip.timelineStart, clip.timelineDuration);
    bool any = false;
    // The edit rule: keys at the playhead only where the property already animates or record is
    // on; a static property takes the value everywhere, as the tool describes.
    auto write = [&](const QString &patchKey, const QString &prop) {
        if (!patch.contains(patchKey))
            return;
        any = m_app->writeClipProp(clip, prop, relative, patch.value(patchKey).toDouble(), drift::KeyWrite::Edit,
                                   m_app->m_recordKeyframes)
              || any;
    };
    // From the same table as the pre-scan, so the two can't disagree about what gets written.
    for (const auto &[patchKey, prop] : kProps)
        write(patchKey, prop);
    // After the value writes, so an explicit layer3d:false wins over their auto-enable.
    if (patch.contains(QStringLiteral("layer3d")) && clip.type != drift::ClipType::Model3d
        && clip.type != drift::ClipType::Procedural) {
        clip.layer3d = patch.value(QStringLiteral("layer3d")).toBool();
        if (!clip.layer3d)
            m_app->clearPose3d(clip);
        any = true;
    }
    if (patch.contains(QStringLiteral("depthOcclude"))) {
        const bool enable = patch.value(QStringLiteral("depthOcclude")).toBool();
        any = any || clip.depthOcclude != enable;
        clip.depthOcclude = enable && clip.layer3d;
    }
    if (patch.contains(QStringLiteral("ignoreCamera"))) {
        const bool enable = patch.value(QStringLiteral("ignoreCamera")).toBool();
        any = any || clip.ignoreCamera != enable;
        clip.ignoreCamera = enable;
    }
    if (patch.contains(QStringLiteral("sceneLighting"))) {
        const drift::SceneLighting next =
            drift::sceneLightingFromString(patch.value(QStringLiteral("sceneLighting")).toString());
        any = any || clip.sceneLighting != next;
        clip.sceneLighting = next;
    }
    if (patch.contains(QStringLiteral("castShadow"))) {
        const bool enable = patch.value(QStringLiteral("castShadow")).toBool();
        any = any || clip.castShadow != enable;
        clip.castShadow = enable;
    }
    if (patch.contains(QStringLiteral("sceneToneMap"))) {
        const drift::SceneToneMap next =
            drift::sceneToneMapFromString(patch.value(QStringLiteral("sceneToneMap")).toString());
        any = any || clip.sceneToneMap != next;
        clip.sceneToneMap = next;
    }
    if (patch.contains(QStringLiteral("sceneExposure"))) {
        const double next = patch.value(QStringLiteral("sceneExposure")).toDouble();
        any = any || clip.sceneExposure != next;
        clip.sceneExposure = next;
    }
    if (blurPatch) {
        drift::ClipMotionBlur next = clip.motionBlur;
        if (patch.contains(QStringLiteral("motionBlur")))
            next.enabled = patch.value(QStringLiteral("motionBlur")).toBool();
        if (patch.contains(QStringLiteral("shutterAngle")))
            next.shutterAngle = patch.value(QStringLiteral("shutterAngle")).toDouble();
        if (patch.contains(QStringLiteral("motionBlurQuality")))
            next.quality = drift::motionBlurQualityFromString(patch.value(QStringLiteral("motionBlurQuality")).toString());
        any = any || !(clip.motionBlur == next);
        clip.motionBlur = next;
    }
    // Every refusal is above, so nothing to write means it is already so: a success with no undo step.
    if (!any)
        return {};

    if (!m_undoSuspended) {
        m_app->pushProjectEdit(before, QStringLiteral("MCP canvas"));
        m_app->finishEdit(QStringLiteral("MCP canvas"));
    } else {
        m_app->emitPreviewFrame();
    }
    return {};
}

namespace {
QString newCapturePath(const QString &dir, const QString &prefix, const QString &ext);
} // namespace

QJsonObject McpController::captureFrame(double atSeconds, bool full, bool editor3d, const QString &outPath,
                                         bool overwrite)
{
    using namespace drift::mcp;
    m_app->setPlaying(false);

    const drift::TimeUs timeUs =
        atSeconds < 0.0 ? m_app->m_playheadUs : qMax<drift::TimeUs>(0, drift::secondsToUs(atSeconds));
    const auto snapshot = std::make_shared<const drift::Project>(m_app->m_project.detachedCopy());
    FrameCompositor::RenderOptions options;
    if (!full) {
        const int longEdge = qMax(snapshot->width(), snapshot->height());
        if (longEdge > 1280)
            options.previewScale = 1280.0 / double(longEdge);
    }
    if (editor3d) {
        options.editor.active = true;
        options.editor.view = m_app->preview()->currentView();
    }

    auto frame = std::make_shared<QImage>();
    QEventLoop loop;
    (void)QtConcurrent::run([snapshot, timeUs, options, frame, &loop]() {
        FrameCompositor compositor;
        compositor.setProject(snapshot.get());
        *frame = compositor.compositeAt(timeUs, options);
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();

    if (frame->isNull())
        return textResult(err("capture_failed", QStringLiteral("Compositor returned no frame")), true);

    QJsonObject meta = ok({
        {QStringLiteral("at"), drift::usToSeconds(timeUs)},
        {QStringLiteral("w"), frame->width()},
        {QStringLiteral("h"), frame->height()},
        {QStringLiteral("full"), full},
    });
    if (editor3d)
        meta.insert(QStringLiteral("view"), QStringLiteral("editor3d"));
    if (timeUs > snapshot->durationUs()) {
        meta.insert(QStringLiteral("beyond_end"), true);
        meta.insert(QStringLiteral("dur"), drift::usToSeconds(snapshot->durationUs()));
    }
    meta = compactJson(meta);

    if (full || !outPath.isEmpty()) {
        const QString target = !outPath.isEmpty()
            ? outPath
            : newCapturePath(m_imageLog->sessionDir(), QStringLiteral("capture"), QStringLiteral("png"));
        bool written = false;
        // Only an existing file needs replacing; a new path takes the plain exclusive create
        // below, which honours the umask like any other new file.
        const QFileInfo existing(target);
        const bool replacing = existing.exists() || existing.isSymLink();
        // A rename only needs the folder to be writable; respect a file the user made read-only.
        if (overwrite && existing.exists() && !existing.isSymLink() && !existing.isWritable())
            return textResult(err("capture_failed", QStringLiteral("%1 is read-only").arg(target)), true);
        if (overwrite && replacing && !outPath.isEmpty() && !target.isEmpty()) {
            // Written to a temp file beside the target, then renamed onto the literal name. A
            // POSIX rename replaces the directory entry itself, so a symlink there -- even one
            // swapped in while the frame was rendering -- is replaced, never followed.
            QString tempName;
            bool saved = false;
            {
                // Scoped so the temp file's handle is released before the rename (Windows keeps
                // it open past close() and would refuse both the rename and the cleanup).
                QTemporaryFile temp(QFileInfo(target).absolutePath() + QStringLiteral("/.capture-XXXXXX.png"));
                temp.setAutoRemove(false);
                if (temp.open()) {
                    tempName = temp.fileName();
                    saved = frame->save(&temp, "PNG") && temp.flush();
                }
            }
            // QTemporaryFile creates 0600: carry the replaced file's permissions over (a symlink
            // being replaced keeps the private default), and don't replace anything if that fails.
            if (saved && !existing.isSymLink())
                saved = QFile::setPermissions(tempName, existing.permissions());
            if (saved) {
                std::error_code renameError;
                std::filesystem::rename(QFile::encodeName(tempName).toStdString(),
                                        QFile::encodeName(target).toStdString(), renameError);
                written = !renameError;
            }
            if (!written && !tempName.isEmpty())
                QFile::remove(tempName);
        } else {
            // NewOnly fails if anything (a symlink too) appeared meanwhile: never replaced silently.
            QFile file(target);
            written = !target.isEmpty() && file.open(QIODevice::WriteOnly | QIODevice::NewOnly);
            if (written && !frame->save(&file, "PNG")) {
                file.remove(); // don't leave an empty file at the agent's path
                written = false;
            }
        }
        if (!written)
            return textResult(err("capture_failed", QStringLiteral("Could not write PNG")), true);
        QJsonObject withPath = meta;
        withPath.insert(QStringLiteral("path"), target);
        if (const QString url = drift::mcp::workspace::fileUrl(target); !url.isEmpty())
            withPath.insert(QStringLiteral("url"), url);
        return textResult(withPath);
    }

    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    if (!frame->save(&buffer, "JPEG", 80))
        return textResult(err("capture_failed", QStringLiteral("Could not encode JPEG")), true);

    QJsonArray content;
    content.append(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("text")},
        {QStringLiteral("text"), QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact))},
    });
    content.append(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("image")},
        {QStringLiteral("mimeType"), QStringLiteral("image/jpeg")},
        {QStringLiteral("data"), QString::fromLatin1(jpeg.toBase64())},
    });
    return {{QStringLiteral("content"), content}, {QStringLiteral("isError"), false}};
}

void McpController::bumpEditRevision(ChangeKind kind)
{
    ++m_editRevision;
    recordChange(kind);
}

void McpController::startChangeFeed()
{
    if (m_changeFeedOn)
        return;
    m_changeFeedOn = true;
    m_changeFeedFloor = m_editRevision;
    m_changeBase = std::make_shared<const drift::Project>(m_app->m_project);
}

void McpController::recordChange(ChangeKind kind)
{
    const bool byAgent = std::exchange(m_nextChangeByAgent, false) || inAgentCall();
    // A batch is one entry, logged when it ends (its ops' own finishes are inside it). It takes
    // the kind its ops share (a batch of undos is an undo); mixed kinds read as an edit.
    if (m_batchDepth > 0) {
        if (!m_batchKind)
            m_batchKind = kind;
        else if (*m_batchKind != kind)
            m_batchKind = ChangeKind::Edit;
        return;
    }
    QString label = std::exchange(m_pendingChangeLabel, QString());
    if (const std::optional<ChangeKind> batch = std::exchange(m_batchKind, std::nullopt); batch && kind == ChangeKind::Edit)
        kind = *batch;
    if (!m_changeFeedOn)
        return;
    if (label.isEmpty())
        label = kind == ChangeKind::Undo ? m_app->m_undoStack.redoText() : m_app->m_undoStack.undoText();
    ChangeEntry entry;
    entry.revision = m_editRevision;
    entry.source = byAgent ? QStringLiteral("mcp") : QStringLiteral("ui");
    entry.kind = kind == ChangeKind::Undo   ? QStringLiteral("undo")
                 : kind == ChangeKind::Redo ? QStringLiteral("redo")
                                            : QStringLiteral("edit");
    entry.label = label;
    entry.state = std::make_shared<const drift::Project>(m_app->m_project);
    m_changeLog.append(entry);

    // Unread snapshots are bounded (fewer for a big project: each holds a copy of every clip): past
    // the limit the oldest go, and the entries that needed one keep only their label.
    int clipCount = 0;
    std::as_const(m_app->m_project).forEachTrackList([&clipCount](const QList<drift::Track> &tracks) {
        for (const drift::Track &track : tracks)
            clipCount += int(track.clips.size());
    });
    const int budget = qBound(4, kChangeSnapshotClips / qMax(1, clipCount), kChangeSnapshots);
    int held = m_changeBase ? 1 : 0;
    for (const ChangeEntry &e : std::as_const(m_changeLog))
        held += e.state ? 1 : 0;
    for (int i = -1; held > budget && i < m_changeLog.size() - 1; ++i) {
        std::shared_ptr<const drift::Project> &state = i < 0 ? m_changeBase : m_changeLog[i].state;
        if (!state)
            continue;
        state.reset();
        --held;
        // The entry it ended and the one it started.
        if (i >= 0 && !m_changeLog[i].computed)
            m_changeLog[i].detailDropped = true;
        if (!m_changeLog[i + 1].computed)
            m_changeLog[i + 1].detailDropped = true;
    }
    if (m_changeLog.size() > kChangeLogSize) {
        m_changeFeedFloor = m_changeLog.first().revision;
        m_changeBase = m_changeLog.first().state;
        m_changeLog.removeFirst();
    }
}

void McpController::computeChange(int index)
{
    ChangeEntry &entry = m_changeLog[index];
    if (entry.computed)
        return;
    std::shared_ptr<const drift::Project> &from = index == 0 ? m_changeBase : m_changeLog[index - 1].state;
    if (!entry.detailDropped && from && entry.state)
        entry.diff = drift::projectDiffToJson(drift::diffProjects(*from, *entry.state));
    else
        entry.detailDropped = true;
    entry.computed = true;
    // A snapshot ends one entry and starts the next: it goes once both are worked out.
    if (index == 0 || m_changeLog.at(index - 1).computed)
        from.reset();
    if (index + 1 < m_changeLog.size() && m_changeLog.at(index + 1).computed)
        entry.state.reset();
}

QJsonObject McpController::changesSince(int since, int limit)
{
    using namespace drift::mcp;
    QJsonArray changes;
    int returned = 0;
    bool more = false;
    for (int i = 0; i < m_changeLog.size(); ++i) {
        if (m_changeLog.at(i).revision <= since)
            continue;
        computeChange(i);
        const ChangeEntry &entry = m_changeLog.at(i);
        // Nothing in the project changed (a timeline switch, a refresh): not an edit to report.
        if (!entry.detailDropped && entry.diff.isEmpty())
            continue;
        if (returned == limit) {
            more = true;
            break;
        }
        QJsonObject row = entry.diff;
        row.insert(QStringLiteral("revision"), entry.revision);
        row.insert(QStringLiteral("source"), entry.source);
        row.insert(QStringLiteral("kind"), entry.kind);
        if (!entry.label.isEmpty())
            row.insert(QStringLiteral("label"), entry.label);
        if (entry.detailDropped)
            row.insert(QStringLiteral("detail"), false);
        changes.append(row);
        ++returned;
    }
    QJsonObject out{{QStringLiteral("revision"), m_editRevision}, {QStringLiteral("changes"), changes}};
    if (more)
        out.insert(QStringLiteral("more"), true);
    // Edits before the feed started, or dropped from the log, are not listed.
    if (since >= 0 && since < m_changeFeedFloor) {
        out.insert(QStringLiteral("truncated"), true);
        out.insert(QStringLiteral("from_revision"), m_changeFeedFloor);
    }
    return ok(out);
}

Expected<drift::Project> McpController::projectForState(const QString &state) const
{
    const QString needle = state.trimmed();
    if (needle.isEmpty() || needle.compare(QLatin1String("head"), Qt::CaseInsensitive) == 0)
        return m_app->m_project;
    if (needle.size() < 8) {
        return std::unexpected(QStringLiteral("%1: give a hash of 8+ characters or \"head\"").arg(needle));
    }
    const int onStack = m_app->historyIndexForHash(needle);
    if (onStack >= 0) {
        if (auto project = m_app->historyProjectAt(onStack))
            return *project;
        return std::unexpected(QString());
    }
    QFileInfo snapshot;
    int matches = 0;
    for (const QFileInfo &info : AppController::historySnapshots(QDir::Name)) {
        if (info.completeBaseName().startsWith(needle, Qt::CaseInsensitive)) {
            ++matches;
            snapshot = info;
        }
    }
    if (matches != 1) {
        return std::unexpected(matches == 0 ? QStringLiteral("No history version or snapshot matches %1").arg(needle)
                                            : QStringLiteral("%1 matches several snapshots; give more characters").arg(needle));
    }
    auto loaded = AppController::readHistorySnapshot(snapshot);
    if (!loaded)
        return std::unexpected(loaded.error());
    return std::move(loaded->project);
}

QJsonObject McpController::diffStates(const QString &from, const QString &to) const
{
    using namespace drift::mcp;
    m_app->flushUndoHistoryTrim();
    const Expected<drift::Project> a = projectForState(from);
    if (!a)
        return err("not_found", a.error());
    const Expected<drift::Project> b = projectForState(to);
    if (!b)
        return err("not_found", b.error());
    QJsonObject out = drift::projectDiffToJson(drift::diffProjects(*a, *b));
    out.insert(QStringLiteral("same"), out.isEmpty());
    return ok(out);
}

QJsonObject McpController::dirtyDetail() const
{
    const drift::ProjectDiff diff = drift::diffProjects(m_app->projectFile()->savedProject(), m_app->m_project);
    // Saved with the project but not part of the cut: what the editor's view or bookkeeping
    // changed. Everything else in the diff is the timeline.
    static const QStringList kOtherSettings{QStringLiteral("bookmarks"), QStringLiteral("work_area"),
                                            QStringLiteral("project_info")};
    QStringList other;
    bool timeline = !diff.clips.isEmpty() || !diff.assets.isEmpty();
    for (const QString &setting : diff.settings) {
        if (kOtherSettings.contains(setting))
            other.append(setting);
        else
            timeline = true;
    }
    for (const drift::TrackDiff &track : diff.tracks) {
        if (track.change == QLatin1String("changed") && track.fields == QStringList{QStringLiteral("view")}) {
            if (!other.contains(QStringLiteral("track_view")))
                other.append(QStringLiteral("track_view"));
        } else {
            timeline = true;
        }
    }
    if (m_app->projectFile()->savedProject().openSequenceTabs() != m_app->m_project.openSequenceTabs())
        other.append(QStringLiteral("sequence_tabs"));
    if (m_app->projectFile()->savedProject().teleprompterScript() != m_app->m_project.teleprompterScript())
        other.append(QStringLiteral("teleprompter_script"));
    if (m_app->projectFile()->packagesUnsaved())
        other.append(QStringLiteral("procedural_packages"));
    QJsonObject out = drift::projectDiffToJson(diff);
    const bool dirty = m_app->projectFile()->hasUnsavedChanges();
    out.insert(QStringLiteral("dirty"), dirty);
    out.insert(QStringLiteral("timeline"), timeline);
    out.insert(QStringLiteral("other"), QJsonArray::fromStringList(other));
    // Unsaved, yet nothing the diff compares differs: something it doesn't cover (an effect
    // package, a transcript, ...) or an edit that was made and undone back to the saved state.
    if (dirty && !timeline && other.isEmpty())
        out.insert(QStringLiteral("unknown"), true);
    return out;
}

void McpController::beginAgentCall()
{
    startChangeFeed();
    m_agentCalls.append({QThread::currentThread()->loopLevel(), m_agentCallsPaused});
}

void McpController::endAgentCall()
{
    if (!m_agentCalls.isEmpty())
        m_agentCalls.removeLast();
    // From the event loop, once the transport thread has its reply and is free again.
    if (m_agentCalls.isEmpty() && (m_pendingStop || m_pendingRotate))
        QTimer::singleShot(0, this, &McpController::applyPendingTransportChange);
}

bool McpController::inAgentCall() const
{
    if (m_agentCalls.isEmpty())
        return false;
    const AgentCallFrame &call = m_agentCalls.last();
    return QThread::currentThread()->loopLevel() == call.loopLevel && m_agentCallsPaused == call.pausedAtStart;
}

drift::EffectStackPreset McpController::effectStackOf(int trackIndex, int clipIndex) const
{
    return m_app->effectStackFor(trackIndex, clipIndex, -1, -1);
}

void McpController::appendEffectStack(int trackIndex, int clipIndex, const drift::EffectStackPreset &stack)
{
    m_app->applyEffectStack(trackIndex, clipIndex, stack, QStringLiteral("Copy effects"));
}

void McpController::warn(const QString &message)
{
    if (m_batchDepth > 0) {
        m_pendingWarning = message;
        return;
    }
    m_app->setLastMessage(message, QStringLiteral("warning"));
}

void McpController::beginBatch()
{
    if (m_batchDepth++ == 0) {
        m_batchBefore = m_app->m_project.detachedCopy();
        m_batchRevision = m_editRevision;
        m_undoSuspended = true;
    }
}

bool McpController::batchChangedProject() const
{
    // Only meaningful between beginBatch and endBatch; outside one it answers true, the safe way.
    // The revision first: it is free, and it also covers state the saved form leaves out. So this
    // only ever reports "unchanged" for ops that returned before reaching finishEdit.
    return m_editRevision != m_batchRevision
           || m_batchBefore.contentHash() != m_app->m_project.contentHash();
}


bool McpController::editOpen() const
{
    // A multicam session keeps its recorded cuts outside the project, and an edit ends it: a
    // rollback couldn't bring it back.
    return m_batchDepth > 0 || m_app->m_previewDragActive || m_app->m_multicamActive;
}

void McpController::setRollbackPoint()
{
    // Captured the way undo captures it, then copied out: the shared flag stays down, so an undo
    // step that lands mid-batch doesn't snap the selection back.
    m_app->captureSelectionClipIds();
    m_app->m_undoSelectionCaptured = false;
    m_rollback = std::make_unique<RollbackPoint>(RollbackPoint{
        m_app->m_undoSelectionIds, m_app->m_undoPrimaryId, m_app->m_undoTransitionLeftClipId,
        m_app->projectFile()->hasUnsavedChanges(), m_app->playheadUs(), m_app->beatState()});
}

void McpController::rollbackBatch()
{
    if (m_batchDepth <= 0 || !m_rollback)
        return;
    const std::unique_ptr<RollbackPoint> point = std::move(m_rollback);
    // As an undo restores a snapshot: transcripts and the teleprompter script aren't part of the
    // undoable state, so what landed in them meanwhile stays (and keeps the project unsaved).
    const auto transcripts = m_app->m_project.transcripts();
    const QString teleprompterScript = m_app->m_project.teleprompterScript();
    const bool keptChanges = transcripts != m_batchBefore.transcripts()
                             || teleprompterScript != m_batchBefore.teleprompterScript();
    m_app->m_project = m_batchBefore.detachedCopy();
    m_app->m_project.setTranscripts(transcripts);
    m_app->m_project.setTeleprompterScript(teleprompterScript);
    m_app->m_tracksCacheValid = false;
    m_app->m_durationCacheValid = false;
    m_app->m_undoSelectionIds = point->selectionIds;
    m_app->m_undoPrimaryId = point->primaryId;
    m_app->m_undoTransitionLeftClipId = point->transitionLeftClipId;
    m_app->m_undoSelectionCaptured = true;
    m_app->syncAfterProjectSwap();
    m_app->m_undoSelectionCaptured = false;
    m_app->projectFile()->setDirty(point->dirty || keptChanges || m_app->projectFile()->packagesUnsaved());
    // Playing, the engine clock owns the playhead (see finishEdit).
    if (!m_app->playing())
        m_app->setPlayheadUs(point->playheadUs);
    m_app->restoreBeatState(point->beats);
    // A warning from an op that was rolled back no longer applies.
    m_pendingWarning.clear();
    emit m_app->undoStackChanged();
}

void McpController::endBatch(const QString &text, bool pushUndo)
{
    if (m_batchDepth <= 0)
        return;
    if (--m_batchDepth > 0)
        return;
    m_rollback.reset();
    m_undoSuspended = false;
    if (m_app->m_previewDragActive) {
        m_app->m_previewDragActive = false;
        m_app->m_previewDragAuto = false;
        m_app->m_previewDragDirty = false;
        m_app->m_previewAutoCommit->stop();
        emit m_app->previewDragActiveChanged();
    }
    if (pushUndo)
        m_app->pushProjectEdit(m_batchBefore, text, false);
    m_pendingChangeLabel = text;
    m_app->finishEdit(text);
    m_batchBefore = {};
    // After the finishEdit above, which clears the status line.
    if (!m_pendingWarning.isEmpty())
        m_app->setLastMessage(std::exchange(m_pendingWarning, QString()), QStringLiteral("warning"));
}

namespace {

constexpr int kMcpSheetMaxTiles = 20;
constexpr int kMcpSheetMaxCandidates = 120;
constexpr int kMcpSheetMinTile = 120;
constexpr int kMcpSheetMaxTile = 720;
constexpr int kMcpSheetHashEdge = 160;
constexpr int kMcpActivityMinSamples = 8;
constexpr int kMcpActivityMaxSamples = 600;
constexpr double kMcpActivityMaxSeconds = 3600.0;
constexpr int kMcpActivityScanWidth = 64;

// Agent captures are a look, not project media: they go to the session's agent-image cache
// folder (deleted when Drift quits, or swept after a day if it crashed), not the project's media dir, which a save bundles.
QString newCapturePath(const QString &dir, const QString &prefix, const QString &ext)
{
    if (dir.isEmpty() || !QDir().mkpath(dir))
        return {};
    return QDir(dir).filePath(QStringLiteral("%1-%2.%3")
                                  .arg(prefix, QUuid::createUuid().toString(QUuid::WithoutBraces), ext));
}

// One decode cursor for the sheet/activity reads so they never share one with playback.
constexpr quint64 kFrameSheetStreamId = 0xA5'11'5C'A4'00'00'00'07ull;

// Where the frames come from: the composited timeline, or one clip's source file.
struct FrameSource
{
    std::shared_ptr<const drift::Project> project;
    QString path;          // source mode when non-empty
    int rotationCorrection = 0;
    bool source() const { return !path.isEmpty(); }
    int longEdge() const { return qMax(project->width(), project->height()); }

    QImage render(FrameCompositor &compositor, double seconds, int maxW, int maxH) const
    {
        const drift::TimeUs us = qMax<drift::TimeUs>(0, drift::secondsToUs(seconds));
        if (source())
            return ClipReaderPool::instance().readVideoFrame(path, kFrameSheetStreamId, us, maxW, maxH,
                                                             rotationCorrection);
        FrameCompositor::RenderOptions options;
        options.previewScale =
            qBound(kMinPreviewScale, double(maxW) / double(longEdge()), 1.0);
        return compositor.compositeAt(us, options);
    }
};

double clipLocalToTimelineSeconds(const drift::Clip &clip, drift::TimeUs sourceUs)
{
    return drift::usToSeconds(clip.timelineStart + clip.sourceUsToClipLocalUs(sourceUs));
}

QByteArray encodeJpeg(const QImage &image, int quality)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPEG", quality);
    return bytes;
}

QVector<float> blockingMixedPeaks(const drift::Project &snap, double startSeconds, double durSeconds,
                                  int buckets)
{
    const int rate = 8000;
    const qint64 frames = static_cast<qint64>(durSeconds * rate);
    if (frames <= 0 || buckets <= 0)
        return {};
    const drift::TimeUs startUs = drift::secondsToUs(startSeconds);
    auto raw = std::make_shared<QVector<float>>();
    QEventLoop loop;
    (void)QtConcurrent::run([snap, startUs, frames, buckets, raw, &loop]() {
        AudioMixer mixer;
        mixer.setProject(&snap);
        mixer.setSpatialEnabled(false);
        *raw = MediaWaveform::mixedPeaks(
            frames, rate, static_cast<int>(qMin<qint64>(buckets, frames)),
            [&mixer, startUs](float *out, qint64 frameOffset, int maxFrames) {
                const drift::TimeUs at = startUs + frameOffset * drift::kUsPerSecond / rate;
                mixer.mix(at, maxFrames, rate, out);
                return maxFrames;
            });
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();
    return *raw;
}

} // namespace

QJsonObject McpController::frameSheet(const FrameSheetRequest &request)
{
    using namespace drift::mcp;
    using namespace drift::framesheet;
    m_app->setPlaying(false);

    FrameSource src;
    src.project = std::make_shared<const drift::Project>(m_app->m_project.detachedCopy());
    const bool sourceMode = request.track >= 0 || request.clip >= 0;
    drift::Clip clip;
    if (sourceMode) {
        const auto &tracks = src.project->tracks();
        if (request.track < 0 || request.track >= tracks.size() || request.clip < 0
            || request.clip >= tracks.at(request.track).clips.size())
            return err("not_found", QStringLiteral("no clip at track %1 index %2")
                                        .arg(request.track).arg(request.clip));
        clip = tracks.at(request.track).clips.at(request.clip);
        if (clip.path.isEmpty() || clip.type != drift::ClipType::Video)
            return err("type_mismatch", QStringLiteral("clip has no video file; omit clip to render the composition"));
        src.path = clip.path;
        src.rotationCorrection = clip.rotationCorrection;
    } else if (src.project->durationUs() <= 0) {
        return err("not_found", QStringLiteral("Timeline is empty"));
    }

    double start = 0.0;
    double end = 0.0;
    if (sourceMode) {
        start = drift::usToSeconds(clip.srcIn);
        end = drift::usToSeconds(clip.srcOut);
    } else if (src.project->hasWorkArea()) {
        start = drift::usToSeconds(src.project->workAreaInUs());
        end = drift::usToSeconds(src.project->workAreaOutUs());
    } else {
        end = drift::usToSeconds(src.project->durationUs());
    }
    if (request.start >= 0.0)
        start = request.start;
    if (request.end >= 0.0)
        end = request.end;
    if (end <= start)
        return err("bad_args", QStringLiteral("end must be > start (got %1..%2)").arg(start).arg(end));

    const int n = qBound(1, request.n, kMcpSheetMaxTiles);
    QString sample = request.sample.isEmpty() ? QStringLiteral("changes") : request.sample;
    QList<double> candidates;
    QJsonArray unscanned;
    QList<QPair<QString, int>> sceneOf;   // parallel to candidates in scenes mode

    if (!request.at.isEmpty()) {
        sample = QStringLiteral("at");
        for (double t : request.at) {
            if (candidates.size() >= kMcpSheetMaxTiles)
                break;
            candidates.append(t);
        }
    } else if (sample == QLatin1String("scenes")) {
        QList<QPair<double, QPair<QString, int>>> hits;
        const auto collect = [&](const drift::Clip &c) {
            drift::SceneAnalysis analysis;
            if (!drift::loadCachedAnalysis(m_app->scenes()->sceneRequestFor(c, true, 0.0), &analysis)
                && !drift::loadCachedAnalysis(m_app->scenes()->sceneRequestFor(c, false, 0.0), &analysis)) {
                unscanned.append(c.id);
                const double t = sourceMode ? drift::usToSeconds(c.srcIn)
                                            : drift::usToSeconds(c.timelineStart);
                if (t >= start && t < end)
                    hits.append({t, {c.id, -1}});
                return;
            }
            for (int i = 0; i < analysis.scenes.size(); ++i) {
                const drift::TimeUs thumb = analysis.scenes.at(i).thumbnailUs;
                const double t = sourceMode ? drift::usToSeconds(thumb)
                                            : clipLocalToTimelineSeconds(c, thumb);
                if (t >= start && t < end)
                    hits.append({t, {c.id, i}});
            }
        };
        if (sourceMode) {
            collect(clip);
        } else {
            for (const drift::Track &track : src.project->tracks()) {
                if (track.type != drift::TrackType::Video)
                    continue;
                for (const drift::Clip &c : track.clips) {
                    if (c.type != drift::ClipType::Video || c.path.isEmpty())
                        continue;
                    if (drift::usToSeconds(c.timelineEnd()) <= start
                        || drift::usToSeconds(c.timelineStart) >= end)
                        continue;
                    collect(c);
                }
            }
        }
        std::sort(hits.begin(), hits.end(),
                  [](const auto &a, const auto &b) { return a.first < b.first; });
        for (int i : selectUniform(hits.size(), qMin(n, int(hits.size())))) {
            candidates.append(hits.at(i).first);
            sceneOf.append(hits.at(i).second);
        }
        if (candidates.isEmpty())
            return err("not_found", QStringLiteral("No scanned shots in %1..%2 — call detect_scenes first or use sample:\"uniform\"").arg(start).arg(end));
    } else if (sample == QLatin1String("uniform")) {
        for (int i = 0; i < n; ++i)
            candidates.append(start + (end - start) * i / n);
    } else if (sample == QLatin1String("changes")) {
        const int count = qBound(n, int((end - start) * 4.0), kMcpSheetMaxCandidates);
        for (int i = 0; i < count; ++i)
            candidates.append(start + (end - start) * i / count);
    } else {
        return err("bad_args", QStringLiteral("sample must be one of changes, uniform, scenes"));
    }

    const bool changes = sample == QLatin1String("changes");
    const int minChange = qBound(1, request.minChange, 32);
    const int tileWidth = request.tileWidth > 0
                              ? qBound(kMcpSheetMinTile, request.tileWidth, kMcpSheetMaxTile)
                              : 0;

    struct Result
    {
        QList<int> kept;
        int skipped = 0;
        bool dropped = false;
        Layout layout;
        QList<QImage> tiles;
        QList<int> diff;
        QImage sheet;
        double aspect = 16.0 / 9.0;
    };
    auto result = std::make_shared<Result>();
    const bool label = request.label;
    const int cols = request.cols;
    QEventLoop loop;
    (void)QtConcurrent::run([=, &loop]() {
        FrameCompositor compositor;
        compositor.setProject(src.project.get());

        if (changes) {
            QList<quint64> hashes;
            for (double t : candidates) {
                const QImage frame = src.render(compositor, t, kMcpSheetHashEdge, kMcpSheetHashEdge * 9 / 16);
                if (!frame.isNull() && hashes.isEmpty())
                    result->aspect = double(frame.width()) / double(qMax(1, frame.height()));
                hashes.append(dHash(frame));
            }
            const Selection all = selectChanges(hashes, minChange, 4, hashes.size());
            const Selection sel = all.kept.size() > n ? selectChanges(hashes, minChange, 4, n) : all;
            result->kept = sel.kept;
            result->skipped = sel.skipped;
            result->dropped = all.kept.size() > n;
        } else {
            for (int i = 0; i < candidates.size(); ++i)
                result->kept.append(i);
        }

        if (!src.source())
            result->aspect = double(src.project->width()) / double(qMax(1, src.project->height()));
        else if (!changes && !candidates.isEmpty()) {
            const QImage probe = src.render(compositor, candidates.first(), kMcpSheetHashEdge, kMcpSheetHashEdge);
            if (!probe.isNull())
                result->aspect = double(probe.width()) / double(qMax(1, probe.height()));
        }

        result->layout = layoutFor(result->kept.size(), result->aspect, cols, tileWidth);
        QList<Tile> tiles;
        quint64 previous = 0;
        for (int k = 0; k < result->kept.size(); ++k) {
            const double t = candidates.at(result->kept.at(k));
            Tile tile;
            tile.image = src.render(compositor, t, result->layout.tile.width(), result->layout.tile.height());
            if (label)
                tile.label = QStringLiteral("#%1 %2s").arg(k).arg(QString::number(t, 'f', 2));
            const quint64 hash = dHash(tile.image);
            result->diff.append(k == 0 ? 0 : hammingDistance(previous, hash));
            previous = hash;
            tiles.append(tile);
        }
        result->sheet = compose(result->layout, tiles, label);
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();

    if (result->sheet.isNull() || result->kept.isEmpty())
        return err("capture_failed", QStringLiteral("Compositor returned no frame"));

    const double materialStart = sourceMode ? drift::usToSeconds(clip.srcIn) : 0.0;
    const double materialEnd = sourceMode ? drift::usToSeconds(clip.srcOut)
                                          : drift::usToSeconds(src.project->durationUs());
    int outside = 0;
    QJsonArray frames;
    for (int k = 0; k < result->kept.size(); ++k) {
        const int idx = result->kept.at(k);
        const double t = candidates.at(idx);
        QJsonObject row{{QStringLiteral("i"), k},
                        {QStringLiteral("t"), round3(t)},
                        {QStringLiteral("diff"), result->diff.at(k)}};
        if (t < materialStart || t >= materialEnd) {
            row.insert(QStringLiteral("beyond_end"), true);
            ++outside;
        }
        if (sourceMode)
            row.insert(QStringLiteral("tl"), round3(clipLocalToTimelineSeconds(clip, drift::secondsToUs(t))));
        // On the timeline: the footage showing there and from where in its source, with what sits
        // over it (jmn8718/Drift#42). Tracks from the top, as the compositor stacks them. One clip
        // per track stands for it: the one that started first where clips overlap. The compositor
        // draws them all; a transition's other side is named in `with`.
        if (!sourceMode && sceneOf.isEmpty()) {
            const drift::TimeUs at = drift::secondsToUs(qMax(0.0, t));
            const QList<drift::Track> &tracks = src.project->tracks();
            QJsonArray over;
            QString topId;
            int topTrack = -1;
            const auto showingOn = [&](const drift::Track &track) -> const drift::Clip * {
                if (track.hidden || track.isAdjustment() || track.type == drift::TrackType::Audio)
                    return nullptr;
                const drift::Clip *showing = nullptr;
                for (const drift::Clip &c : track.clips)
                    if (c.type != drift::ClipType::Audio && at >= c.timelineStart && at < c.timelineEnd()
                        && (!showing || c.timelineStart < showing->timelineStart))
                        showing = &c;
                return showing;
            };
            // Video or a composite below: an image above it is a logo or a sticker, not the footage.
            const auto movingBelow = [&](int from) {
                for (int below = from + 1; below < tracks.size(); ++below)
                    if (const drift::Clip *c = showingOn(tracks.at(below)))
                        if (c->type == drift::ClipType::Video || c->type == drift::ClipType::Composite)
                            return true;
                return false;
            };
            for (int tr = 0; tr < tracks.size(); ++tr) {
                const drift::Clip *showing = showingOn(tracks.at(tr));
                if (!showing)
                    continue;
                const bool footage = showing->type == drift::ClipType::Video
                                     || showing->type == drift::ClipType::Composite
                                     || (showing->type == drift::ClipType::Image && !movingBelow(tr));
                if (!footage) {
                    if (topId.isEmpty()) {
                        topId = showing->id;
                        topTrack = tr;
                    }
                    over.append(showing->id);
                    continue;
                }
                row.insert(QStringLiteral("clip"), showing->id);
                row.insert(QStringLiteral("track"), tr);
                // Source time for video only: a still (or a freeze frame) shows the same picture
                // throughout.
                if (showing->type == drift::ClipType::Video)
                    row.insert(QStringLiteral("src"), round3(drift::usToSeconds(showing->timelineToSourceUs(at))));
                // Inside a transition window: both sides are drawn, blending from one to the other.
                const drift::Track &footageTrack = tracks.at(tr);
                for (const drift::Transition &transition : footageTrack.transitions) {
                    if (transition.fromClipId != showing->id && transition.toClipId != showing->id)
                        continue;
                    drift::TimeUs windowStart = 0;
                    drift::TimeUs windowEnd = 0;
                    if (!drift::transitionWindow(footageTrack, transition, windowStart, windowEnd) || at < windowStart
                        || at >= windowEnd)
                        continue;
                    const QString other = transition.fromClipId == showing->id ? transition.toClipId : transition.fromClipId;
                    row.insert(QStringLiteral("with"),
                               QJsonObject{{QStringLiteral("clip"), other},
                                           // Which side of the blend `with.clip` is.
                                           {QStringLiteral("side"), transition.toClipId == other ? QStringLiteral("incoming")
                                                                                                  : QStringLiteral("outgoing")},
                                           {QStringLiteral("transition"), transition.id},
                                           // 0 all outgoing, 1 all incoming.
                                           {QStringLiteral("progress"),
                                            round3(drift::transitionProgress(transition, at, windowStart, windowEnd))}});
                    break;
                }
                if (!over.isEmpty())
                    row.insert(QStringLiteral("over"), over);
                break;
            }
            // No footage there: the topmost clip (a title on black, say).
            if (!row.contains(QStringLiteral("clip")) && !topId.isEmpty()) {
                row.insert(QStringLiteral("clip"), topId);
                row.insert(QStringLiteral("track"), topTrack);
            }
        }
        if (!sceneOf.isEmpty()) {
            row.insert(QStringLiteral("clip"), sceneOf.at(idx).first);
            if (sceneOf.at(idx).second >= 0)
                row.insert(QStringLiteral("scene"), sceneOf.at(idx).second);
        }
        frames.append(row);
    }

    QJsonObject meta = ok({
        {QStringLiteral("space"), sourceMode ? QStringLiteral("source") : QStringLiteral("timeline")},
        {QStringLiteral("sample"), sample},
        {QStringLiteral("start"), round3(start)},
        {QStringLiteral("end"), round3(end)},
        {QStringLiteral("grid"), QStringLiteral("%1x%2").arg(result->layout.cols).arg(result->layout.rows)},
        {QStringLiteral("tile"), QJsonArray{result->layout.tile.width(), result->layout.tile.height()}},
        {QStringLiteral("frames"), frames},
        {QStringLiteral("w"), result->sheet.width()},
        {QStringLiteral("h"), result->sheet.height()},
    });
    meta.insert(QStringLiteral("dur"), round3(materialEnd - materialStart));
    if (outside > 0)
        meta.insert(QStringLiteral("beyond_end"), outside);
    if (sourceMode)
        meta.insert(QStringLiteral("clip"), clip.id);
    if (changes) {
        meta.insert(QStringLiteral("candidates"), candidates.size());
        meta.insert(QStringLiteral("skipped"), result->skipped);
        if (result->dropped) {
            meta.insert(QStringLiteral("next"),
                        QJsonObject{{QStringLiteral("start"), round3(candidates.at(result->kept.last()))},
                                    {QStringLiteral("end"), round3(end)}});
        }
    }
    if (!unscanned.isEmpty())
        meta.insert(QStringLiteral("unscanned"), unscanned);

    if (request.toPath) {
        const QString outPath = newCapturePath(m_imageLog->sessionDir(), QStringLiteral("sheet"), QStringLiteral("jpg"));
        if (outPath.isEmpty() || !result->sheet.save(outPath, "JPEG", 80))
            return err("capture_failed", QStringLiteral("Could not write JPEG"));
        meta.insert(QStringLiteral("path"), outPath);
        return meta;
    }
    return imageResult(meta, encodeJpeg(result->sheet, 80), QStringLiteral("image/jpeg"));
}

QJsonObject McpController::activity(const ActivityRequest &request)
{
    using namespace drift::mcp;
    m_app->setPlaying(false);

    FrameSource src;
    src.project = std::make_shared<const drift::Project>(m_app->m_project.detachedCopy());
    const bool sourceMode = request.track >= 0 || request.clip >= 0;
    drift::Clip clip;
    if (sourceMode) {
        const auto &tracks = src.project->tracks();
        if (request.track < 0 || request.track >= tracks.size() || request.clip < 0
            || request.clip >= tracks.at(request.track).clips.size())
            return err("not_found", QStringLiteral("no clip at track %1 index %2")
                                        .arg(request.track).arg(request.clip));
        clip = tracks.at(request.track).clips.at(request.clip);
        if (clip.path.isEmpty() || clip.type != drift::ClipType::Video)
            return err("type_mismatch", QStringLiteral("clip has no video file; omit clip to profile the composition"));
        src.path = clip.path;
        src.rotationCorrection = clip.rotationCorrection;
    } else if (src.project->durationUs() <= 0) {
        return err("not_found", QStringLiteral("Timeline is empty"));
    }

    double start = 0.0;
    double end = 0.0;
    if (sourceMode) {
        start = drift::usToSeconds(clip.srcIn);
        end = drift::usToSeconds(clip.srcOut);
    } else if (src.project->hasWorkArea()) {
        start = drift::usToSeconds(src.project->workAreaInUs());
        end = drift::usToSeconds(src.project->workAreaOutUs());
    } else {
        end = drift::usToSeconds(src.project->durationUs());
    }
    if (request.start >= 0.0)
        start = request.start;
    if (request.end >= 0.0)
        end = request.end;
    if (end <= start)
        return err("bad_args", QStringLiteral("end must be > start (got %1..%2)").arg(start).arg(end));
    if (end - start > kMcpActivityMaxSeconds)
        return err("bad_args", QStringLiteral("range must be <= %1 seconds").arg(kMcpActivityMaxSeconds));

    const int samples = qBound(kMcpActivityMinSamples, request.samples, kMcpActivityMaxSamples);
    const double step = (end - start) / samples;

    struct Result
    {
        QVector<double> content;
        QVector<double> motion;
        QSize scan;
    };
    auto result = std::make_shared<Result>();
    QEventLoop loop;
    (void)QtConcurrent::run([=, &loop]() {
        FrameCompositor compositor;
        compositor.setProject(src.project.get());
        drift::HsvFrame previous;
        drift::HsvFrame current;
        for (int i = 0; i < samples; ++i) {
            const QImage frame = src.render(compositor, start + i * step, kMcpActivityScanWidth,
                                            kMcpActivityScanWidth * 9 / 16);
            if (frame.isNull()) {
                result->content.append(0.0);
                result->motion.append(0.0);
                continue;
            }
            if (result->scan.isEmpty())
                result->scan = frame.size();
            drift::toHsv(frame, &current);
            if (i == 0 || !previous.matches(current)) {
                result->content.append(0.0);
                result->motion.append(0.0);
            } else {
                const drift::FrameDelta delta = drift::compareFrames(previous, current);
                result->content.append(delta.content);
                result->motion.append(delta.motion);
            }
            std::swap(previous, current);
        }
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();

    if (result->scan.isEmpty())
        return err("capture_failed", QStringLiteral("Compositor returned no frame"));

    QVector<float> audio;
    if (request.audio) {
        if (sourceMode)
            audio = blockingSourcePeaks(clip.path, start, end - start, samples);
        else
            audio = blockingMixedPeaks(*src.project, start, end - start, samples);
    }

    QJsonArray content;
    QJsonArray motion;
    QJsonArray audioArr;
    double maxContent = 0.0;
    double maxMotion = 0.0;
    double maxAudio = 0.0;
    for (int i = 0; i < samples; ++i) {
        const double c = std::round(result->content.at(i) * 10.0) / 10.0;
        const double m = round2(result->motion.at(i));
        content.append(c);
        motion.append(m);
        maxContent = qMax(maxContent, c);
        maxMotion = qMax(maxMotion, m);
        if (i < audio.size()) {
            const double a = round2(audio.at(i));
            audioArr.append(a);
            maxAudio = qMax(maxAudio, a);
        }
    }

    QList<QPair<double, int>> maxima;
    for (int i = 1; i < samples; ++i) {
        const double c = result->content.at(i);
        if (c <= 0.0)
            continue;
        bool isPeak = true;
        for (int j = qMax(0, i - 2); j <= qMin(samples - 1, i + 2); ++j) {
            if (j != i && result->content.at(j) > c) {
                isPeak = false;
                break;
            }
        }
        if (isPeak)
            maxima.append({c, i});
    }
    std::sort(maxima.begin(), maxima.end(),
              [](const auto &a, const auto &b) { return a.first > b.first; });
    const int keep = qBound(0, request.peaks, 30);
    if (maxima.size() > keep)
        maxima.resize(keep);
    std::sort(maxima.begin(), maxima.end(),
              [](const auto &a, const auto &b) { return a.second < b.second; });
    QJsonArray peaks;
    for (const auto &m : maxima) {
        peaks.append(QJsonObject{{QStringLiteral("t"), round3(start + m.second * step)},
                                 {QStringLiteral("content"), std::round(m.first * 10.0) / 10.0}});
    }

    QJsonObject reply = ok({
        {QStringLiteral("space"), sourceMode ? QStringLiteral("source") : QStringLiteral("timeline")},
        {QStringLiteral("start"), round3(start)},
        {QStringLiteral("end"), round3(end)},
        {QStringLiteral("step"), round3(step)},
        {QStringLiteral("n"), samples},
        {QStringLiteral("scan"), QJsonArray{result->scan.width(), result->scan.height()}},
        {QStringLiteral("content"), content},
        {QStringLiteral("motion"), motion},
        {QStringLiteral("peaks"), peaks},
        {QStringLiteral("max"), QJsonObject{{QStringLiteral("content"), maxContent},
                                            {QStringLiteral("motion"), maxMotion},
                                            {QStringLiteral("audio"), maxAudio}}},
    });
    if (sourceMode)
        reply.insert(QStringLiteral("clip"), clip.id);
    if (!audioArr.isEmpty())
        reply.insert(QStringLiteral("audio"), audioArr);
    return reply;
}

namespace {

QString shortHash(const QString &hash)
{
    return hash.left(12);
}

} // namespace

QJsonObject McpController::listHistory(int limit) const
{
    m_app->flushUndoHistoryTrim(); // history indices as they will stay
    using namespace drift::mcp;
    QJsonArray entries;
    const QString dir = drift::storage::dir(drift::storage::Location::History);
    const int total = m_app->m_undoStack.count() + 1;
    for (int i = total - 1; i >= 0 && entries.size() < qMax(1, limit); --i) {
        const QString hash = m_app->historyHashAt(i);
        QJsonObject entry{{QStringLiteral("index"), i},
                          {QStringLiteral("label"), i == 0 ? QStringLiteral("Origin") : m_app->m_undoStack.text(i - 1)},
                          {QStringLiteral("short"), shortHash(hash)}};
        const QString file = dir + QLatin1Char('/') + hash;
        if (QFile::exists(file + QStringLiteral(".drift")) || QFile::exists(file + QStringLiteral(".json")))
            entry.insert(QStringLiteral("snapshot"), true);
        entries.append(entry);
    }
    const int current = m_app->m_undoStack.index();
    const QString head = m_app->historyHashAt(current);
    return ok({{QStringLiteral("entries"), entries},
               {QStringLiteral("current"), current},
               {QStringLiteral("hash"), head},
               {QStringLiteral("short"), shortHash(head)},
               {QStringLiteral("total"), total},
               {QStringLiteral("linear"), true}});
}

namespace {

QJsonObject frameCacheJson()
{
    const ClipReader::CacheStats cache = ClipReader::cacheStats();
    return {{QStringLiteral("bytes"), double(cache.bytes)},
            {QStringLiteral("frames"), cache.frames},
            {QStringLiteral("gpu_frames"), cache.gpuFrames},
            {QStringLiteral("budget_bytes"), double(cache.budgetBytes)},
            // Settings › Performance › Decoded frame cache; 0 = automatic (an eighth of RAM).
            {QStringLiteral("setting_mib"), drift::tuning::frameCacheMiB.load(std::memory_order_relaxed)}};
}

QJsonObject decodersJson()
{
    const ClipReaderPool::Stats pool = ClipReaderPool::instance().stats();
    // Readers are what hold files, demuxers and decoders open; a worker thread can run several.
    return {{QStringLiteral("readers"), ClipReader::openReaderCount()},
            {QStringLiteral("video_workers"), pool.videoWorkers},
            {QStringLiteral("audio_workers"), pool.audioWorkers}};
}

} // namespace

QJsonObject McpController::memoryStats() const
{
    using namespace drift::mcp;
    const drift::platform::ProcessMemory process = drift::platform::processMemory();
    return ok({
        {QStringLiteral("process"),
         QJsonObject{{QStringLiteral("rss_bytes"), double(process.residentBytes)},
                     {QStringLiteral("peak_rss_bytes"), double(process.peakResidentBytes)}}},
        {QStringLiteral("frame_cache"), frameCacheJson()},
        {QStringLiteral("decoders"), decodersJson()},
        // Each step holds full project snapshots; the step count is the lever.
        {QStringLiteral("undo_history"),
         QJsonObject{{QStringLiteral("steps"), m_app->m_undoStack.count()},
                     {QStringLiteral("undoable"), m_app->m_undoStack.index()}}},
    });
}

QJsonObject McpController::clearCache()
{
    using namespace drift::mcp;
    const QJsonObject before{{QStringLiteral("frame_cache"), frameCacheJson()},
                             {QStringLiteral("decoders"), decodersJson()}};
    // Closes every decoder not mid-decode, and with it the frames it cached; the next frame
    // reopens what it needs. The project and undo history are untouched.
    ClipReaderPool::instance().releaseAll();
    return ok({{QStringLiteral("before"), before},
               {QStringLiteral("after"),
                QJsonObject{{QStringLiteral("frame_cache"), frameCacheJson()},
                            {QStringLiteral("decoders"), decodersJson()}}}});
}

namespace {

// Settings › Performance knobs as set_performance names them, with the range each accepts.
struct PerformanceKnob
{
    const char *key;
    int min;
    int max;
    int (PreferencesController::*get)() const;
    void (PreferencesController::*set)(int);
    std::optional<int> drift::mcp::SetPerformanceArgs::*arg;
};

QString previewQualityName(drift::mcp::PreviewQuality quality)
{
    switch (quality) {
    case drift::mcp::PreviewQuality::auto_: return QStringLiteral("auto");
    case drift::mcp::PreviewQuality::full: return QStringLiteral("full");
    case drift::mcp::PreviewQuality::half: return QStringLiteral("half");
    case drift::mcp::PreviewQuality::quarter: return QStringLiteral("quarter");
    case drift::mcp::PreviewQuality::eighth: return QStringLiteral("eighth");
    }
    return QStringLiteral("auto");
}

const std::array<PerformanceKnob, 7> &performanceKnobs()
{
    static const std::array<PerformanceKnob, 7> k = {{
        {"read_ahead_ms", 0, 5000, &PreferencesController::readAheadMs, &PreferencesController::setReadAheadMs,
         &drift::mcp::SetPerformanceArgs::read_ahead_ms},
        {"stale_frame_lag_ms", 0, 1000, &PreferencesController::staleFrameLagMs, &PreferencesController::setStaleFrameLagMs,
         &drift::mcp::SetPerformanceArgs::stale_frame_lag_ms},
        {"target_pool_max", 4, 64, &PreferencesController::targetPoolMax, &PreferencesController::setTargetPoolMax,
         &drift::mcp::SetPerformanceArgs::target_pool_max},
        {"target_pool_mib", 0, 4096, &PreferencesController::targetPoolMiB, &PreferencesController::setTargetPoolMiB,
         &drift::mcp::SetPerformanceArgs::target_pool_mib},
        {"upload_cache_max", 8, 96, &PreferencesController::uploadCacheMax, &PreferencesController::setUploadCacheMax,
         &drift::mcp::SetPerformanceArgs::upload_cache_max},
        {"upload_cache_mib", 0, 4096, &PreferencesController::uploadCacheMiB, &PreferencesController::setUploadCacheMiB,
         &drift::mcp::SetPerformanceArgs::upload_cache_mib},
        {"reader_history_mib", 0, 1024, &PreferencesController::readerHistoryMiB, &PreferencesController::setReaderHistoryMiB,
         &drift::mcp::SetPerformanceArgs::reader_history_mib},
    }};
    return k;
}

} // namespace

QJsonObject McpController::performance() const
{
    using namespace drift::mcp;
    const PreferencesController *prefs = m_app->m_preferences;
    const PlaybackEngine &playback = m_app->m_playback;
    QJsonObject settings{
        {QStringLiteral("frame_cache_mib"), prefs->frameCacheMiB()},
        {QStringLiteral("preview_quality"), playback.previewQuality()},
        {QStringLiteral("decode_mode"), playback.decodeMode()},
        {QStringLiteral("continuous_read_ahead"), prefs->continuousReadAhead()},
        {QStringLiteral("prefer_hardware_export"), prefs->preferHardwareExport()},
    };
    for (const PerformanceKnob &knob : performanceKnobs())
        settings.insert(QLatin1String(knob.key), (prefs->*knob.get)());
    QJsonArray decodeModes;
    for (const drift::DecodeModeOption &mode : playback.decodeModes())
        decodeModes.append(mode.id);
    return ok({{QStringLiteral("settings"), settings},
               // What the automatic (0) frame cache resolves to on this machine.
               {QStringLiteral("frame_cache_budget_mib"),
                double(ClipReader::cacheStats().budgetBytes / qsizetype(drift::tuning::kMiB))},
               {QStringLiteral("decode_modes"), decodeModes}});
}

QJsonObject McpController::setPerformance(const drift::mcp::SetPerformanceArgs &args)
{
    using namespace drift::mcp;
    PreferencesController *prefs = m_app->m_preferences;
    PlaybackEngine &playback = m_app->m_playback;
    const QJsonObject before = performance().value(QStringLiteral("settings")).toObject();

    // Everything is checked before anything changes.
    if (args.frame_cache_mib && *args.frame_cache_mib != 0 && (*args.frame_cache_mib < 128 || *args.frame_cache_mib > 8192))
        return err("bad_args", QStringLiteral("frame_cache_mib must be 0 (automatic) or 128–8192"));
    for (const PerformanceKnob &knob : performanceKnobs()) {
        const std::optional<int> &value = args.*knob.arg;
        if (value && (*value < knob.min || *value > knob.max))
            return err("bad_args", QStringLiteral("%1 must be an integer in %2–%3")
                                       .arg(QLatin1String(knob.key)).arg(knob.min).arg(knob.max));
    }
    const QString decodeMode = args.decode_mode.value_or(QString()).toLower();
    if (args.decode_mode) {
        const QJsonArray modes = performance().value(QStringLiteral("decode_modes")).toArray();
        if (!modes.contains(decodeMode))
            return err("bad_args", QStringLiteral("decode_mode must be one of %1")
                                       .arg(QJsonDocument(modes).toJson(QJsonDocument::Compact)));
    }

    // reset first, so keys given with it apply on top of the defaults.
    if (args.reset.value_or(false))
        prefs->resetPerformanceDefaults();
    if (args.frame_cache_mib)
        prefs->setFrameCacheMiB(*args.frame_cache_mib);
    for (const PerformanceKnob &knob : performanceKnobs()) {
        if (const std::optional<int> &value = args.*knob.arg)
            (prefs->*knob.set)(*value);
    }
    if (args.continuous_read_ahead)
        prefs->setContinuousReadAhead(*args.continuous_read_ahead);
    if (args.prefer_hardware_export)
        prefs->setPreferHardwareExport(*args.prefer_hardware_export);
    if (args.preview_quality)
        playback.setPreviewQuality(previewQualityName(*args.preview_quality));
    if (args.decode_mode)
        playback.setDecodeMode(decodeMode);

    QJsonObject out = performance();
    // The values that changed, as they were: pass previous back to restore them.
    const QJsonObject after = out.value(QStringLiteral("settings")).toObject();
    QJsonObject previous;
    for (auto it = before.begin(); it != before.end(); ++it) {
        if (after.value(it.key()) != it.value())
            previous.insert(it.key(), it.value());
    }
    out.insert(QStringLiteral("previous"), previous);
    return out;
}

QJsonObject McpController::clearHistory(int keepLast)
{
    using namespace drift::mcp;
    const int removed = m_app->clearUndoHistory(qMax(0, keepLast));
    // A saved history is part of the file: the next save writes the smaller one.
    if (removed > 0 && m_app->persistsUndoHistory())
        m_app->m_projectFile->setDirty(true);
    return ok({{QStringLiteral("removed"), removed},
               {QStringLiteral("steps"), m_app->m_undoStack.count()},
               {QStringLiteral("index"), m_app->m_undoStack.index()}});
}

namespace {

// Caps for the audio reads. The MCP transport has no chunking — textResult serialises one
// compact JSON block and writes it whole — so every unbounded array needs a ceiling here.
constexpr int kMcpMaxBuckets = 4096;   // matches waveformPeaksRange
constexpr double kMcpMaxWaveformSeconds = 3600.0;
constexpr double kMcpMaxBeatSeconds = 600.0;  // bounds the windowed mix to ~53 MB of mono
constexpr int kMcpMaxBeats = 2000;
constexpr int kMcpMaxOnsets = 500;


QJsonObject peaksReply(const QVector<float> &peaks, double startSeconds, double durSeconds,
                       const QString &source)
{
    using namespace drift::mcp;
    if (peaks.isEmpty())
        return err("not_found", QStringLiteral("No audio decoded for that range"));

    QJsonArray values;
    double maxPeak = 0.0;
    for (float p : peaks) {
        values.append(round3(p));
        maxPeak = qMax(maxPeak, static_cast<double>(p));
    }
    return ok({
        {QStringLiteral("source"), source},
        {QStringLiteral("start"), round3(startSeconds)},
        {QStringLiteral("duration"), round3(durSeconds)},
        {QStringLiteral("buckets"), values.size()},
        {QStringLiteral("max"), round3(maxPeak)},
        {QStringLiteral("peaks"), values},
    });
}

} // namespace

QJsonObject McpController::waveformForClip(int trackIndex, int clipIndex, int buckets) const
{
    using namespace drift::mcp;
    const QList<drift::Track> &tracks = m_app->m_project.tracks();
    if (trackIndex < 0 || trackIndex >= tracks.size())
        return err("not_found", QStringLiteral("No such track"));
    const drift::Track &track = tracks.at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return err("not_found", QStringLiteral("No such clip"));

    const drift::Clip &clip = track.clips.at(clipIndex);
    if (clip.path.isEmpty())
        return err("type_mismatch", QStringLiteral("Clip has no media file (text or shape clip)"));

    const double srcIn = drift::usToSeconds(clip.srcIn);
    const double span = drift::usToSeconds(clip.srcOut - clip.srcIn);
    if (span <= 0.0)
        return err("type_mismatch", QStringLiteral("Clip has no source span"));

    const QVector<float> peaks = blockingSourcePeaks(clip.path, srcIn, span, buckets);
    return peaksReply(peaks, srcIn, span, QStringLiteral("clip"));
}

QJsonObject McpController::waveformForAsset(const QString &assetId, double startSeconds,
                                               double durSeconds, int buckets) const
{
    using namespace drift::mcp;
    const drift::MediaAsset *asset = m_app->m_project.asset(assetId);
    if (!asset)
        return err("not_found", QStringLiteral("Unknown asset"));
    if (asset->path.isEmpty())
        return err("type_mismatch", QStringLiteral("Asset has no file"));

    const double total = drift::usToSeconds(asset->durationUs);
    const double start = qMax(0.0, startSeconds);
    const double span = durSeconds > 0.0 ? qMin(durSeconds, total - start) : total - start;
    if (span <= 0.0)
        return err("bad_args", QStringLiteral("Range is past the end of the asset"));
    if (span > kMcpMaxWaveformSeconds) {
        return err("bad_args", QStringLiteral("duration must be <= %1 seconds")
                                   .arg(kMcpMaxWaveformSeconds));
    }

    const QVector<float> peaks = blockingSourcePeaks(asset->path, start, span, buckets);
    return peaksReply(peaks, start, span, QStringLiteral("asset"));
}

QJsonObject McpController::waveformForTimeline(double startSeconds, double durSeconds,
                                                  int buckets) const
{
    using namespace drift::mcp;
    if (durSeconds <= 0.0)
        return err("bad_args", QStringLiteral("duration must be > 0"));
    if (durSeconds > kMcpMaxWaveformSeconds) {
        return err("bad_args", QStringLiteral("duration must be <= %1 seconds")
                                   .arg(kMcpMaxWaveformSeconds));
    }

    const double start = qMax(0.0, startSeconds);
    const drift::TimeUs startUs = drift::secondsToUs(start);
    const int rate = 8000; // envelope only; the sample rate does not change where the peaks land
    const qint64 frames = static_cast<qint64>(durSeconds * rate);
    if (frames <= 0)
        return err("bad_args", QStringLiteral("duration is too short to measure"));

    const drift::Project snap = m_app->m_project;
    auto raw = std::make_shared<QVector<float>>();
    QEventLoop loop;
    (void)QtConcurrent::run([snap, startUs, frames, buckets, raw, &loop]() {
        AudioMixer mixer;
        mixer.setProject(&snap);
        mixer.setSpatialEnabled(false);
        const int peakBuckets = static_cast<int>(qMin<qint64>(buckets, frames));
        *raw = MediaWaveform::mixedPeaks(
            frames, rate, peakBuckets,
            [&mixer, startUs](float *out, qint64 frameOffset, int maxFrames) {
                const drift::TimeUs at = startUs + frameOffset * drift::kUsPerSecond / rate;
                mixer.mix(at, maxFrames, rate, out);
                return maxFrames;
            });
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();

    // The mixer always returns samples, silent or not, so an all-zero result is a real answer
    // here rather than the "nothing decoded" peaksReply reports for a source read.
    if (raw->isEmpty())
        return err("not_found", QStringLiteral("Nothing to mix in that range"));
    return peaksReply(*raw, start, durSeconds, QStringLiteral("timeline"));
}

namespace {

QJsonObject rhythmFailureReply(const QVariantMap &failure)
{
    return drift::mcp::err(failure.value(QStringLiteral("error")).toString().toLatin1().constData(),
                           failure.value(QStringLiteral("message")).toString());
}

} // namespace

QJsonObject McpController::beatPayload(double startSeconds, double durSeconds, bool includeOnsets) const
{
    using namespace drift::mcp;
    if (m_app->m_beatAnalysis.isEmpty())
        return err("not_found", QStringLiteral("No beat analysis yet — call detect_beats first"));

    const drift::RhythmMap &map = m_app->m_beatMap;
    const double end = startSeconds + durSeconds;
    const auto inRange = [&](double t) { return t >= startSeconds && t < end; };

    QJsonArray beats;
    QJsonArray salience;
    QJsonArray downbeats;
    int firstDownbeat = 0;
    int inRangeBeats = 0;
    for (const drift::RhythmBeat &b : map.beats) {
        if (!inRange(b.seconds))
            continue;
        ++inRangeBeats;
        if (beats.size() >= kMcpMaxBeats)
            continue;
        if (b.isDownbeat()) {
            if (downbeats.isEmpty())
                firstDownbeat = static_cast<int>(beats.size());
            downbeats.append(round3(b.seconds));
        }
        beats.append(round3(b.seconds));
        salience.append(round2(b.salience));
    }

    // Keep the strongest onsets when there are too many, then put them back in time order —
    // a truncation by time would silently hide the whole back half of the range.
    QList<drift::RhythmOnset> onsets;
    for (const drift::RhythmOnset &o : map.onsets) {
        if (inRange(o.seconds))
            onsets.append(o);
    }
    const int onsetCount = static_cast<int>(onsets.size());
    if (onsets.size() > kMcpMaxOnsets) {
        std::partial_sort(onsets.begin(), onsets.begin() + kMcpMaxOnsets, onsets.end(),
                          [](const drift::RhythmOnset &a, const drift::RhythmOnset &b) {
                              return a.strength > b.strength;
                          });
        onsets.resize(kMcpMaxOnsets);
        std::sort(onsets.begin(), onsets.end(),
                  [](const drift::RhythmOnset &a, const drift::RhythmOnset &b) { return a.seconds < b.seconds; });
    }
    QJsonArray onsetRows;
    if (includeOnsets) {
        for (const drift::RhythmOnset &o : std::as_const(onsets)) {
            onsetRows.append(QJsonObject{{QStringLiteral("at"), round3(o.seconds)},
                                         {QStringLiteral("s"), round2(o.strength)}});
        }
    }

    QJsonObject reply{
        {QStringLiteral("start"), round3(startSeconds)},
        {QStringLiteral("duration"), round3(durSeconds)},
        {QStringLiteral("bpm"), round2(map.bpm)},
        {QStringLiteral("confidence"), round2(map.confidence)},
        {QStringLiteral("beatsPerBar"), map.beatsPerBar},
        {QStringLiteral("firstDownbeat"), firstDownbeat},
        {QStringLiteral("beats"), beats},
        {QStringLiteral("downbeats"), downbeats},
        {QStringLiteral("salience"), salience},
        {QStringLiteral("onsetCount"), onsetCount},
        {QStringLiteral("truncated"), beats.size() < inRangeBeats || (includeOnsets && onsetRows.size() < onsetCount)},
        {QStringLiteral("gridVisible"), m_app->m_beatGridVisible},
        {QStringLiteral("onsetsVisible"), m_app->m_onsetsVisible},
        {QStringLiteral("mode"), m_app->m_beatFromMix ? QStringLiteral("mix") : QStringLiteral("source")},
        {QStringLiteral("detector"), map.source == drift::RhythmSource::BeatThis ? QStringLiteral("beat-this") : QStringLiteral("dsp")},
    };
    if (includeOnsets)
        reply.insert(QStringLiteral("onsets"), onsetRows);
    return ok(reply);
}

QJsonObject McpController::detectBeats(double startSeconds, double durSeconds, bool force, bool includeOnsets,
                                       bool dspOnly)
{
    using namespace drift::mcp;
    if (durSeconds < drift::RhythmAnalysis::kMinAnalysisSec) {
        return err("bad_args", QStringLiteral("duration must be >= %1 seconds to find a tempo")
                                   .arg(drift::RhythmAnalysis::kMinAnalysisSec));
    }
    if (durSeconds > kMcpMaxBeatSeconds) {
        return err("bad_args",
                   QStringLiteral("duration must be <= %1 seconds").arg(kMcpMaxBeatSeconds));
    }

    const double start = qMax(0.0, startSeconds);

    // The editor may have started its own pass. Two analyses fighting over one result slot would
    // leave whichever finished second describing the other's range.
    if (m_app->m_beatAnalysisRunning)
        return err("conflict", QStringLiteral("A beat analysis is already running"));

    if (const drift::Clip *source = m_app->beatSourceClip()) {
        const QString path = source->path;
        const QString clipId = source->id;
        const drift::SourceRhythm *stored = m_app->m_project.rhythmForPath(path);
        const bool cached = !force && stored && stored->source.matches(path)
                            && (!dspOnly || stored->detected.source == drift::RhythmSource::Dsp);
        const QVariantMap failure = m_app->analyzeRhythmSource(path, force, dspOnly);
        if (!failure.isEmpty())
            return rhythmFailureReply(failure);
        m_app->refreshBeatView(true);
        if (m_app->m_beatAnalysis.isEmpty())
            return err("conflict", QStringLiteral("The music changed while it was analysed; call detect_beats again"));
        QJsonObject payload = beatPayload(start, durSeconds, includeOnsets);
        payload.insert(QStringLiteral("cached"), cached);
        payload.insert(QStringLiteral("source"), clipId);
        return payload;
    }

    // No music clip to read, so the mix over the range is analysed. A cached grid is only reusable
    // if the audio it describes has not moved since.
    if (!force && !m_app->m_beatAnalysis.isEmpty() && m_app->m_beatFromMix
        && qFuzzyCompare(m_app->m_beatAnalysis.rangeStart + 1.0, start + 1.0)
        && qFuzzyCompare(m_app->m_beatAnalysis.rangeDuration + 1.0, durSeconds + 1.0)
        && m_app->m_beatAudioFingerprint == m_app->audioLayoutFingerprint()) {
        QJsonObject cached = beatPayload(start, durSeconds, includeOnsets);
        cached.insert(QStringLiteral("cached"), true);
        return cached;
    }

    const drift::TimeUs startUs = drift::secondsToUs(start);
    const drift::TimeUs durUs = drift::secondsToUs(durSeconds);
    const quint64 generation = ++m_app->m_beatAnalysisGeneration;

    m_app->m_beatAnalysisRunning = true;
    emit m_app->beatAnalysisChanged();

    const drift::Project snap = m_app->m_project;
    const QByteArray fingerprint = m_app->audioLayoutFingerprint();

    auto analysis = std::make_shared<drift::RhythmMap>();
    QEventLoop loop;
    (void)QtConcurrent::run([snap, startUs, durUs, start, analysis, &loop]() {
        *analysis = runBeatAnalysis(snap, startUs, durUs, start);
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();

    // The nested loop kept the GUI live, so clearBeatAnalysis() or another pass could have run
    // underneath us. Publishing now would resurrect a range the user already dismissed.
    if (generation != m_app->m_beatAnalysisGeneration)
        return err("conflict", QStringLiteral("Beat analysis was superseded"));

    // applyBeatAnalysis is the shared publish path: it fills m_beatAnalysis, rebuilds the snap
    // targets, stores the staleness fingerprint, clears the running flag and resumes any
    // pending effect template.
    m_app->applyBeatAnalysis(*analysis, start, durSeconds, fingerprint);

    QJsonObject payload = beatPayload(start, durSeconds, includeOnsets);
    payload.insert(QStringLiteral("cached"), false);
    return payload;
}

namespace {

// A file named by asset id or by path.
QString rhythmSourcePath(const drift::Project &project, const QString &ref)
{
    if (const drift::MediaAsset *asset = project.asset(ref))
        return asset->path;
    return ref;
}

QJsonArray roundedColumn(const QList<double> &values, int cap, double (*round)(double))
{
    QJsonArray out;
    for (double v : values) {
        if (out.size() >= cap)
            break;
        out.append(round(v));
    }
    return out;
}

} // namespace

// The effective rhythm of one source or clip. With neither, the whole timeline grid of the beat
// source, which is what the editor shows.
QJsonObject McpController::analyzeRhythm(const QString &clipId, const QString &source, const QStringList &parts,
                                         bool force, bool dspOnly)
{
    using namespace drift::mcp;
    drift::RhythmMap map;
    QString mode;
    QString path;
    QString clip;
    if (!clipId.isEmpty() || source.isEmpty()) {
        std::optional<drift::Clip> target;
        if (!clipId.isEmpty()) {
            const QPair<int, int> at = locateClip(clipId);
            if (!m_app->isValidClipIndex(at.first, at.second))
                return err("not_found", QStringLiteral("Unknown clip %1").arg(clipId));
            target = m_app->m_project.tracks().at(at.first).clips.at(at.second);
        } else if (const drift::Clip *driver = m_app->beatSourceClip()) {
            target = *driver;
        } else {
            return err("not_found", QStringLiteral("No music clip drives the beat grid; pass clip or source"));
        }
        if (target->path.isEmpty() || !target->sequenceId.isEmpty())
            return err("type_mismatch", QStringLiteral("That clip has no media file to analyse"));
        path = target->path;
        clip = target->id;
        if (m_app->m_beatAnalysisRunning)
            return err("conflict", QStringLiteral("A beat analysis is already running"));
        if (const QVariantMap failure = m_app->analyzeRhythmSource(path, force, dspOnly); !failure.isEmpty())
            return rhythmFailureReply(failure);
        const drift::SourceRhythm *stored = m_app->m_project.rhythmForPath(path);
        if (!stored)
            return err("conflict", QStringLiteral("The analysis was undone; call again"));
        if (clipId.isEmpty()) {
            m_app->refreshBeatView(true);
            map = m_app->m_beatMap;
        } else {
            const drift::Clip *only[] = {&*target};
            map = drift::rhythmOnTimeline(drift::effectiveRhythm(*stored), only);
        }
        mode = QStringLiteral("timeline");
    } else {
        path = rhythmSourcePath(m_app->m_project, source);
        if (m_app->m_beatAnalysisRunning)
            return err("conflict", QStringLiteral("A beat analysis is already running"));
        if (const QVariantMap failure = m_app->analyzeRhythmSource(path, force, dspOnly); !failure.isEmpty())
            return rhythmFailureReply(failure);
        map = m_app->sourceRhythm(path);
        mode = QStringLiteral("source");
    }

    const drift::SourceRhythm *stored = m_app->m_project.rhythmForPath(path);
    const auto has = [&parts](const char *name) { return parts.contains(QLatin1String(name)); };
    QJsonObject reply{
        {QStringLiteral("times"), mode},
        {QStringLiteral("path"), path},
        {QStringLiteral("rhythmic"), map.rhythmic},
        {QStringLiteral("bpm"), round2(map.bpm)},
        {QStringLiteral("confidence"), round2(map.confidence)},
        {QStringLiteral("beatsPerBar"), map.beatsPerBar},
        {QStringLiteral("detector"), map.source == drift::RhythmSource::BeatThis ? QStringLiteral("beat-this") : QStringLiteral("dsp")},
        {QStringLiteral("corrected"), stored && !stored->corrections.isEmpty()},
        {QStringLiteral("start"), round3(map.startSeconds)},
        {QStringLiteral("duration"), round3(map.durationSeconds)},
    };
    if (!clip.isEmpty())
        reply.insert(QStringLiteral("clip"), clip);

    bool truncated = false;
    if (has("beats")) {
        QJsonArray t;
        QJsonArray s;
        QJsonArray bar;
        QJsonArray pos;
        QJsonArray downbeats;
        for (const drift::RhythmBeat &b : map.beats) {
            if (t.size() >= kMcpMaxBeats) {
                truncated = true;
                break;
            }
            t.append(round3(b.seconds));
            s.append(round2(b.salience));
            bar.append(b.bar);
            pos.append(int(b.beatInBar));
            if (b.isDownbeat())
                downbeats.append(round3(b.seconds));
        }
        reply.insert(QStringLiteral("beats"), QJsonObject{{QStringLiteral("t"), t},
                                                          {QStringLiteral("salience"), s},
                                                          {QStringLiteral("bar"), bar},
                                                          {QStringLiteral("beat"), pos}});
        reply.insert(QStringLiteral("downbeats"), downbeats);
    }
    if (has("onsets")) {
        QList<drift::RhythmOnset> onsets = map.onsets;
        if (onsets.size() > kMcpMaxOnsets) {
            truncated = true;
            std::partial_sort(onsets.begin(), onsets.begin() + kMcpMaxOnsets, onsets.end(),
                              [](const drift::RhythmOnset &a, const drift::RhythmOnset &b) { return a.strength > b.strength; });
            onsets.resize(kMcpMaxOnsets);
            std::sort(onsets.begin(), onsets.end(),
                      [](const drift::RhythmOnset &a, const drift::RhythmOnset &b) { return a.seconds < b.seconds; });
        }
        QJsonArray t;
        QJsonArray s;
        for (const drift::RhythmOnset &o : std::as_const(onsets)) {
            t.append(round3(o.seconds));
            s.append(round2(o.strength));
        }
        reply.insert(QStringLiteral("onsets"), QJsonObject{{QStringLiteral("t"), t}, {QStringLiteral("s"), s}});
    }
    if (has("hits")) {
        QJsonObject bands;
        for (const auto &[band, name] : {std::pair{drift::RhythmHitBand::Kick, "kick"}, std::pair{drift::RhythmHitBand::Snare, "snare"},
                                         std::pair{drift::RhythmHitBand::Hat, "hat"}}) {
            QJsonArray t;
            QJsonArray s;
            for (const drift::RhythmHit &h : map.hits) {
                if (h.band != band)
                    continue;
                if (t.size() >= kMcpMaxOnsets) {
                    truncated = true;
                    break;
                }
                t.append(round3(h.seconds));
                s.append(round2(h.strength));
            }
            bands.insert(QLatin1String(name), QJsonObject{{QStringLiteral("t"), t}, {QStringLiteral("s"), s}});
        }
        reply.insert(QStringLiteral("hits"), bands);
    }
    if (has("sections")) {
        static const char *const kinds[] = {"intro", "verse", "chorus", "break", "drop", "outro"};
        QJsonArray rows;
        for (const drift::RhythmSection &s : map.sections) {
            rows.append(QJsonObject{{QStringLiteral("start"), round3(s.startSeconds)},
                                    {QStringLiteral("end"), round3(s.endSeconds)},
                                    {QStringLiteral("kind"), QLatin1String(kinds[static_cast<int>(s.kind)])},
                                    {QStringLiteral("group"), s.group},
                                    {QStringLiteral("energy"), round2(s.energy)}});
        }
        reply.insert(QStringLiteral("sections"), rows);
    }
    if (has("drops"))
        reply.insert(QStringLiteral("drops"), roundedColumn(map.drops, kMcpMaxOnsets, round3));
    if (has("energy")) {
        QJsonArray values;
        for (float e : map.energy)
            values.append(round2(e));
        reply.insert(QStringLiteral("energy"), QJsonObject{{QStringLiteral("rate"), drift::RhythmMap::kEnergyRate},
                                                           {QStringLiteral("start"), round3(map.startSeconds)},
                                                           {QStringLiteral("values"), values}});
    }
    reply.insert(QStringLiteral("truncated"), truncated);
    return ok(reply);
}

QJsonObject McpController::correctBeats(const QString &clipId, const QString &source,
                                        const drift::RhythmCorrectionEdit &correction, bool force)
{
    using namespace drift::mcp;
    if (m_app->m_beatAnalysisRunning)
        return err("conflict", QStringLiteral("A beat analysis is already running"));
    QString path = source.isEmpty() ? QString() : rhythmSourcePath(m_app->m_project, source);
    if (path.isEmpty()) {
        if (clipId.isEmpty()) {
            const drift::Clip *driver = m_app->beatSourceClip();
            if (!driver)
                return err("not_found", QStringLiteral("No music clip drives the beat grid; pass clip or source"));
            path = driver->path;
        } else {
            const QPair<int, int> at = locateClip(clipId);
            if (!m_app->isValidClipIndex(at.first, at.second))
                return err("not_found", QStringLiteral("Unknown clip %1").arg(clipId));
            path = m_app->m_project.tracks().at(at.first).clips.at(at.second).path;
        }
    }
    if (const QVariantMap failure = m_app->analyzeRhythmSource(path, force, false); !failure.isEmpty())
        return rhythmFailureReply(failure);

    // A source in source seconds; otherwise timeline seconds through the clip, or through the one
    // that drives the grid.
    const QString byClip = source.isEmpty() ? clipId : QString();
    const QVariantMap result = source.isEmpty() ? m_app->correctBeats(byClip, {}, correction)
                                                 : m_app->correctBeats({}, path, correction);
    if (result.contains(QStringLiteral("error")))
        return rhythmFailureReply(result);

    const drift::SourceRhythm *stored = m_app->m_project.rhythmForPath(path);
    const drift::RhythmMap grid = stored ? drift::effectiveRhythm(*stored) : drift::RhythmMap{};
    const drift::RhythmCorrections c = stored ? stored->corrections : drift::RhythmCorrections{};
    const auto list = [](const QVariantList &values) {
        QJsonArray out;
        for (const QVariant &v : values)
            out.append(v.toDouble());
        return out;
    };
    return ok({{QStringLiteral("bpm"), round2(grid.bpm)},
               {QStringLiteral("beatsPerBar"), grid.beatsPerBar},
               {QStringLiteral("beats"), static_cast<int>(grid.beats.size())},
               {QStringLiteral("corrections"),
                QJsonObject{{QStringLiteral("shift"), round3(c.offsetSeconds)},
                            {QStringLiteral("tempo_scale"), c.tempoScale},
                            {QStringLiteral("downbeat_shift"), c.downbeatShift},
                            {QStringLiteral("beats_per_bar"), c.beatsPerBar},
                            {QStringLiteral("added"), static_cast<int>(c.added.size())},
                            {QStringLiteral("removed"), static_cast<int>(c.removed.size())}}},
               {QStringLiteral("ignored_add"), list(result.value(QStringLiteral("ignoredAdd")).toList())},
               {QStringLiteral("ignored_remove"), list(result.value(QStringLiteral("ignoredRemove")).toList())}});
}

QJsonObject McpController::setBeatSource(const QString &clipId)
{
    using namespace drift::mcp;
    QVariantMap failure;
    if (!m_app->setBeatSourceClip(clipId, &failure))
        return rhythmFailureReply(failure);
    const drift::Clip *source = m_app->beatSourceClip();
    return ok({{QStringLiteral("picked"), m_app->m_project.beatSourceClipId()},
               {QStringLiteral("source"), source ? QJsonValue(source->id) : QJsonValue()},
               {QStringLiteral("mode"), source ? QStringLiteral("source") : QStringLiteral("mix")}});
}

QJsonObject McpController::setBeatLayers(bool grid, bool onsets)
{
    using namespace drift::mcp;
    m_app->setBeatGridVisible(grid);
    m_app->setOnsetsVisible(onsets);
    return ok({
        {QStringLiteral("gridVisible"), m_app->m_beatGridVisible},
        {QStringLiteral("onsetsVisible"), m_app->m_onsetsVisible},
        {QStringLiteral("snapTargets"), static_cast<int>(m_app->m_beatSnapTargets.size())},
        {QStringLiteral("snapEnabled"), m_app->m_snapEnabled},
    });
}

// --- scene toolbox ----------------------------------------------------------

QJsonObject McpController::detectScenes(int trackIndex, int clipIndex, double threshold,
                                           double minScene, bool withObjects)
{
    using namespace drift::mcp;
    if (trackIndex < 0 || trackIndex >= m_app->m_project.tracks().size())
        return err("not_found", QStringLiteral("No such track"));
    const drift::Track &track = m_app->m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return err("not_found", QStringLiteral("No such clip"));

    const drift::Clip &clip = track.clips.at(clipIndex);
    if (clip.type != drift::ClipType::Video)
        return err("bad_args", QStringLiteral("Scene detection needs a video clip"));
    if (clip.path.isEmpty() || clip.srcOut <= clip.srcIn)
        return err("bad_args", QStringLiteral("That clip has no video to scan"));
    if (withObjects && !m_app->objectDetectionAvailable()) {
        return err("not_found",
                   QStringLiteral("Object labelling needs the object-model addon — ask the user "
                                  "to install it from Extras"));
    }
    if (m_app->scenes()->detecting())
        return err("conflict", QStringLiteral("A scene scan is already running"));

    if (threshold > 0.0)
        m_app->scenes()->setThreshold(threshold);

    const drift::SceneDetectRequest request = m_app->scenes()->sceneRequestFor(clip, withObjects, minScene);

    // Report a cache hit synchronously: an agent that would otherwise poll for an async job
    // can carry straight on to list_scenes.
    drift::SceneAnalysis cached;
    if (drift::loadCachedAnalysis(request, &cached) && (!withObjects || cached.objectsScanned)) {
        m_app->scenes()->applySceneAnalysis(cached, clip.id, clip.path, clip.rotationCorrection);
        return ok({{QStringLiteral("cached"), true},
                   {QStringLiteral("clip"), clip.id},
                   {QStringLiteral("scenes"), int(cached.scenes.size())},
                   {QStringLiteral("cuts"), int(cached.cuts.size())}});
    }

    m_app->scenes()->detect(trackIndex, clipIndex, withObjects, minScene);
    return ok({{QStringLiteral("started"), true}, {QStringLiteral("clip"), clip.id}});
}

QList<drift::SceneRow> McpController::sceneRows(int trackIndex, int clipIndex, const drift::Clip **clip) const
{
    *clip = nullptr;
    if (trackIndex < 0 || clipIndex < 0) {
        for (const drift::Track &track : m_app->m_project.tracks()) {
            for (const drift::Clip &candidate : track.clips) {
                if (candidate.id == m_app->scenes()->clipId())
                    *clip = &candidate;
            }
        }
        return *clip ? m_app->scenes()->list() : QList<drift::SceneRow>{};
    }
    const auto &tracks = m_app->m_project.tracks();
    if (trackIndex >= tracks.size() || clipIndex >= tracks.at(trackIndex).clips.size())
        return {};
    *clip = &tracks.at(trackIndex).clips.at(clipIndex);
    if ((*clip)->id == m_app->scenes()->clipId())
        return m_app->scenes()->list();
    drift::SceneAnalysis analysis;
    if (drift::loadCachedAnalysis(m_app->scenes()->sceneRequestFor(**clip, true, 0.0), &analysis)
        || drift::loadCachedAnalysis(m_app->scenes()->sceneRequestFor(**clip, false, 0.0), &analysis))
        return sceneRowsFromAnalysis(analysis);
    return {};
}

QJsonObject McpController::listScenes(const QString &label, double minScore,
                                         const QString &sort, int limit, int trackIndex,
                                         int clipIndex) const
{
    using namespace drift::mcp;
    const drift::Clip *clip = nullptr;
    const QList<drift::SceneRow> scenes = sceneRows(trackIndex, clipIndex, &clip);
    if (trackIndex >= 0 && !clip)
        return err("not_found", QStringLiteral("no clip at track %1 index %2").arg(trackIndex).arg(clipIndex));
    if (scenes.isEmpty()) {
        return err("not_found", clip ? QStringLiteral("Clip %1 has no scene analysis — call detect_scenes({clip}) first").arg(clip->id)
                                     : QStringLiteral("No scene analysis yet — call detect_scenes first"));
    }

    QList<drift::SceneRow> rows;
    for (const drift::SceneRow &scene : scenes) {
        if (SceneDetectController::sceneMatches(scene, label, minScore))
            rows.append(scene);
    }

    if (sort.compare(QLatin1String("score"), Qt::CaseInsensitive) == 0) {
        std::sort(rows.begin(), rows.end(),
                  [](const drift::SceneRow &a, const drift::SceneRow &b) { return a.score > b.score; });
    }

    QJsonArray out;
    for (const drift::SceneRow &scene : std::as_const(rows)) {
        if (limit > 0 && out.size() >= limit)
            break;
        QJsonArray labels;
        for (const QString &name : scene.labels)
            labels.append(name);
        out.append(QJsonObject{
            {QStringLiteral("index"), scene.index},
            {QStringLiteral("start"), scene.sourceStart},
            {QStringLiteral("end"), scene.sourceEnd},
            {QStringLiteral("duration"), scene.duration},
            {QStringLiteral("timeline_start"), SceneDetectController::sourceToTimeline(*clip, scene.sourceStart)},
            {QStringLiteral("timeline_end"), SceneDetectController::sourceToTimeline(*clip, scene.sourceEnd)},
            {QStringLiteral("thumb"), scene.thumbnailSeconds},
            {QStringLiteral("timeline_thumb"), SceneDetectController::sourceToTimeline(*clip, scene.thumbnailSeconds)},
            {QStringLiteral("motion"), scene.motion},
            {QStringLiteral("loudness"), scene.loudness},
            {QStringLiteral("objects"), scene.objects},
            {QStringLiteral("score"), scene.score},
            {QStringLiteral("labels"), labels},
        });
    }

    return ok({{QStringLiteral("clip"), clip->id},
               {QStringLiteral("scenes"), out},
               {QStringLiteral("n"), out.size()},
               {QStringLiteral("total"), int(scenes.size())}});
}

QJsonObject McpController::describeClip(int topCount, int trackIndex, int clipIndex) const
{
    using namespace drift::mcp;
    const drift::Clip *clip = nullptr;
    const QList<drift::SceneRow> scenes = sceneRows(trackIndex, clipIndex, &clip);
    if (trackIndex >= 0 && !clip)
        return err("not_found", QStringLiteral("no clip at track %1 index %2").arg(trackIndex).arg(clipIndex));
    if (scenes.isEmpty()) {
        return err("not_found", clip ? QStringLiteral("Clip %1 has no scene analysis — call detect_scenes({clip}) first").arg(clip->id)
                                     : QStringLiteral("No scene analysis yet — call detect_scenes first"));
    }

    double shortest = std::numeric_limits<double>::max();
    double longest = 0.0;
    double totalScore = 0.0;
    double totalDuration = 0.0;

    // Screen time per object class, which is the figure that says what a clip is actually
    // *of* — a label on one brief shot means much less than one spanning half the footage.
    QHash<QString, int> labelScenes;
    QHash<QString, double> labelSeconds;

    for (const drift::SceneRow &scene : scenes) {
        shortest = qMin(shortest, scene.duration);
        longest = qMax(longest, scene.duration);
        totalScore += scene.score;
        totalDuration += scene.duration;
        for (const QString &name : scene.labels) {
            labelScenes[name] += 1;
            labelSeconds[name] += scene.duration;
        }
    }

    QList<QString> names = labelScenes.keys();
    std::sort(names.begin(), names.end(), [&labelSeconds](const QString &a, const QString &b) {
        return labelSeconds.value(a) > labelSeconds.value(b);
    });
    QJsonArray labels;
    for (const QString &name : std::as_const(names)) {
        labels.append(QJsonObject{{QStringLiteral("name"), name},
                                  {QStringLiteral("scenes"), labelScenes.value(name)},
                                  {QStringLiteral("seconds"), labelSeconds.value(name)}});
    }

    QList<drift::SceneRow> ranked = scenes;
    std::sort(ranked.begin(), ranked.end(),
              [](const drift::SceneRow &a, const drift::SceneRow &b) { return a.score > b.score; });

    QJsonArray top;
    for (const drift::SceneRow &scene : std::as_const(ranked)) {
        if (top.size() >= qMax(0, topCount))
            break;
        top.append(QJsonObject{
            {QStringLiteral("index"), scene.index},
            {QStringLiteral("start"), scene.sourceStart},
            {QStringLiteral("duration"), scene.duration},
            {QStringLiteral("score"), scene.score},
        });
    }

    bool objectsScanned = false;
    for (const drift::SceneRow &scene : scenes) {
        if (!scene.labels.isEmpty()) {
            objectsScanned = true;
            break;
        }
    }

    return ok({{QStringLiteral("clip"), clip->id},
               {QStringLiteral("duration"), totalDuration},
               {QStringLiteral("scenes"), int(scenes.size())},
               {QStringLiteral("cuts"), int(scenes.size()) - 1},
               {QStringLiteral("shortest"), shortest},
               {QStringLiteral("longest"), longest},
               {QStringLiteral("mean_score"), totalScore / scenes.size()},
               {QStringLiteral("objects_scanned"), objectsScanned},
               {QStringLiteral("labels"), labels},
               {QStringLiteral("top"), top}});
}

QJsonObject McpController::findScenes(const QString &label, double minScore, int trackIndex,
                                         int limit) const
{
    using namespace drift::mcp;

    struct Hit
    {
        QString clipId;
        int index = 0;
        double start = 0.0;
        double end = 0.0;
        double timelineStart = 0.0;
        double timelineEnd = 0.0;
        double score = 0.0;
        QStringList labels;
    };

    QList<Hit> hits;
    QJsonArray unscanned;

    for (int t = 0; t < m_app->m_project.tracks().size(); ++t) {
        if (trackIndex >= 0 && t != trackIndex)
            continue;
        for (const drift::Clip &clip : m_app->m_project.tracks().at(t).clips) {
            if (clip.type != drift::ClipType::Video || clip.path.isEmpty())
                continue;

            // Read from the on-disk cache rather than the live analysis: only one clip's
            // scenes are live at a time, and the point of this op is to search them all.
            // Labelled and unlabelled scans are cached separately, so look for both rather
            // than reporting a clip as unscanned because only the labelled pass exists.
            drift::SceneAnalysis analysis;
            if (!drift::loadCachedAnalysis(m_app->scenes()->sceneRequestFor(clip, true, 0.0), &analysis)
                && !drift::loadCachedAnalysis(m_app->scenes()->sceneRequestFor(clip, false, 0.0), &analysis)) {
                unscanned.append(clip.id);
                continue;
            }

            for (int i = 0; i < analysis.scenes.size(); ++i) {
                const drift::Scene &scene = analysis.scenes.at(i);
                if (scene.score < minScore)
                    continue;
                if (!label.isEmpty() && !scene.labels.contains(label, Qt::CaseInsensitive))
                    continue;

                Hit hit;
                hit.clipId = clip.id;
                hit.index = i;
                hit.start = drift::usToSeconds(scene.sourceIn);
                hit.end = drift::usToSeconds(scene.sourceOut);
                hit.timelineStart = SceneDetectController::sourceToTimeline(clip, hit.start);
                hit.timelineEnd = SceneDetectController::sourceToTimeline(clip, hit.end);
                hit.score = scene.score;
                hit.labels = scene.labels;
                hits.append(hit);
            }
        }
    }

    std::sort(hits.begin(), hits.end(),
              [](const Hit &a, const Hit &b) { return a.score > b.score; });

    QJsonArray out;
    for (const Hit &hit : std::as_const(hits)) {
        if (limit > 0 && out.size() >= limit)
            break;
        QJsonArray labels;
        for (const QString &name : hit.labels)
            labels.append(name);
        out.append(QJsonObject{{QStringLiteral("clip"), hit.clipId},
                               {QStringLiteral("index"), hit.index},
                               {QStringLiteral("start"), hit.start},
                               {QStringLiteral("end"), hit.end},
                               {QStringLiteral("timeline_start"), hit.timelineStart},
                               {QStringLiteral("timeline_end"), hit.timelineEnd},
                               {QStringLiteral("score"), hit.score},
                               {QStringLiteral("labels"), labels}});
    }

    return ok({{QStringLiteral("scenes"), out},
               {QStringLiteral("n"), out.size()},
               {QStringLiteral("unscanned"), unscanned}});
}

QJsonObject McpController::aiCapabilities() const
{
    using namespace drift::mcp;

    struct Capability
    {
        const char *kind;
        bool installed;
        const char *unlocks;
    };

    const Capability capabilities[] = {
        {"whisper-model", drift::WhisperTranscriber::modelPresent(),
         "generate_subtitles — speech to timed captions"},
        {"sam2-model", drift::Sam2Segmenter::modelPresent(),
         "subject cutout and mask generation — click to pick any subject"},
        {"rvm-model", drift::RvmMatter::modelPresent(),
         "people cutout — no prompt, soft alpha, decontaminated foreground"},
        {"face-model", drift::FaceLandmarker::modelPresent(),
         "face tracking and the face warp effects"},
        {"denoise-model", drift::DeepFilterDenoiser::modelPresent(),
         "background noise removal from audio"},
        {"stem-model", drift::StemSeparator::modelPresent(),
         "voice isolation — split audio into vocals and accompaniment; drum hits in analyze_rhythm without the vocals"},
        {"object-model", m_app->objectDetectionAvailable(),
         "detect_scenes({with_objects:true}) — labels each shot with what is in it"},
        {"vad-model", drift::SileroVad::modelPresent(),
         "detect_silence / remove_silence method:\"vad\" — speech detection that ignores music and noise"},
        {"align-model", !drift::CtcAligner::installedLanguages().isEmpty(),
         "transcribe — measured word timings (per language) for cut_words and word-exact captions"},
        {"diarize-model", drift::SpeakerDiarizer::modelPresent(),
         "diarize / transcribe({diarize:true}) — who is speaking when"},
        {"depth-model", drift::VdaDepth::modelPresent(),
         "depth estimation for the depth effects — 3D relighting, depth of field, fog, occlusion"},
        {"audio-tag-model", drift::ClapTagger::modelPresent(),
         "audio_tag / audio_find / audio_rank — name the sounds and sections of audio, find or rank media by a sound"},
        {"beat-this-model", drift::BeatThis::modelPresent(),
         "detect_beats / analyze_rhythm — beats and downbeats from the Beat This! model instead of signal processing"},
        {"audio-class-model", drift::AstClassifier::modelPresent(),
         "audio_presence — where speech and music are; also speech / music in audio_tag and audio_sheet"},
    };

    QJsonArray models;
    for (const Capability &capability : capabilities) {
        QJsonObject row{{QStringLiteral("kind"), QString::fromUtf8(capability.kind)},
                        {QStringLiteral("installed"), capability.installed},
                        {QStringLiteral("unlocks"), QString::fromUtf8(capability.unlocks)}};
        if (qstrcmp(capability.kind, "align-model") == 0)
            row.insert(QStringLiteral("languages"), QJsonArray::fromStringList(drift::CtcAligner::installedLanguages()));
        models.append(row);
    }

    // A model is useless without a runtime to execute it, so report that too rather than
    // letting an agent conclude a feature is available when nothing can run it.
    const QString variant = drift::ort::activeVariant();
    return ok({{QStringLiteral("models"), models},
               {QStringLiteral("cloud"), m_app->m_cloud->statusJson()},
               {QStringLiteral("runtime"), variant.isEmpty() ? QStringLiteral("none") : variant},
               {QStringLiteral("hint"),
                QStringLiteral("Missing pieces install with list_addons / install_addon, or from "
                               "Extras in the app.")}});
}

QJsonObject McpController::setClipVolume(int trackIndex, int clipIndex, double value,
                                            bool atGiven, double atSeconds)
{
    using namespace drift::mcp;
    if (trackIndex < 0 || trackIndex >= m_app->m_project.tracks().size())
        return err("not_found", QStringLiteral("No such track"));
    if (clipIndex < 0 || clipIndex >= m_app->m_project.tracks().at(trackIndex).clips.size())
        return err("not_found", QStringLiteral("No such clip"));

    const double clamped = qBound(0.0, value, 2.0);

    // With a time, this is unambiguously a keyframe write and setClipKeyframe already forces
    // one there.
    if (atGiven) {
        m_app->setClipKeyframe(trackIndex, clipIndex, QStringLiteral("volume"), atSeconds, clamped);
    } else {
        // Without one it is an ordinary level change, which is the slider's contract, not the
        // diamond's: the edit rule at the playhead.
        const drift::Project before = m_app->m_project;
        drift::Clip &clip = m_app->m_project.tracks()[trackIndex].clips[clipIndex];
        const drift::TimeUs relative = drift::appdetail::clipRelativeUs(clip, m_app->m_playheadUs);
        m_app->writeClipProp(clip, QStringLiteral("volume"), relative, clamped, drift::KeyWrite::Edit,
                             m_app->m_recordKeyframes);
        // Already at that level: no edit, so a batch repeating it leaves no empty undo step.
        if (clip.volume != before.tracks().at(trackIndex).clips.at(clipIndex).volume) {
            m_app->pushProjectEdit(before, QStringLiteral("Set volume"));
            m_app->finishEdit(QStringLiteral("Set volume"));
        }
    }

    const drift::Clip &after = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    QJsonObject reply{
        {QStringLiteral("id"), after.id},
        {QStringLiteral("value"), round3(clamped)},
        {QStringLiteral("volumeKeys"), after.volume.keyframes().size()},
    };
    if (!qFuzzyCompare(clamped + 1.0, value + 1.0))
        reply.insert(QStringLiteral("clamped"), true);
    return ok(reply);
}

QJsonObject McpController::audioSummary() const
{
    using namespace drift::mcp;
    QJsonArray trackRows;
    int audioClips = 0;

    const QList<drift::Track> &tracks = m_app->m_project.tracks();
    QJsonArray soloed;
    for (int t = 0; t < tracks.size(); ++t) {
        const drift::Track &track = tracks.at(t);
        // Whatever its clips: a soloed track with nothing on it still silences the others.
        if (track.solo)
            soloed.append(t);
        // Same rule the mixer applies: audio clips always, video clips unless their embedded
        // audio is suppressed. Anything else on the timeline is silent by construction.
        if (track.type != drift::TrackType::Audio && track.type != drift::TrackType::Video)
            continue;

        QJsonArray clipRows;
        for (int c = 0; c < track.clips.size(); ++c) {
            const drift::Clip &clip = track.clips.at(c);
            const bool carries = clip.type == drift::ClipType::Audio
                                 || (clip.type == drift::ClipType::Video
                                     && !clip.suppressEmbeddedAudio);
            if (!carries)
                continue;

            if (m_app->m_assetLibrary)
                m_app->m_assetLibrary->ensureAudioPresence(clip.assetId);
            const drift::MediaAsset *asset = m_app->m_project.asset(clip.assetId);

            QJsonObject row{
                {QStringLiteral("clip"), clip.id},
                {QStringLiteral("start"), round3(drift::usToSeconds(clip.timelineStart))},
                {QStringLiteral("dur"), round3(drift::usToSeconds(clip.timelineDuration))},
                {QStringLiteral("type"), drift::clipTypeToString(clip.type)},
                {QStringLiteral("volumeKeys"), clip.volume.keyframes().size()},
                {QStringLiteral("audioEffects"), clip.audioEffects.size()},
            };
            if (clip.spatial.enabled)
                row.insert(QStringLiteral("spatial"), true);
            if (clip.fadeInUs > 0)
                row.insert(QStringLiteral("fadeIn"), round3(drift::usToSeconds(clip.fadeInUs)));
            if (clip.fadeOutUs > 0)
                row.insert(QStringLiteral("fadeOut"), round3(drift::usToSeconds(clip.fadeOutUs)));
            if (asset) {
                row.insert(QStringLiteral("hasAudio"), asset->hasAudio);
                if (asset->sampleRate > 0)
                    row.insert(QStringLiteral("sampleRate"), asset->sampleRate);
                if (asset->channels > 0)
                    row.insert(QStringLiteral("channels"), asset->channels);
            }
            clipRows.append(row);
            ++audioClips;
        }

        if (clipRows.isEmpty())
            continue;
        QJsonObject trackRow{
            {QStringLiteral("i"), t},
            {QStringLiteral("type"), drift::trackTypeToString(track.type)},
            {QStringLiteral("muted"), track.muted},
            {QStringLiteral("items"), clipRows},
        };
        // Only when set: while any track is soloed, the others are silent whatever their muted says.
        if (track.solo)
            trackRow.insert(QStringLiteral("solo"), true);
        trackRows.append(trackRow);
    }

    QJsonObject beats{
        {QStringLiteral("analysed"), !m_app->m_beatAnalysis.isEmpty()},
        {QStringLiteral("gridVisible"), m_app->m_beatGridVisible},
        {QStringLiteral("onsetsVisible"), m_app->m_onsetsVisible},
    };
    if (!m_app->m_beatAnalysis.isEmpty()) {
        beats.insert(QStringLiteral("bpm"), round2(m_app->m_beatMap.bpm));
        beats.insert(QStringLiteral("stale"),
                     m_app->m_beatFromMix && m_app->m_beatAudioFingerprint != m_app->audioLayoutFingerprint());
    }

    QJsonObject reply{
        {QStringLiteral("sampleRate"), m_app->m_project.sampleRate()},
        {QStringLiteral("dur"), round3(drift::usToSeconds(m_app->m_project.durationUs()))},
        {QStringLiteral("audioClips"), audioClips},
        {QStringLiteral("tracks"), trackRows},
        {QStringLiteral("beats"), beats},
    };
    if (m_app->m_project.spatialAudio() != drift::SpatialAudioSettings{}) {
        reply.insert(QStringLiteral("spatial_audio"),
                     spatialAudioState());
    }
    if (!soloed.isEmpty())
        reply.insert(QStringLiteral("soloed"), soloed);
    return ok(reply);
}

namespace {

struct SilenceRange
{
    double start = 0.0;
    double end = 0.0;
};

QVector<float> blockingSpeechPeaks(const drift::Project &snap, double startSeconds, double durSeconds,
                                   int buckets)
{
    const int rate = 8000;
    const qint64 frames = static_cast<qint64>(durSeconds * rate);
    if (frames <= 0 || buckets <= 0)
        return {};
    const drift::TimeUs startUs = drift::secondsToUs(startSeconds);
    auto raw = std::make_shared<QVector<float>>();
    QEventLoop loop;
    (void)QtConcurrent::run([snap, startUs, frames, buckets, raw, &loop]() {
        AudioMixer mixer;
        mixer.setProject(&snap);
        mixer.setSpatialEnabled(false);
        *raw = MediaWaveform::speechPeaks(
            frames, rate, buckets,
            [&mixer, startUs](float *out, qint64 frameOffset, int maxFrames) {
                const drift::TimeUs at = startUs + frameOffset * drift::kUsPerSecond / rate;
                mixer.mix(at, maxFrames, rate, out);
                return maxFrames;
            });
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();
    return *raw;
}

// The mix of `snap` over the range as 16 kHz mono, for the speech models.
std::vector<float> blockingMixMono16k(const drift::Project &snap, double startSeconds, double durSeconds)
{
    const int rate = drift::kSpeechSampleRate;
    const qint64 frames = static_cast<qint64>(durSeconds * rate);
    if (frames <= 0)
        return {};
    const drift::TimeUs startUs = drift::secondsToUs(startSeconds);
    auto mono = std::make_shared<std::vector<float>>();
    QEventLoop loop;
    (void)QtConcurrent::run([snap, startUs, frames, mono, &loop]() {
        AudioMixer mixer;
        mixer.setProject(&snap);
        mixer.setSpatialEnabled(false);
        mono->resize(static_cast<size_t>(frames));
        constexpr int kBlock = 4096;
        std::vector<float> stereo(kBlock * 2);
        for (qint64 off = 0; off < frames; off += kBlock) {
            const int n = static_cast<int>(std::min<qint64>(kBlock, frames - off));
            std::fill(stereo.begin(), stereo.begin() + n * 2, 0.0f);
            mixer.mix(startUs + off * drift::kUsPerSecond / rate, n, rate, stereo.data());
            for (int i = 0; i < n; ++i)
                (*mono)[static_cast<size_t>(off + i)] = 0.5f * (stereo[i * 2] + stereo[i * 2 + 1]);
        }
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();
    return *mono;
}

drift::LoudnessResult blockingLoudness(McpController::LoudnessJob job)
{
    auto result = std::make_shared<drift::LoudnessResult>();
    QEventLoop loop;
    (void)QtConcurrent::run([job = std::move(job), result, &loop]() {
        *result = McpController::measureLoudnessJob(job);
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();
    return *result;
}

// The clip whose sound a clip-scoped analysis should hear. A video whose audio was separated
// plays nothing itself (its embedded audio is suppressed), so muting everything else left a clip
// that read as wall-to-wall silence — and remove_silence then deleted it outright.
QString audibleClipIdFor(const drift::Project &project, const drift::Clip &clip)
{
    if (!clip.suppressEmbeddedAudio)
        return clip.id;
    for (const drift::ClipRef &ref : drift::linkedPartners(project, clip)) {
        const drift::Clip &partner = project.tracks().at(ref.trackIndex).clips.at(ref.clipIndex);
        if (project.tracks().at(ref.trackIndex).type == drift::TrackType::Audio)
            return partner.id;
    }
    return clip.id;
}

QList<SilenceRange> rangesFromPeaks(const QVector<float> &peaks, double startSeconds,
                                    double durSeconds, double threshold, double minDuration,
                                    double padding)
{
    QList<SilenceRange> ranges;
    if (peaks.isEmpty() || durSeconds <= 0.0)
        return ranges;
    const double bucket = durSeconds / double(peaks.size());
    int run = -1;
    for (int i = 0; i <= peaks.size(); ++i) {
        const bool silent = i < peaks.size() && peaks.at(i) < threshold;
        if (silent && run < 0)
            run = i;
        if (!silent && run >= 0) {
            SilenceRange r;
            r.start = startSeconds + run * bucket + padding;
            r.end = startSeconds + i * bucket - padding;
            if (r.end - r.start >= minDuration)
                ranges.append(r);
            run = -1;
        }
    }
    return ranges;
}

} // namespace


namespace {

constexpr double kMcpWaveformImageMaxSeconds = 600.0;
constexpr int kMcpWaveformImageMaxWidth = 2000;
constexpr int kMcpSpectrogramBins = 64;


QByteArray encodePng(const QImage &image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}


} // namespace


QJsonObject McpController::waveformImage(const QString &mode, int trackIndex, int clipIndex,
                                            const QString &assetId, double startSeconds,
                                            double durSeconds, int width, int height,
                                            bool spectrogram, int summaryBuckets, bool words) const
{
    using namespace drift::mcp;
    using namespace drift::waveformsheet;

    width = qBound(200, width, kMcpWaveformImageMaxWidth);
    height = qBound(120, height, 800);
    summaryBuckets = qBound(1, summaryBuckets, kMcpMaxBuckets);

    Input in;
    Options opt;
    opt.width = width;
    opt.height = height;
    QStringList lanes{QStringLiteral("mixed")};
    QString source = mode;
    double start = qMax(0.0, startSeconds);
    double dur = durSeconds;

    if (mode == QLatin1String("asset")) {
        const drift::MediaAsset *asset = m_app->m_project.asset(assetId);
        if (!asset)
            return err("not_found", QStringLiteral("Unknown asset"));
        if (asset->path.isEmpty())
            return err("type_mismatch", QStringLiteral("Asset has no file"));
        const double total = drift::usToSeconds(asset->durationUs);
        dur = durSeconds > 0.0 ? qMin(durSeconds, total - start) : total - start;
        if (dur <= 0.0)
            return err("bad_args", QStringLiteral("Range is past the end of the asset"));
        if (dur > kMcpWaveformImageMaxSeconds)
            return err("bad_args", QStringLiteral("duration must be <= %1 seconds for image mode").arg(kMcpWaveformImageMaxSeconds));
        in.mixed = blockingSourcePeaks(asset->path, start, dur, width);
        if (in.mixed.isEmpty())
            return err("not_found", QStringLiteral("No audio decoded for that range"));
    } else {
        drift::Project snap = m_app->m_project;
        if (mode == QLatin1String("clip")) {
            const auto &tracks = m_app->m_project.tracks();
            if (trackIndex < 0 || trackIndex >= tracks.size() || clipIndex < 0
                || clipIndex >= tracks.at(trackIndex).clips.size())
                return err("not_found", QStringLiteral("no clip at track %1 index %2").arg(trackIndex).arg(clipIndex));
            const drift::Clip &clip = tracks.at(trackIndex).clips.at(clipIndex);
            drift::muteAllButClip(snap, clip.id);
            start = drift::usToSeconds(clip.timelineStart);
            dur = drift::usToSeconds(clip.timelineDuration);
        }
        if (dur <= 0.0)
            return err("bad_args", QStringLiteral("duration must be > 0"));
        if (dur > kMcpWaveformImageMaxSeconds)
            return err("bad_args", QStringLiteral("duration must be <= %1 seconds for image mode").arg(kMcpWaveformImageMaxSeconds));

        const int rate = spectrogram ? 16000 : 8000;
        const qint64 frames = static_cast<qint64>(dur * rate);
        if (frames <= 0)
            return err("bad_args", QStringLiteral("duration is too short to measure"));
        const drift::TimeUs startUs = drift::secondsToUs(start);

        struct Mixed
        {
            QVector<float> mixed;
            QVector<float> speech;
            QVector<QVector<float>> spectrogram;
        };
        auto out = std::make_shared<Mixed>();
        QEventLoop loop;
        (void)QtConcurrent::run([snap, startUs, frames, rate, width, spectrogram, out, &loop]() {
            AudioMixer mixer;
            mixer.setProject(&snap);
            mixer.setSpatialEnabled(false);
            QVector<float> pcm(static_cast<qsizetype>(frames) * 2);
            constexpr int kChunk = 4096;
            for (qint64 done = 0; done < frames; done += kChunk) {
                const int want = static_cast<int>(qMin<qint64>(kChunk, frames - done));
                const drift::TimeUs at = startUs + done * drift::kUsPerSecond / rate;
                mixer.mix(at, want, rate, pcm.data() + done * 2);
            }
            const MediaWaveform::FillChunk fill = [&pcm, frames](float *dst, qint64 offset, int maxFrames) {
                const int got = static_cast<int>(qMin<qint64>(maxFrames, frames - offset));
                if (got <= 0)
                    return 0;
                std::copy_n(pcm.constData() + offset * 2, static_cast<qsizetype>(got) * 2, dst);
                return got;
            };
            out->mixed = MediaWaveform::mixedPeaks(frames, rate, width, fill);
            out->speech = MediaWaveform::speechPeaks(frames, rate, width, fill);
            if (spectrogram) {
                QVector<float> mono(static_cast<qsizetype>(frames));
                for (qint64 i = 0; i < frames; ++i)
                    mono[i] = 0.5f * (pcm[i * 2] + pcm[i * 2 + 1]);
                out->spectrogram = drift::waveformsheet::spectrogram(mono.constData(), frames, rate,
                                                                     kMcpSpectrogramBins, width);
            }
            QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
        });
        loop.exec();

        in.mixed = out->mixed;
        in.speech = out->speech;
        in.spectrogram = out->spectrogram;
        lanes.append(QStringLiteral("speech"));
        if (spectrogram)
            lanes.append(QStringLiteral("spectrogram"));
        for (const SilenceRange &r : rangesFromPeaks(out->speech, start, dur, 0.02, 0.35, 0.0))
            in.silence.append({r.start, r.end});

        if (!m_app->m_beatAnalysis.isEmpty()
            && (!m_app->m_beatFromMix || m_app->audioLayoutFingerprint() == m_app->m_beatAudioFingerprint)) {
            for (const drift::RhythmOnset &o : m_app->m_beatMap.onsets)
                if (o.seconds >= start && o.seconds <= start + dur)
                    in.onsets.append(o.seconds);
            for (const drift::RhythmBeat &b : m_app->m_beatMap.beats)
                if (b.seconds >= start && b.seconds <= start + dur)
                    in.beats.append(b.seconds);
        }
    }

    in.startSeconds = start;
    in.durationSeconds = dur;
    // The transcript's words under the waveform: asset mode reads them in source time, clip and
    // timeline modes as the timeline plays them.
    if (words) {
        const drift::TimeUs a = drift::secondsToUs(start);
        const drift::TimeUs b = drift::secondsToUs(start + dur);
        if (mode == QLatin1String("asset")) {
            if (const drift::TranscriptPtr t = m_app->m_project.transcript(assetId)) {
                for (const int i : t->wordsInRange(a, b)) {
                    const drift::TranscriptWord &w = t->words.at(i);
                    if (drift::isSpeechToken(w))
                        in.words.append({drift::usToSeconds(w.startUs), drift::usToSeconds(w.endUs), w.text, i});
                }
            }
        } else {
            const QString only = mode == QLatin1String("clip")
                                     ? m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).id
                                     : QString();
            for (const drift::TimelineWord &tw : drift::transcriptWordsOnTimeline(m_app->m_project, a, b, only)) {
                if (drift::isSpeechToken(tw.word))
                    in.words.append({drift::usToSeconds(tw.word.startUs), drift::usToSeconds(tw.word.endUs),
                                     tw.word.text, tw.index});
            }
        }
        if (!in.words.isEmpty())
            lanes.append(QStringLiteral("words"));
    }
    const QImage image = render(in, opt);
    if (image.isNull())
        return err("capture_failed", QStringLiteral("Could not render waveform"));

    QJsonObject meta = peaksReply(reduceRawPeaks(in.mixed, summaryBuckets), start, dur, source);
    if (!meta.value(QStringLiteral("ok")).toBool())
        return meta;
    QJsonArray laneArr;
    for (const QString &l : lanes)
        laneArr.append(l);
    meta.insert(QStringLiteral("image"),
                QJsonObject{{QStringLiteral("w"), image.width()},
                            {QStringLiteral("h"), image.height()},
                            {QStringLiteral("lanes"), laneArr},
                            {QStringLiteral("axis_step"), axisStepSeconds(dur, width)}});
    QJsonArray silence;
    for (const auto &r : in.silence)
        silence.append(QJsonObject{{QStringLiteral("start"), round3(r.first)},
                                   {QStringLiteral("end"), round3(r.second)}});
    meta.insert(QStringLiteral("silence"), silence);
    if (!in.words.isEmpty()) {
        constexpr int kMaxWords = 400;
        QJsonArray wordArr;
        for (const WordLabel &w : std::as_const(in.words)) {
            if (wordArr.size() >= kMaxWords)
                break;
            wordArr.append(QJsonObject{{QStringLiteral("i"), w.index},
                                       {QStringLiteral("text"), w.text},
                                       {QStringLiteral("start"), round3(w.start)},
                                       {QStringLiteral("end"), round3(w.end)}});
        }
        meta.insert(QStringLiteral("words"), wordArr);
        if (in.words.size() > kMaxWords)
            meta.insert(QStringLiteral("words_truncated"), true);
    }
    meta.insert(QStringLiteral("onsets"), in.onsets.size());
    meta.insert(QStringLiteral("beats"), in.beats.size());
    if (spectrogram && !in.spectrogram.isEmpty()) {
        meta.insert(QStringLiteral("spectrogram"),
                    QJsonObject{{QStringLiteral("bins"), kMcpSpectrogramBins},
                                {QStringLiteral("min_hz"), 50},
                                {QStringLiteral("max_hz"), 8000}});
    }
    return imageResult(meta, encodePng(image), QStringLiteral("image/png"));
}

QJsonObject McpController::detectSilence(int trackIndex, int clipIndex, double startSeconds,
                                            double durSeconds, double threshold, double minDuration,
                                            double padding, const QString &method) const
{
    using namespace drift::mcp;
    drift::Project snap = m_app->m_project.detachedCopy();
    QString source = QStringLiteral("timeline");
    double start = startSeconds;
    double dur = durSeconds;

    if (trackIndex >= 0 && clipIndex >= 0) {
        if (!m_app->isValidClipIndex(trackIndex, clipIndex))
            return err("not_found", QStringLiteral("Unknown clip"));
        const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
        drift::muteAllButClip(snap, audibleClipIdFor(m_app->m_project, clip));
        start = drift::usToSeconds(clip.timelineStart);
        dur = drift::usToSeconds(clip.timelineDuration);
        source = QStringLiteral("clip");
    } else {
        if (dur <= 0.0)
            return err("bad_args", QStringLiteral("clip, or start+duration, required"));
        start = qMax(0.0, start);
    }
    if (dur <= 0.0)
        return err("bad_args", QStringLiteral("Nothing to analyse"));

    QList<SilenceRange> ranges;
    if (method == QLatin1String("vad")) {
        if (!drift::SileroVad::modelPresent())
            return err("addon_missing", QStringLiteral("method vad needs the voice activity model: "
                                                       "install_addon({id:\"silero.vad\"})"));
        drift::SileroVad &vad = drift::SileroVad::instance();
        if (!vad.available())
            return err("addon_missing", vad.lastError());
        const std::vector<float> mono = blockingMixMono16k(snap, start, dur);
        // Off the GUI thread like the mix: an hour of audio is ~100k model runs.
        std::vector<float> probs;
        {
            QEventLoop loop;
            (void)QtConcurrent::run([&vad, &mono, &probs, &loop]() {
                probs = vad.probabilities(mono);
                QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
            });
            loop.exec();
        }
        if (probs.empty() && !mono.empty())
            return err("internal", vad.lastError());
        drift::VadParams params;
        params.threshold = static_cast<float>(qBound(0.05, threshold, 0.95));
        params.speechPadMs = qRound(qMax(0.0, padding) * 1000.0);
        const QList<drift::VadRange> speech = drift::vadSpeechRanges(probs, mono.size(), params);
        double cursor = start;
        auto addGap = [&](double a, double b) {
            if (b - a >= minDuration)
                ranges.append({a, b});
        };
        for (const drift::VadRange &r : speech) {
            addGap(cursor, start + drift::usToSeconds(r.startUs));
            cursor = start + drift::usToSeconds(r.endUs);
        }
        addGap(cursor, start + dur);
    } else if (method == QLatin1String("energy")) {
        const int buckets = qBound(8, int(qCeil(dur * 50.0)), 4096);
        const QVector<float> peaks = blockingSpeechPeaks(snap, start, dur, buckets);
        ranges = rangesFromPeaks(peaks, start, dur, threshold, minDuration, padding);
    } else {
        return err("bad_args", QStringLiteral("method must be energy or vad"));
    }
    QJsonArray out;
    for (const SilenceRange &r : ranges) {
        out.append(QJsonObject{{QStringLiteral("start"), r.start}, {QStringLiteral("end"), r.end}});
    }
    return ok({{QStringLiteral("ranges"), out},
               {QStringLiteral("threshold"), threshold},
               {QStringLiteral("source"), source},
               {QStringLiteral("method"), method},
               {QStringLiteral("n"), out.size()}});
}

QJsonObject McpController::removeSilence(int trackIndex, int clipIndex, double threshold,
                                            double minDuration, double padding, double declick,
                                            const QString &method)
{
    using namespace drift::mcp;
    QStringList targets;
    if (clipIndex >= 0 && trackIndex >= 0) {
        if (!m_app->isValidClipIndex(trackIndex, clipIndex))
            return err("not_found", QStringLiteral("Unknown clip"));
        targets.append(m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).id);
    } else if (trackIndex >= 0 && trackIndex < m_app->m_project.tracks().size()) {
        for (const drift::Clip &clip : m_app->m_project.tracks().at(trackIndex).clips)
            targets.append(clip.id);
    } else {
        return err("bad_args", QStringLiteral("clip or track required"));
    }

    const drift::TimeUs declickUs = drift::secondsToUs(qBound(0.0, declick, 0.5));
    const drift::TimeUs minKeepUs = qMax<drift::TimeUs>(drift::kCutMinEdgeUs, 2 * declickUs);
    const drift::Project before = m_app->m_project;
    QJsonArray removed;
    QSet<QString> handledLinks;
    bool changed = false;

    // Back to front: ripple only moves what lies after an edit, so earlier targets keep their place.
    for (int i = targets.size() - 1; i >= 0; --i) {
        int tr = -1, cl = -1;
        if (!findClipById(m_app->m_project, targets.at(i), &tr, &cl))
            continue;
        const drift::Clip clip = m_app->m_project.tracks().at(tr).clips.at(cl);
        if (clip.path.isEmpty() && clip.sequenceId.isEmpty())
            continue;
        if (!clip.linkId.isEmpty()) {
            if (handledLinks.contains(clip.linkId))
                continue;
            handledLinks.insert(clip.linkId);
        }
        const QJsonObject detected =
            detectSilence(tr, cl, 0, 0, threshold, minDuration, padding, method);
        if (!detected.value(QStringLiteral("ok")).toBool())
            return detected;
        QList<drift::TimeRangeUs> silences;
        for (const QJsonValue &v : detected.value(QStringLiteral("ranges")).toArray()) {
            const QJsonObject r = v.toObject();
            silences.append({drift::secondsToUs(r.value(QStringLiteral("start")).toDouble()),
                             drift::secondsToUs(r.value(QStringLiteral("end")).toDouble())});
        }
        const QList<drift::TimeRangeUs> kept = drift::keptTimelineIntervals(clip, silences, minKeepUs);
        if (kept.size() == 1 && kept.first().startUs == clip.timelineStart
            && kept.first().endUs == clip.timelineEnd())
            continue;

        // Report what actually goes, measured against the clip before this edit.
        drift::TimeUs cursor = clip.timelineStart;
        QJsonArray clipRemoved;
        for (const drift::TimeRangeUs &k : kept) {
            if (k.startUs > cursor)
                clipRemoved.append(QJsonObject{{QStringLiteral("start"), drift::usToSeconds(cursor)},
                                               {QStringLiteral("end"), drift::usToSeconds(k.startUs)}});
            cursor = k.endUs;
        }
        if (cursor < clip.timelineEnd())
            clipRemoved.append(QJsonObject{{QStringLiteral("start"), drift::usToSeconds(cursor)},
                                           {QStringLiteral("end"), drift::usToSeconds(clip.timelineEnd())}});

        if (!m_app->replaceClipGroupWithSegments(
                tr, cl,
                [&kept, declickUs](const drift::Clip &member) {
                    return drift::packedSegments(member, kept, declickUs);
                },
                true, nullptr))
            continue;
        changed = true;
        for (int r = clipRemoved.size() - 1; r >= 0; --r)
            removed.prepend(clipRemoved.at(r));
    }

    if (changed) {
        m_app->pushProjectEdit(before, AppController::tr("Remove silence"));
        m_app->finishEdit(AppController::tr("Remove silence"));
    }

    QJsonArray surviving;
    for (const drift::Track &track : m_app->m_project.tracks()) {
        for (const drift::Clip &clip : track.clips)
            surviving.append(clip.id);
    }
    return ok({{QStringLiteral("removed"), removed},
               {QStringLiteral("clips"), surviving},
               {QStringLiteral("n"), removed.size()}});
}

McpController::LoudnessJob McpController::clipLoudnessJob(int trackIndex, int clipIndex) const
{
    LoudnessJob job;
    job.snap = m_app->m_project.detachedCopy();
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    drift::muteAllButClip(job.snap, clip.id);
    job.startSeconds = drift::usToSeconds(clip.timelineStart);
    job.durSeconds = drift::usToSeconds(clip.timelineDuration);
    return job;
}

drift::LoudnessResult McpController::measureLoudnessJob(const LoudnessJob &job,
                                                        const std::function<bool(double)> &keepGoing)
{
    const int rate = 48000;
    const qint64 frames = static_cast<qint64>(job.durSeconds * rate);
    if (frames <= 0)
        return {};
    const drift::TimeUs startUs = drift::secondsToUs(job.startSeconds);
    AudioMixer mixer;
    mixer.setProject(&job.snap);
    // Measure the mix as it is, not as the master clipper leaves it: softClip saturates to
    // exactly 1.0f, so a peak read after it is 0.0 dBFS however hot the mix really is.
    mixer.setMasterClipEnabled(false);
    return drift::measureLoudness(
        frames, rate, [&](float *out, qint64 frameOffset, int maxFrames) {
            if (keepGoing && !keepGoing(double(frameOffset) / double(frames)))
                return 0;
            const drift::TimeUs at = startUs + frameOffset * drift::kUsPerSecond / rate;
            mixer.mix(at, maxFrames, rate, out);
            return maxFrames;
        });
}

QJsonObject McpController::analyzeLoudness(int trackIndex, int clipIndex, double startSeconds,
                                              double durSeconds) const
{
    using namespace drift::mcp;
    LoudnessJob job;
    if (trackIndex >= 0 && clipIndex >= 0) {
        if (!m_app->isValidClipIndex(trackIndex, clipIndex))
            return err("not_found", QStringLiteral("Unknown clip"));
        job = clipLoudnessJob(trackIndex, clipIndex);
    } else if (durSeconds <= 0.0) {
        return err("bad_args", QStringLiteral("clip, or start+duration, required"));
    } else {
        job.snap = m_app->m_project.detachedCopy();
        job.startSeconds = startSeconds;
        job.durSeconds = durSeconds;
    }
    if (job.durSeconds <= 0.0)
        return err("bad_args", QStringLiteral("Nothing to measure"));
    const drift::LoudnessResult measured = blockingLoudness(std::move(job));
    if (!measured.ok)
        return err("bad_args", QStringLiteral("No audio in range"));
    return ok({{QStringLiteral("lufs"), measured.integratedLufs},
               {QStringLiteral("true_peak_db"), measured.truePeakDb},
               {QStringLiteral("duration"), measured.durationSeconds}});
}

namespace {

constexpr int kMcpAudioRate = 48000;
constexpr double kMcpMaxMeasureSeconds = 3600.0;
constexpr double kMcpMaxAnalysisSeconds = 600.0;
constexpr int kMcpMaxAudioEvents = 500;
constexpr int kMcpMaxSyncCues = 400;
constexpr int kMcpMaxCurvePoints = 600;
constexpr int kMcpMaxGapRows = 50;
constexpr int kMcpMaxClipRows = 20;
constexpr int kMcpMaxPresenceRows = 300;
constexpr int kMcpMaxRankedAssets = 100;
constexpr double kMcpSilentDbfs = -60.0;
constexpr int kMcpSheetMaxFrames = 30;
constexpr int kMcpSheetLongEdge = 1600;
constexpr int kMcpSheetJpegQuality = 88;
constexpr int kMcpSheetFrameHeight = 280;
constexpr double kMcpSheetFrameLag = 0.15;

struct MixedAudio
{
    QVector<float> mono;
    drift::LoudnessReport loudness;
};

// Mixes the project at 48 kHz in windows off the GUI thread, feeding the loudness pass as it
// pulls and keeping the mono fold-down when the event detector wants it. Master clipping is off:
// a hot mix has to read as hot, not as the 1.0 the soft clipper pins it to.
MixedAudio mixAnalysis(const drift::Project &snap, double startSeconds, double durSeconds,
                       bool wantMono, bool wantLoudness)
{
    const qint64 frames = static_cast<qint64>(durSeconds * kMcpAudioRate);
    if (frames <= 0)
        return {};
    MixedAudio out;
    if (wantMono)
        out.mono.resize(static_cast<qsizetype>(frames));
    const drift::TimeUs startUs = drift::secondsToUs(startSeconds);
    AudioMixer mixer;
    mixer.setProject(&snap);
    mixer.setSpatialEnabled(wantLoudness);
    mixer.setMasterClipEnabled(false);
    const auto fill = [&](float *dst, qint64 offset, int maxFrames) {
        const int n = static_cast<int>(qMin<qint64>(maxFrames, frames - offset));
        if (n <= 0)
            return 0;
        std::fill(dst, dst + static_cast<qsizetype>(n) * 2, 0.0f);
        mixer.mix(startUs + offset * drift::kUsPerSecond / kMcpAudioRate, n, kMcpAudioRate, dst);
        if (wantMono) {
            for (int i = 0; i < n; ++i)
                out.mono[static_cast<qsizetype>(offset + i)] = 0.5f * (dst[i * 2] + dst[i * 2 + 1]);
        }
        return n;
    };
    if (wantLoudness) {
        out.loudness = drift::analyzeLoudness(frames, kMcpAudioRate, fill);
    } else {
        constexpr int kChunk = 1 << 16;
        QVector<float> buffer(kChunk * 2);
        for (qint64 done = 0; done < frames; done += kChunk)
            fill(buffer.data(), done, kChunk);
    }
    return out;
}

MixedAudio blockingMixAnalysis(const drift::Project &snap, double startSeconds, double durSeconds,
                               bool wantMono, bool wantLoudness)
{
    auto out = std::make_shared<MixedAudio>();
    QEventLoop loop;
    (void)QtConcurrent::run([&snap, &loop, out, startSeconds, durSeconds, wantMono, wantLoudness]() {
        *out = mixAnalysis(snap, startSeconds, durSeconds, wantMono, wantLoudness);
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();
    return *out;
}

drift::AudioEventsResult detectEvents(const QVector<float> &mono, double startSeconds, bool leadIn)
{
    drift::AudioEventsOptions options;
    options.leadIn = leadIn;
    return drift::AudioEvents::analyze(mono.constData(), mono.size(), kMcpAudioRate, startSeconds, options);
}

drift::AudioEventsResult blockingEvents(const QVector<float> &mono, double startSeconds, bool leadIn)
{
    auto out = std::make_shared<drift::AudioEventsResult>();
    QEventLoop loop;
    (void)QtConcurrent::run([&mono, &loop, out, startSeconds, leadIn]() {
        *out = detectEvents(mono, startSeconds, leadIn);
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();
    return *out;
}

// Starts of the clips on video tracks, and their ends where nothing follows inside the
// timeline: the places the picture changes, strictly inside (start, end).
QList<double> videoCutTimes(const drift::Project &project, double start, double end)
{
    QList<double> raw;
    const double projectEnd = drift::usToSeconds(project.durationUs());
    for (const drift::Track &track : project.tracks()) {
        if (track.type != drift::TrackType::Video)
            continue;
        for (const drift::Clip &clip : track.clips) {
            raw.append(drift::usToSeconds(clip.timelineStart));
            const double e = drift::usToSeconds(clip.timelineEnd());
            if (e < projectEnd - 0.001)
                raw.append(e);
        }
    }
    std::sort(raw.begin(), raw.end());
    QList<double> cuts;
    for (double t : std::as_const(raw)) {
        if (t <= start + 0.001 || t >= end - 0.001)
            continue;
        if (!cuts.isEmpty() && t - cuts.last() < 0.001)
            continue;
        cuts.append(t);
    }
    return cuts;
}

QJsonObject curveJson(const drift::LoudnessCurve &curve, double offset)
{
    const int n = curve.lufs.size();
    const int stride = qMax(1, (n + kMcpMaxCurvePoints - 1) / kMcpMaxCurvePoints);
    QJsonArray values;
    for (int i = 0; i < n; i += stride)
        values.append(round2(curve.lufs.at(i)));
    return {{QStringLiteral("t0"), round3(offset + curve.t0)},
            {QStringLiteral("dt"), round3(curve.dt * stride)},
            {QStringLiteral("lufs"), values}};
}

QJsonObject loudnessJson(const drift::LoudnessReport &r, double offset, bool curves)
{
    QJsonObject o;
    if (r.hasIntegrated)
        o.insert(QStringLiteral("lufs"), round2(r.integratedLufs));
    if (r.hasLra)
        o.insert(QStringLiteral("lra_lu"), round2(r.lraLu));
    if (r.hasTruePeak) {
        o.insert(QStringLiteral("true_peak_db"), round2(r.truePeakDb));
        o.insert(QStringLiteral("sample_peak_db"), round2(r.samplePeakDb));
    }
    if (!r.momentary.lufs.isEmpty()) {
        o.insert(QStringLiteral("max_momentary"),
                 QJsonObject{{QStringLiteral("at"), round3(offset + r.maxMomentaryAt)},
                             {QStringLiteral("lufs"), round2(r.maxMomentaryLufs)}});
    }
    if (!r.shortTerm.lufs.isEmpty())
        o.insert(QStringLiteral("max_short_term_lufs"), round2(r.maxShortTermLufs));
    QJsonArray runs;
    for (const drift::ClippingRun &c : r.clippingRuns) {
        if (runs.size() >= kMcpMaxClipRows)
            break;
        runs.append(QJsonObject{{QStringLiteral("at"), round3(offset + c.start)}, {QStringLiteral("samples"), c.samples}});
    }
    o.insert(QStringLiteral("clipping"),
             QJsonObject{{QStringLiteral("samples"), static_cast<double>(r.clippedSamples)},
                         {QStringLiteral("runs"), r.clippingRuns.size()},
                         {QStringLiteral("at"), runs}});
    QJsonArray gaps;
    for (const drift::LoudnessGap &g : r.gaps) {
        if (gaps.size() >= kMcpMaxGapRows)
            break;
        QJsonObject row{{QStringLiteral("start"), round3(offset + g.start)},
                        {QStringLiteral("end"), round3(offset + g.end)},
                        {QStringLiteral("level_lufs"), round2(g.levelLufs)},
                        {QStringLiteral("kind"), g.kind}};
        if (!g.where.isEmpty())
            row.insert(QStringLiteral("where"), g.where);
        gaps.append(row);
    }
    o.insert(QStringLiteral("gaps"), gaps);
    if (r.gaps.size() > gaps.size())
        o.insert(QStringLiteral("gaps_total"), r.gaps.size());
    if (curves) {
        o.insert(QStringLiteral("momentary"), curveJson(r.momentary, offset));
        o.insert(QStringLiteral("short_term"), curveJson(r.shortTerm, offset));
    }
    return o;
}

QJsonObject eventJson(const drift::AudioEvent &e)
{
    return {{QStringLiteral("at"), round3(e.seconds)},
            {QStringLiteral("kind"), e.kind == drift::AudioEvent::Kind::Swell ? QStringLiteral("swell") : QStringLiteral("hit")},
            {QStringLiteral("strength"), round2(e.strength)},
            {QStringLiteral("level_db"), round2(e.levelDbfs)},
            {QStringLiteral("prominence_db"), round2(e.prominenceDb)},
            {QStringLiteral("band"), e.band},
            {QStringLiteral("length_ms"), e.lengthMs}};
}

QJsonObject syncStatsJson(const drift::AudioSyncStats &st)
{
    QJsonObject o{{QStringLiteral("n"), st.n},
                  {QStringLiteral("tolerance_ms"), st.toleranceMs},
                  {QStringLiteral("hit_within_tolerance"), st.hitWithinTolerance},
                  {QStringLiteral("hit_within_100ms"), st.hitWithin100},
                  {QStringLiteral("answered_by_swell"), st.answeredBySwell},
                  {QStringLiteral("answered_by_level_peak"), st.answeredByLevelPeak}};
    if (st.hasMedianOffset)
        o.insert(QStringLiteral("median_abs_offset_ms"), st.medianAbsOffsetMs);
    if (st.hasChance) {
        o.insert(QStringLiteral("chance_within_tolerance"), st.chanceTolerance);
        o.insert(QStringLiteral("chance_within_100ms"), st.chance100);
    }
    if (st.hasAccents) {
        o.insert(QStringLiteral("accent_min_db"), st.accentMinDb);
        o.insert(QStringLiteral("accent_within_tolerance"), st.accentWithinTolerance);
        o.insert(QStringLiteral("accent_chance_within_tolerance"), st.accentChanceTolerance);
        o.insert(QStringLiteral("accent_within_100ms"), st.accentWithin100);
        o.insert(QStringLiteral("accent_chance_within_100ms"), st.accentChance100);
    }
    QJsonArray none;
    for (double t : st.noSound)
        none.append(round3(t));
    o.insert(QStringLiteral("no_sound"), none);
    return o;
}

QJsonObject syncItemJson(const drift::AudioSyncItem &it)
{
    QJsonObject o{{QStringLiteral("at"), round3(it.seconds)}, {QStringLiteral("status"), drift::syncStatusName(it.status)}};
    if (it.answered) {
        o.insert(QStringLiteral("offset_ms"), std::round(it.offsetMs * 10.0) / 10.0);
        o.insert(QStringLiteral("event_at"), round3(it.eventSeconds));
        o.insert(QStringLiteral("prominence_db"), round2(it.eventProminenceDb));
    }
    if (it.hasAccent)
        o.insert(QStringLiteral("accent_offset_ms"), std::round(it.accentOffsetMs * 10.0) / 10.0);
    return o;
}

template <typename F>
auto blockingRun(F f)
{
    using R = decltype(f());
    auto out = std::make_shared<R>();
    QEventLoop loop;
    (void)QtConcurrent::run([&loop, out, f = std::move(f)]() mutable {
        *out = f();
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();
    return *out;
}

// An error object when the audio.clap / audio.ast model cannot be used, else {}. Missing and
// failed-to-load are both addon_missing, with the install call or the loader's reason.
QJsonObject clapUnavailable(const char *tool)
{
    using namespace drift::mcp;
    if (!drift::ClapTagger::modelPresent())
        return err("addon_missing", QStringLiteral("%1 needs the audio tagging model: install_addon({id:\"audio.clap\"})")
                                        .arg(QLatin1String(tool)));
    if (!blockingRun([] { return drift::ClapTagger::instance().available(); }))
        return err("addon_missing", drift::ClapTagger::instance().lastError());
    return {};
}

QJsonObject astUnavailable(const char *tool)
{
    using namespace drift::mcp;
    if (!drift::AstClassifier::modelPresent())
        return err("addon_missing", QStringLiteral("%1 needs the speech and music model: install_addon({id:\"audio.ast\"})")
                                        .arg(QLatin1String(tool)));
    if (!blockingRun([] { return drift::AstClassifier::instance().available(); }))
        return err("addon_missing", drift::AstClassifier::instance().lastError());
    return {};
}

QJsonObject unknownTerm(const QString &term)
{
    using namespace drift::mcp;
    const QStringList closest = drift::ClapTagger::instance().closestTerms(term, 8);
    QJsonObject o = err("unknown_term", QStringLiteral("\"%1\" is not in the vocabulary (322 sound, music and ambience terms; no free text). Closest: %2")
                                            .arg(term, closest.join(QStringLiteral("; "))));
    o.insert(QStringLiteral("closest"), QJsonArray::fromStringList(closest));
    return o;
}

// The models were calibrated on ffmpeg's mono downmix, 0.707 * (L + R); the mixer's analysis mono
// is the mean, 0.5 * (L + R).
QVector<float> modelGain(const QVector<float> &mono)
{
    QVector<float> out = mono;
    for (float &v : out)
        v *= static_cast<float>(M_SQRT2);
    return out;
}

QJsonObject tagJson(const drift::ClapTag &t)
{
    QJsonObject o{{QStringLiteral("tag"), t.text}, {QStringLiteral("z"), round2(t.z)}};
    if (!t.kind.isEmpty())
        o.insert(QStringLiteral("sound"), t.kind);
    return o;
}

QJsonObject taggedEventJson(const drift::AudioEvent &e, const drift::TaggedEvent *t)
{
    QJsonObject o = eventJson(e);
    if (!t)
        return o;
    o.insert(QStringLiteral("sound"), t->kind);
    o.insert(QStringLiteral("label"), t->label);
    QJsonArray tags;
    for (const drift::ClapTag &tag : t->tags)
        tags.append(tagJson(tag));
    o.insert(QStringLiteral("tags"), tags);
    o.insert(QStringLiteral("exposed"), t->exposed);
    if (t->hasAst) {
        QJsonArray ast;
        for (const drift::AstLabel &l : t->ast)
            ast.append(QJsonObject{{QStringLiteral("label"), l.label}, {QStringLiteral("p"), round2(l.probability)}});
        o.insert(QStringLiteral("ast"), ast);
        o.insert(QStringLiteral("speech"), round2(t->speech));
    }
    if (!t->soundsLike.isEmpty()) {
        QJsonArray like;
        for (const drift::ClapTag &tag : t->soundsLike) {
            like.append(QJsonObject{{QStringLiteral("term"), tag.text},
                                    {QStringLiteral("z"), round2(tag.z)},
                                    {QStringLiteral("verdict"), drift::clapVerdict(tag.z)}});
        }
        o.insert(QStringLiteral("sounds_like"), like);
    }
    return o;
}

QJsonObject sectionJson(const drift::ClapSection &s, double offset)
{
    static const char *const names[] = {"music_genre", "music_mood", "instruments", "ambience", "voice"};
    QJsonObject o{{QStringLiteral("start"), round3(offset + s.start)},
                  {QStringLiteral("end"), round3(offset + s.end)},
                  {QStringLiteral("label"), s.label},
                  {QStringLiteral("windows"), s.windows},
                  {QStringLiteral("coherence"), round2(s.coherence)}};
    if (s.levelDb > -120.0)
        o.insert(QStringLiteral("level_lufs"), std::round(s.levelDb * 10.0) / 10.0);
    QJsonObject tags;
    for (int c = 0; c < drift::kClapSectionCategories; ++c) {
        QJsonArray rows;
        for (const drift::ClapTag &t : s.tags[c])
            rows.append(tagJson(t));
        tags.insert(QLatin1String(names[c]), rows);
    }
    o.insert(QStringLiteral("tags"), tags);
    if (s.hasAst) {
        QJsonArray top;
        for (const drift::AstLabel &l : s.ast.top)
            top.append(QJsonObject{{QStringLiteral("label"), l.label}, {QStringLiteral("p"), round2(l.probability)}});
        o.insert(QStringLiteral("speech"), round2(s.ast.speech));
        o.insert(QStringLiteral("music"), round2(s.ast.music));
        o.insert(QStringLiteral("silence"), round2(s.ast.silence));
        o.insert(QStringLiteral("ast_top"), top);
    }
    return o;
}

QJsonObject presenceJson(const drift::AstPresence &p, double offset)
{
    QJsonArray rows;
    for (const drift::AstPresenceSpan &s : p.spans) {
        if (rows.size() >= kMcpMaxPresenceRows)
            break;
        rows.append(QJsonObject{{QStringLiteral("start"), round3(offset + s.start)},
                                {QStringLiteral("end"), round3(offset + s.end)},
                                {QStringLiteral("kind"), s.kind}});
    }
    QJsonObject o{{QStringLiteral("speech_seconds"), round2(p.speechSeconds)},
                  {QStringLiteral("music_seconds"), round2(p.musicSeconds)},
                  {QStringLiteral("silence_seconds"), round2(p.silenceSeconds)},
                  {QStringLiteral("segments"), rows}};
    if (p.spans.size() > rows.size())
        o.insert(QStringLiteral("truncated"), true);
    return o;
}

std::vector<float> astInput(const QVector<float> &modelMono)
{
    return drift::AstClassifier::resample48kTo16k(modelMono.constData(), modelMono.size());
}

QJsonObject momentJson(const drift::AudioMoment &m, double offset)
{
    return {{QStringLiteral("start"), round3(offset + m.start)},
            {QStringLiteral("end"), round3(offset + m.end)},
            {QStringLiteral("z"), round2(m.z)},
            {QStringLiteral("cosine"), round3(m.cosine)},
            {QStringLiteral("verdict"), drift::clapVerdict(m.z)},
            {QStringLiteral("source"), m.event ? QStringLiteral("event") : QStringLiteral("window")}};
}

QString findSummary(const QString &term, const QList<drift::AudioMoment> &moments)
{
    if (moments.isEmpty())
        return QStringLiteral("No moments scored for \"%1\".").arg(term);
    const drift::AudioMoment &best = moments.first();
    QString text = QStringLiteral("Best match for \"%1\": %2 (z %3), %4-%5 s.")
                       .arg(term, drift::clapVerdict(best.z)).arg(double(best.z), 0, 'f', 1)
                       .arg(best.start, 0, 'f', 1).arg(best.end, 0, 'f', 1);
    if (best.z < 2.0f)
        text += QStringLiteral(" Below 2 nothing in this audio sounds like it.");
    return text;
}

} // namespace

struct McpController::ResolvedAudio
{
    drift::Project snap;
    double start = 0.0;
    double duration = 0.0;
    QString source;
    QString title;
    QString assetPath;      // asset mode on a video file: where the frames come from
    bool leadIn = false;    // the span begins where the sound does
    QList<double> cuts;     // video cut points inside the span
};

QJsonObject McpController::resolveAudio(const AudioRequest &request, double maxSeconds,
                                        ResolvedAudio *out) const
{
    using namespace drift::mcp;
    out->source = request.mode;
    if (request.mode == QLatin1String("clip")) {
        if (!m_app->isValidClipIndex(request.track, request.clip))
            return err("not_found", QStringLiteral("Unknown clip"));
        const drift::Clip &clip = m_app->m_project.tracks().at(request.track).clips.at(request.clip);
        out->snap = m_app->m_project.detachedCopy();
        drift::muteAllButClip(out->snap, audibleClipIdFor(m_app->m_project, clip));
        out->start = drift::usToSeconds(clip.timelineStart);
        out->duration = drift::usToSeconds(clip.timelineDuration);
        out->title = clip.path.isEmpty() ? QStringLiteral("Clip") : QFileInfo(clip.path).fileName();
        out->leadIn = true;
    } else if (request.mode == QLatin1String("asset")) {
        const drift::MediaAsset *asset = m_app->m_project.asset(request.assetId);
        if (!asset)
            return err("not_found", QStringLiteral("Unknown asset"));
        if (asset->path.isEmpty())
            return err("type_mismatch", QStringLiteral("Asset has no file"));
        const double total = drift::usToSeconds(asset->durationUs);
        out->start = qMax(0.0, request.start);
        out->duration = request.duration > 0.0 ? qMin(request.duration, total - out->start) : total - out->start;
        if (out->duration <= 0.0)
            return err("bad_args", QStringLiteral("Range is past the end of the asset"));
        const bool audioOnly = asset->kind == drift::MediaKind::Audio;
        drift::Clip clip;
        clip.id = QStringLiteral("audio-analysis");
        clip.type = audioOnly ? drift::ClipType::Audio : drift::ClipType::Video;
        clip.path = asset->path;
        clip.srcIn = drift::secondsToUs(out->start);
        clip.srcOut = drift::secondsToUs(out->start + out->duration);
        clip.timelineStart = 0;
        clip.timelineDuration = drift::secondsToUs(out->duration);
        out->snap.tracks().clear();
        drift::Track track;
        track.type = audioOnly ? drift::TrackType::Audio : drift::TrackType::Video;
        track.clips.append(clip);
        out->snap.tracks().append(track);
        out->title = asset->name.isEmpty() ? QFileInfo(asset->path).fileName() : asset->name;
        out->leadIn = out->start <= 0.001;
        if (asset->kind == drift::MediaKind::Video)
            out->assetPath = asset->path;
    } else {
        if (request.duration <= 0.0)
            return err("bad_args", QStringLiteral("duration required for a timeline range (or pass clip/asset)"));
        out->snap = m_app->m_project.detachedCopy();
        out->start = qMax(0.0, request.start);
        out->duration = request.duration;
        out->title = QStringLiteral("Timeline");
        out->leadIn = out->start <= 0.001;
    }
    if (out->duration <= 0.0)
        return err("bad_args", QStringLiteral("Nothing to analyse"));
    if (out->duration > maxSeconds)
        return err("bad_args", QStringLiteral("duration must be <= %1 seconds").arg(maxSeconds));
    if (request.mode != QLatin1String("asset"))
        out->cuts = videoCutTimes(m_app->m_project, out->start, out->start + out->duration);
    return {};
}

QJsonObject McpController::audioMeasure(const AudioRequest &request) const
{
    using namespace drift::mcp;
    ResolvedAudio audio;
    if (const QJsonObject failure = resolveAudio(request, kMcpMaxMeasureSeconds, &audio); !failure.isEmpty())
        return failure;
    const MixedAudio mixed = blockingMixAnalysis(audio.snap, audio.start, audio.duration, false, true);
    if (!mixed.loudness.ok)
        return err("bad_args", QStringLiteral("No audio in range"));
    QJsonObject out = loudnessJson(mixed.loudness, audio.start, request.curve);
    out.insert(QStringLiteral("source"), audio.source);
    out.insert(QStringLiteral("start"), round3(audio.start));
    out.insert(QStringLiteral("duration"), round3(audio.duration));
    if (!mixed.loudness.hasTruePeak)
        out.insert(QStringLiteral("silent"), true);
    return ok(out);
}

QJsonObject McpController::audioEvents(const AudioRequest &request) const
{
    using namespace drift::mcp;
    ResolvedAudio audio;
    if (const QJsonObject failure = resolveAudio(request, kMcpMaxAnalysisSeconds, &audio); !failure.isEmpty())
        return failure;
    const MixedAudio mixed = blockingMixAnalysis(audio.snap, audio.start, audio.duration, true, false);
    const drift::AudioEventsResult found = blockingEvents(mixed.mono, audio.start, audio.leadIn);

    QList<drift::AudioEvent> events;
    int swells = 0;
    for (const drift::AudioEvent &e : found.events) {
        if (e.prominenceDb < request.minProminence)
            continue;
        events.append(e);
        swells += e.kind == drift::AudioEvent::Kind::Swell;
    }
    const int total = events.size();
    const int limit = qBound(1, request.limit, kMcpMaxAudioEvents);
    if (events.size() > limit) {
        std::stable_sort(events.begin(), events.end(), [](const drift::AudioEvent &a, const drift::AudioEvent &b) {
            return a.prominenceDb > b.prominenceDb;
        });
        events.resize(limit);
        std::sort(events.begin(), events.end(),
                  [](const drift::AudioEvent &a, const drift::AudioEvent &b) { return a.seconds < b.seconds; });
    }
    QJsonArray rows;
    for (const drift::AudioEvent &e : std::as_const(events))
        rows.append(eventJson(e));
    return ok({{QStringLiteral("source"), audio.source},
               {QStringLiteral("start"), round3(audio.start)},
               {QStringLiteral("duration"), round3(audio.duration)},
               {QStringLiteral("n"), total},
               {QStringLiteral("swells"), swells},
               {QStringLiteral("truncated"), total > events.size()},
               {QStringLiteral("events"), rows}});
}

QJsonObject McpController::audioSync(const AudioRequest &request) const
{
    using namespace drift::mcp;
    ResolvedAudio audio;
    if (const QJsonObject failure = resolveAudio(request, kMcpMaxAnalysisSeconds, &audio); !failure.isEmpty())
        return failure;

    QList<double> cues;
    if (request.hasAt) {
        for (double t : request.at) {
            if (t >= audio.start && t <= audio.start + audio.duration)
                cues.append(t);
        }
    } else {
        cues = audio.cuts;
    }
    if (cues.isEmpty()) {
        return err("not_found", request.hasAt ? QStringLiteral("None of the at times fall inside the range")
                                              : QStringLiteral("No cuts between video clips in that range — pass at:[…] with the times to check"));
    }
    std::sort(cues.begin(), cues.end());
    const bool truncated = cues.size() > kMcpMaxSyncCues;
    if (truncated)
        cues.resize(kMcpMaxSyncCues);

    const MixedAudio mixed = blockingMixAnalysis(audio.snap, audio.start, audio.duration, true, false);
    const drift::AudioEventsResult found = blockingEvents(mixed.mono, audio.start, audio.leadIn);
    drift::AudioSyncOptions options;
    options.toleranceSeconds = qBound(5.0, request.toleranceMs, 250.0) / 1000.0;
    options.levels = &found.levels;
    const drift::AudioSyncResult sync = drift::matchSync(cues, found.events, options);

    QJsonArray items;
    for (const drift::AudioSyncItem &it : sync.items)
        items.append(syncItemJson(it));
    QJsonObject out{{QStringLiteral("source"), audio.source},
                    {QStringLiteral("start"), round3(audio.start)},
                    {QStringLiteral("duration"), round3(audio.duration)},
                    {QStringLiteral("cues"), request.hasAt ? QStringLiteral("at") : QStringLiteral("cuts")},
                    {QStringLiteral("events"), found.events.size()},
                    {QStringLiteral("stats"), syncStatsJson(sync.stats)},
                    {QStringLiteral("items"), items}};
    if (truncated)
        out.insert(QStringLiteral("truncated"), true);
    return ok(out);
}

QJsonObject McpController::audioTag(const AudioRequest &request)
{
    using namespace drift::mcp;
    if (const QJsonObject missing = clapUnavailable("audio_tag"); !missing.isEmpty())
        return missing;
    ResolvedAudio audio;
    if (const QJsonObject failure = resolveAudio(request, kMcpMaxAnalysisSeconds, &audio); !failure.isEmpty())
        return failure;
    const MixedAudio mixed = blockingMixAnalysis(audio.snap, audio.start, audio.duration, true, false);
    const drift::AudioEventsResult found = blockingEvents(mixed.mono, audio.start, audio.leadIn);
    const QVector<float> mono = modelGain(mixed.mono);

    drift::AudioTagOptions options;
    options.maxTagged = qBound(1, request.tagLimit, 96);
    options.sections = request.sections;
    options.astEvents = drift::AstClassifier::modelPresent() ? qMax(1, options.maxTagged / 20) : 0;
    options.astSections = drift::AstClassifier::modelPresent() ? 3 : 0;
    const QList<double> &cues = request.hasAt ? request.at : audio.cuts;
    for (double t : cues)
        options.near.append(t - audio.start);
    const drift::AudioTags tags = blockingRun([&]() {
        return drift::tagAudio(mono.constData(), mono.size(), audio.start, found.events, options);
    });
    if (!tags.clap)
        return err("internal", tags.clapError);

    QList<const drift::TaggedEvent *> byEvent(found.events.size(), nullptr);
    for (const drift::TaggedEvent &t : tags.events)
        byEvent[t.index] = &t;
    QJsonArray events;
    for (int i = 0; i < found.events.size(); ++i) {
        if (byEvent.at(i))
            events.append(taggedEventJson(found.events.at(i), byEvent.at(i)));
    }
    QJsonArray sections;
    QStringList labels;
    for (const drift::ClapSection &s : tags.sections) {
        sections.append(sectionJson(s, audio.start));
        labels << QStringLiteral("%1-%2 s %3").arg(audio.start + s.start, 0, 'f', 1).arg(audio.start + s.end, 0, 'f', 1).arg(s.label);
    }
    QJsonObject out{{QStringLiteral("source"), audio.source},
                    {QStringLiteral("start"), round3(audio.start)},
                    {QStringLiteral("duration"), round3(audio.duration)},
                    {QStringLiteral("models"), QJsonObject{{QStringLiteral("clap"), true}, {QStringLiteral("ast"), tags.ast}}},
                    {QStringLiteral("n_events"), found.events.size()},
                    {QStringLiteral("tagged"), events.size()},
                    {QStringLiteral("sections"), sections},
                    {QStringLiteral("events"), events},
                    {QStringLiteral("summary"), QStringLiteral("%1 section(s)%2; %3 of %4 events tagged.")
                                                    .arg(sections.size())
                                                    .arg(labels.isEmpty() ? QString() : QStringLiteral(": ") + labels.mid(0, 6).join(QStringLiteral("; ")))
                                                    .arg(events.size()).arg(found.events.size())}};
    if (!tags.ast)
        out.insert(QStringLiteral("note"), tags.astError.isEmpty()
                       ? QStringLiteral("Speech and music need the audio.ast addon: install_addon({id:\"audio.ast\"})")
                       : tags.astError);
    return ok(out);
}

QJsonObject McpController::audioFind(const AudioRequest &request)
{
    using namespace drift::mcp;
    const QString term = request.term.trimmed();
    if (term.isEmpty())
        return err("bad_args", QStringLiteral("term required (one of the vocabulary terms)"));
    if (const QJsonObject missing = clapUnavailable("audio_find"); !missing.isEmpty())
        return missing;
    drift::ClapTagger &clap = drift::ClapTagger::instance();
    const int termIndex = clap.termIndex(term);
    if (termIndex < 0)
        return unknownTerm(term);
    ResolvedAudio audio;
    if (const QJsonObject failure = resolveAudio(request, kMcpMaxAnalysisSeconds, &audio); !failure.isEmpty())
        return failure;
    const MixedAudio mixed = blockingMixAnalysis(audio.snap, audio.start, audio.duration, true, false);
    const drift::AudioEventsResult found = blockingEvents(mixed.mono, audio.start, audio.leadIn);
    const QVector<float> mono = modelGain(mixed.mono);
    const drift::MomentIndex index = blockingRun([&]() {
        return drift::indexMoments(clap, mono.constData(), mono.size(), audio.start, found.events);
    });
    if (!index.valid())
        return err("internal", clap.lastError());
    const QList<drift::AudioMoment> moments = drift::findMoments(clap, index, termIndex, qBound(1, request.top, 20));
    QJsonArray rows;
    for (const drift::AudioMoment &m : moments)
        rows.append(momentJson(m, audio.start));
    const QString canonical = clap.vocabularyTerms().at(termIndex);
    return ok({{QStringLiteral("term"), canonical},
               {QStringLiteral("category"), clap.termCategory(termIndex)},
               {QStringLiteral("source"), audio.source},
               {QStringLiteral("start"), round3(audio.start)},
               {QStringLiteral("duration"), round3(audio.duration)},
               {QStringLiteral("candidates"), static_cast<int>(index.entries.size())},
               {QStringLiteral("moments"), rows},
               {QStringLiteral("summary"), findSummary(canonical, moments)}});
}

QJsonObject McpController::audioRank(const AudioRequest &request)
{
    using namespace drift::mcp;
    const QString term = request.term.trimmed();
    if (term.isEmpty())
        return err("bad_args", QStringLiteral("term required (one of the vocabulary terms)"));
    if (const QJsonObject missing = clapUnavailable("audio_rank"); !missing.isEmpty())
        return missing;
    drift::ClapTagger &clap = drift::ClapTagger::instance();
    const int termIndex = clap.termIndex(term);
    if (termIndex < 0)
        return unknownTerm(term);

    struct Item
    {
        QString id, name, path;
        double seconds = 0.0;
    };
    QList<Item> items;
    auto add = [&](const drift::MediaAsset &a) {
        if (a.path.isEmpty() || (a.kind != drift::MediaKind::Audio && a.kind != drift::MediaKind::Video))
            return;
        items.append({a.id, a.name.isEmpty() ? QFileInfo(a.path).fileName() : a.name, a.path, drift::usToSeconds(a.durationUs)});
    };
    if (request.assetIds.isEmpty()) {
        for (const drift::MediaAsset &a : m_app->m_project.assets())
            add(a);
        std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return a.name.localeAwareCompare(b.name) < 0; });
    } else {
        for (const QString &id : request.assetIds) {
            if (const drift::MediaAsset *a = m_app->m_project.asset(id))
                add(*a);
        }
    }
    if (items.isEmpty())
        return err("not_found", QStringLiteral("No audio or video assets to rank"));
    const bool truncated = items.size() > kMcpMaxRankedAssets;
    if (truncated)
        items = items.mid(0, kMcpMaxRankedAssets);

    struct Ranked
    {
        Item item;
        bool audio = false;
        drift::ClapEmbedding embedding{};
        double peakDb = -120.0;
    };
    const QList<Ranked> ranked = blockingRun([&]() {
        QList<Ranked> out;
        for (const Item &item : items) {
            Ranked r;
            r.item = item;
            const std::vector<drift::ClapSpan> windows = drift::ClapTagger::clipSpans(
                static_cast<qint64>(item.seconds * kMcpAudioRate));
            std::vector<drift::ClapEmbedding> parts;
            float peak = 0.0f;
            for (const drift::ClapSpan &w : windows) {
                std::vector<float> pcm = drift::readMono(item.path, drift::secondsToUs(double(w.begin) / kMcpAudioRate),
                                                         drift::secondsToUs(double(w.end) / kMcpAudioRate), kMcpAudioRate);
                if (pcm.empty())
                    continue;
                for (float &v : pcm) {
                    v *= static_cast<float>(M_SQRT2);
                    peak = std::max(peak, std::abs(v));
                }
                drift::ClapEmbedding e;
                if (drift::ClapTagger::instance().embedClip(pcm.data(), static_cast<qint64>(pcm.size()), &e, 1))
                    parts.push_back(e);
            }
            if (!parts.empty()) {
                r.audio = true;
                r.embedding = drift::ClapTagger::meanOf(parts);
                r.peakDb = 20.0 * std::log10(std::max(peak, 1e-6f) / M_SQRT2);
            }
            out.append(r);
        }
        return out;
    });

    struct Row
    {
        QJsonObject json;
        float z;
        bool silent;
    };
    QList<Row> rows;
    QStringList skipped;
    for (const Ranked &r : ranked) {
        if (!r.audio) {
            skipped << r.item.name;
            continue;
        }
        const auto scores = clap.termScores(r.embedding);
        const float z = scores[static_cast<size_t>(termIndex)].z;
        const bool silent = r.peakDb < kMcpSilentDbfs;
        const QList<drift::ClapTag> like = clap.topTerms(r.embedding, 1, {QStringLiteral("quality"), QStringLiteral("production")});
        QJsonObject o{{QStringLiteral("asset"), r.item.id},
                      {QStringLiteral("name"), r.item.name},
                      {QStringLiteral("z"), round2(z)},
                      {QStringLiteral("cosine"), round3(scores[static_cast<size_t>(termIndex)].cosine)},
                      {QStringLiteral("verdict"), silent ? QStringLiteral("no match") : drift::clapVerdict(z)},
                      {QStringLiteral("near_silent"), silent}};
        if (!like.isEmpty())
            o.insert(QStringLiteral("sounds_most_like"), QStringLiteral("%1 (z %2)").arg(like.first().text).arg(double(like.first().z), 0, 'f', 1));
        rows.append({o, z, silent});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        return a.silent != b.silent ? !a.silent : a.z > b.z;
    });
    QJsonArray results;
    int strong = 0, plausible = 0, weak = 0;
    for (const Row &r : rows) {
        if (results.size() < qBound(1, request.top, 100))
            results.append(r.json);
        if (r.silent)
            continue;
        const QString verdict = r.json.value(QStringLiteral("verdict")).toString();
        strong += verdict == QLatin1String("strong");
        plausible += verdict == QLatin1String("plausible");
        weak += verdict == QLatin1String("weak");
    }
    const QString canonical = clap.vocabularyTerms().at(termIndex);
    QString summary = QStringLiteral("Ranked %1 asset(s) for \"%2\": %3 strong, %4 plausible, %5 weak.")
                          .arg(rows.size()).arg(canonical).arg(strong).arg(plausible).arg(weak);
    if (!rows.isEmpty() && !rows.first().silent)
        summary += QStringLiteral(" Best: %1 (z %2, %3).").arg(rows.first().json.value(QStringLiteral("name")).toString())
                       .arg(double(rows.first().z), 0, 'f', 1).arg(rows.first().json.value(QStringLiteral("verdict")).toString());
    QJsonObject out{{QStringLiteral("term"), canonical},
                    {QStringLiteral("ranked"), rows.size()},
                    {QStringLiteral("results"), results},
                    {QStringLiteral("summary"), summary}};
    if (!skipped.isEmpty())
        out.insert(QStringLiteral("skipped_no_audio"), QJsonArray::fromStringList(skipped));
    if (truncated)
        out.insert(QStringLiteral("truncated"), true);
    return ok(out);
}

QJsonObject McpController::audioPresence(const AudioRequest &request)
{
    using namespace drift::mcp;
    if (const QJsonObject missing = astUnavailable("audio_presence"); !missing.isEmpty())
        return missing;
    ResolvedAudio audio;
    if (const QJsonObject failure = resolveAudio(request, kMcpMaxAnalysisSeconds, &audio); !failure.isEmpty())
        return failure;
    const MixedAudio mixed = blockingMixAnalysis(audio.snap, audio.start, audio.duration, true, false);
    const QVector<float> mono = modelGain(mixed.mono);
    const drift::AstPresence presence = blockingRun([&]() {
        const std::vector<float> pcm = astInput(mono);
        return drift::astPresence(drift::AstClassifier::instance(), pcm.data(), static_cast<qint64>(pcm.size()));
    });
    if (!presence.ok)
        return err("internal", presence.error);
    QJsonObject out = presenceJson(presence, audio.start);
    out.insert(QStringLiteral("source"), audio.source);
    out.insert(QStringLiteral("start"), round3(audio.start));
    out.insert(QStringLiteral("duration"), round3(audio.duration));
    out.insert(QStringLiteral("summary"),
               QStringLiteral("Speech %1 s, music %2 s, silence %3 s of %4 s.")
                   .arg(presence.speechSeconds, 0, 'f', 1).arg(presence.musicSeconds, 0, 'f', 1)
                   .arg(presence.silenceSeconds, 0, 'f', 1).arg(audio.duration, 0, 'f', 1));
    return ok(out);
}

struct McpController::AudioSheetJob
{
    ResolvedAudio audio;
    AudioRequest request;
    QList<double> cues;
    std::shared_ptr<const drift::Project> frameProject;
};

QJsonObject McpController::prepareAudioSheet(const AudioRequest &request, std::shared_ptr<AudioSheetJob> *out)
{
    using namespace drift::mcp;
    m_app->setPlaying(false);

    auto job = std::make_shared<AudioSheetJob>();
    job->request = request;
    ResolvedAudio &audio = job->audio;
    if (const QJsonObject failure = resolveAudio(request, kMcpMaxAnalysisSeconds, &audio); !failure.isEmpty())
        return failure;

    job->cues = audio.cuts;
    if (request.hasAt) {
        job->cues.clear();
        for (double t : request.at) {
            if (t > audio.start && t < audio.start + audio.duration)
                job->cues.append(t);
        }
        std::sort(job->cues.begin(), job->cues.end());
    }
    if (request.frames && (request.mode != QLatin1String("asset") || !audio.assetPath.isEmpty()))
        job->frameProject = std::make_shared<const drift::Project>(m_app->m_project.detachedCopy());
    *out = job;
    return {};
}

QJsonObject McpController::renderAudioSheet(const AudioSheetJob &job, QImage *sheet)
{
    using namespace drift::mcp;
    const AudioRequest &request = job.request;
    const ResolvedAudio &audio = job.audio;
    const QList<double> &cues = job.cues;

    const MixedAudio mixed = mixAnalysis(audio.snap, audio.start, audio.duration, true, true);
    if (!mixed.loudness.ok)
        return err("bad_args", QStringLiteral("No audio in range"));
    const drift::AudioEventsResult found = detectEvents(mixed.mono, audio.start, audio.leadIn);
    drift::audiosheet::Input in;
    in.title = audio.title;
    in.startSeconds = audio.start;
    in.durationSeconds = audio.duration;
    in.mono = mixed.mono.constData();
    in.monoFrames = mixed.mono.size();
    in.sampleRate = kMcpAudioRate;
    in.loudness = mixed.loudness;
    in.events = found.events;
    in.cuts = cues;
    if (!cues.isEmpty()) {
        drift::AudioSyncOptions options;
        options.levels = &found.levels;
        in.sync = drift::matchSync(cues, found.events, options);
        in.hasSync = true;
    }

    drift::AudioTags tagged;
    drift::AstPresence presence;
    if (request.tags && (drift::ClapTagger::modelPresent() || drift::AstClassifier::modelPresent())) {
        const QVector<float> modelMono = modelGain(mixed.mono);
        drift::AudioTagOptions options;
        options.astEvents = 1;
        for (double c : cues)
            options.near.append(c - audio.start);
        tagged = drift::tagAudio(modelMono.constData(), modelMono.size(), audio.start, found.events, options);
        if (tagged.ast) {
            const std::vector<float> pcm = astInput(modelMono);
            presence = drift::astPresence(drift::AstClassifier::instance(), pcm.data(), static_cast<qint64>(pcm.size()));
        }
        for (const drift::ClapSection &s : tagged.sections)
            in.sections.append({audio.start + s.start, audio.start + s.end, s.label});
        for (const drift::AstPresenceSpan &s : presence.spans) {
            if (s.kind.startsWith(QLatin1String("speech")) || s.kind == QLatin1String("music"))
                in.presence.append({audio.start + s.start, audio.start + s.end, s.kind});
        }
        if (!tagged.events.isEmpty()) {
            in.labels = drift::audiosheet::defaultEventLabels(in);
            for (const drift::TaggedEvent &t : std::as_const(tagged.events)) {
                if (t.label.isEmpty())
                    continue;
                in.labels[t.index].kind = t.kind;
                in.labels[t.index].text = t.label;
            }
        }
    }

    if (audio.duration >= drift::RhythmAnalysis::kMinAnalysisSec) {
        const drift::RhythmMap beats = runBeatAnalysis(audio.snap, drift::secondsToUs(audio.start),
                                                        drift::secondsToUs(audio.duration), audio.start);
        if (beats.bpm > 0.0) {
            in.bpm = beats.bpm;
            in.beats = beats.beatTimes();
            const int per = qMax(1, beats.beatsPerBar);
            for (int i = qBound(0, beats.firstDownbeat(), qMax(0, in.beats.size() - 1)); i < in.beats.size(); i += per)
                in.downbeats.append(in.beats.at(i));
        }
    }

    // A frame just after each cut, the way the frames tool renders its tiles, plus the first
    // moment of the span.
    QList<double> frameTimes;
    if (job.frameProject) {
        const double end = audio.start + audio.duration;
        QList<double> candidates;
        if (cues.isEmpty() || cues.first() - audio.start > kMcpSheetFrameLag)
            candidates.append(audio.start);
        for (double c : std::as_const(cues))
            candidates.append(qMin(c + kMcpSheetFrameLag, end - 0.05));
        const QList<int> pick = drift::framesheet::selectUniform(candidates.size(), qMin(candidates.size(), kMcpSheetMaxFrames));
        for (int i : pick)
            frameTimes.append(candidates.at(i));
    }
    QList<drift::audiosheet::FrameAt> frames;
    if (!frameTimes.isEmpty()) {
        FrameSource src;
        src.project = job.frameProject;
        if (request.mode == QLatin1String("asset"))
            src.path = audio.assetPath;
        FrameCompositor compositor;
        compositor.setProject(src.project.get());
        const int maxH = kMcpSheetFrameHeight;
        const int maxW = src.source() ? maxH * 2
                                      : qMax(1, int(std::lround(double(maxH) * src.longEdge()
                                                                / double(qMax(1, src.project->height())))));
        for (double t : frameTimes) {
            const QImage image = src.render(compositor, t, maxW, maxH);
            if (!image.isNull())
                frames.append({t, image});
        }
    }
    in.frames = frames;

    drift::audiosheet::Options opt;
    opt.width = request.width;
    *sheet = drift::audiosheet::render(in, opt);
    if (sheet->isNull())
        return err("capture_failed", QStringLiteral("Could not render the audio sheet"));

    const drift::LoudnessReport &lo = mixed.loudness;
    int swells = 0;
    for (const drift::AudioEvent &e : found.events)
        swells += e.kind == drift::AudioEvent::Kind::Swell;
    QStringList parts;
    if (lo.hasIntegrated)
        parts << QStringLiteral("%1 LUFS").arg(lo.integratedLufs, 0, 'f', 1);
    if (lo.hasTruePeak)
        parts << QStringLiteral("TP %1 dBTP").arg(lo.truePeakDb, 0, 'f', 1);
    if (lo.hasLra)
        parts << QStringLiteral("LRA %1 LU").arg(lo.lraLu, 0, 'f', 1);
    parts << QStringLiteral("%1 events (%2 swells)").arg(found.events.size()).arg(swells);
    if (in.bpm > 0.0)
        parts << QStringLiteral("~%1 BPM").arg(in.bpm, 0, 'f', 0);
    if (!lo.gaps.isEmpty())
        parts << QStringLiteral("%1 gaps").arg(lo.gaps.size());
    if (!tagged.sections.isEmpty())
        parts << QStringLiteral("%1 sections").arg(tagged.sections.size());
    if (presence.ok)
        parts << QStringLiteral("speech %1 s, music %2 s").arg(presence.speechSeconds, 0, 'f', 0).arg(presence.musicSeconds, 0, 'f', 0);
    if (in.hasSync) {
        const drift::AudioSyncStats &st = in.sync.stats;
        parts << QStringLiteral("%1 cuts, %2% with an onset within %3 ms").arg(st.n).arg(100.0 * st.hitWithinTolerance, 0, 'f', 0).arg(st.toleranceMs, 0, 'f', 0);
    }

    QJsonObject meta = ok({
        {QStringLiteral("source"), audio.source},
        {QStringLiteral("start"), round3(audio.start)},
        {QStringLiteral("duration"), round3(audio.duration)},
        {QStringLiteral("summary"), QStringLiteral("Audio sheet %1: %2.").arg(audio.title, parts.join(QStringLiteral(", ")))},
        {QStringLiteral("events"), found.events.size()},
        {QStringLiteral("swells"), swells},
        {QStringLiteral("cuts"), cues.size()},
        {QStringLiteral("frames"), frames.size()},
    });
    const QJsonObject loud = loudnessJson(lo, audio.start, false);
    for (auto it = loud.begin(); it != loud.end(); ++it)
        meta.insert(it.key(), it.value());
    if (in.bpm > 0.0)
        meta.insert(QStringLiteral("bpm"), round2(in.bpm));
    if (request.tags) {
        QJsonObject models{{QStringLiteral("clap"), tagged.clap}, {QStringLiteral("ast"), tagged.ast}};
        meta.insert(QStringLiteral("tags"), models);
        QJsonArray missing;
        if (!drift::ClapTagger::modelPresent())
            missing.append(QStringLiteral("audio.clap"));
        if (!drift::AstClassifier::modelPresent())
            missing.append(QStringLiteral("audio.ast"));
        if (!missing.isEmpty())
            meta.insert(QStringLiteral("tags_missing"), missing);
        if (!tagged.clapError.isEmpty() || !tagged.astError.isEmpty())
            meta.insert(QStringLiteral("tags_error"), tagged.clapError.isEmpty() ? tagged.astError : tagged.clapError);
        QJsonArray sections;
        for (const drift::ClapSection &s : std::as_const(tagged.sections))
            sections.append(QJsonObject{{QStringLiteral("start"), round3(audio.start + s.start)},
                                        {QStringLiteral("end"), round3(audio.start + s.end)},
                                        {QStringLiteral("label"), s.label}});
        meta.insert(QStringLiteral("sections"), sections);
        QJsonArray taggedEvents;
        for (const drift::TaggedEvent &t : std::as_const(tagged.events)) {
            taggedEvents.append(QJsonObject{{QStringLiteral("at"), round3(found.events.at(t.index).seconds)},
                                            {QStringLiteral("sound"), t.kind},
                                            {QStringLiteral("label"), t.label}});
        }
        meta.insert(QStringLiteral("tagged_events"), taggedEvents);
        if (presence.ok) {
            meta.insert(QStringLiteral("presence"), presenceJson(presence, audio.start));
        }
    }
    if (in.hasSync) {
        meta.insert(QStringLiteral("sync"), syncStatsJson(in.sync.stats));
        QJsonObject counts;
        for (const drift::AudioSyncItem &item : std::as_const(in.sync.items)) {
            const QString name = drift::syncStatusName(item.status);
            counts.insert(name, counts.value(name).toInt() + 1);
        }
        meta.insert(QStringLiteral("sync_counts"), counts);
        QJsonArray items;
        for (const drift::AudioSyncItem &item : std::as_const(in.sync.items)) {
            if (items.size() >= kMcpMaxSyncCues)
                break;
            items.append(syncItemJson(item));
        }
        meta.insert(QStringLiteral("sync_items"), items);
    }

    return meta;
}

QJsonObject McpController::audioSheet(const AudioRequest &request)
{
    using namespace drift::mcp;
    std::shared_ptr<AudioSheetJob> job;
    if (const QJsonObject failure = prepareAudioSheet(request, &job); !failure.isEmpty())
        return failure;

    auto sheet = std::make_shared<QImage>();
    auto meta = std::make_shared<QJsonObject>();
    QEventLoop loop;
    (void)QtConcurrent::run([job, sheet, meta, &loop]() {
        *meta = renderAudioSheet(*job, sheet.get());
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();
    if (!meta->value(QStringLiteral("ok")).toBool())
        return *meta;

    if (request.toPath) {
        const QString outPath = newCapturePath(m_imageLog->sessionDir(), QStringLiteral("audiosheet"), QStringLiteral("png"));
        if (outPath.isEmpty() || !sheet->save(outPath, "PNG"))
            return err("capture_failed", QStringLiteral("Could not write PNG"));
        meta->insert(QStringLiteral("path"), outPath);
        meta->insert(QStringLiteral("w"), sheet->width());
        meta->insert(QStringLiteral("h"), sheet->height());
        return *meta;
    }
    QImage shown = *sheet;
    if (qMax(shown.width(), shown.height()) > kMcpSheetLongEdge)
        shown = shown.scaled(kMcpSheetLongEdge, kMcpSheetLongEdge, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    meta->insert(QStringLiteral("w"), shown.width());
    meta->insert(QStringLiteral("h"), shown.height());
    return imageResult(*meta, encodeJpeg(shown, kMcpSheetJpegQuality), QStringLiteral("image/jpeg"));
}

namespace {

drift::mcp::AudioSearchView audioSearchView(const QJsonObject &reply)
{
    drift::mcp::AudioSearchView view;
    view.ok = reply.value(QStringLiteral("ok")).toBool();
    view.term = reply.value(QStringLiteral("term")).toString();
    view.summary = reply.value(QStringLiteral("summary")).toString();
    view.error = reply.value(QStringLiteral("error")).toString();
    view.detail = reply.value(QStringLiteral("detail")).toString();
    for (const QJsonValue &term : reply.value(QStringLiteral("closest")).toArray())
        view.closest.append(term.toString());
    for (const QJsonValue &value : reply.value(QStringLiteral("moments")).toArray()) {
        const QJsonObject moment = value.toObject();
        view.moments.append(drift::mcp::AudioMomentView{.start = moment.value(QStringLiteral("start")).toDouble(),
                             .end = moment.value(QStringLiteral("end")).toDouble(),
                             .z = moment.value(QStringLiteral("z")).toDouble(),
                             .cosine = moment.value(QStringLiteral("cosine")).toDouble(),
                             .verdict = moment.value(QStringLiteral("verdict")).toString(),
                             .source = moment.value(QStringLiteral("source")).toString()});
    }
    return view;
}

drift::mcp::AudioSheetView audioSheetView(const QJsonObject &reply)
{
    drift::mcp::AudioSheetView view;
    view.ok = reply.value(QStringLiteral("ok")).toBool();
    view.error = reply.value(QStringLiteral("error")).toString();
    view.detail = reply.value(QStringLiteral("detail")).toString();
    view.path = reply.value(QStringLiteral("path")).toString();
    view.url = reply.value(QStringLiteral("url")).toString();
    view.w = reply.value(QStringLiteral("w")).toInt();
    view.h = reply.value(QStringLiteral("h")).toInt();
    view.start = reply.value(QStringLiteral("start")).toDouble();
    view.duration = reply.value(QStringLiteral("duration")).toDouble();
    view.hasLufs = reply.contains(QStringLiteral("lufs"));
    view.lufs = reply.value(QStringLiteral("lufs")).toDouble();
    view.hasLraLu = reply.contains(QStringLiteral("lra_lu"));
    view.lraLu = reply.value(QStringLiteral("lra_lu")).toDouble();
    view.hasTruePeak = reply.contains(QStringLiteral("true_peak_db"));
    view.truePeakDb = reply.value(QStringLiteral("true_peak_db")).toDouble();
    view.gapCount = reply.contains(QStringLiteral("gaps_total"))
                        ? reply.value(QStringLiteral("gaps_total")).toInt()
                        : reply.value(QStringLiteral("gaps")).toArray().size();
    view.clipRuns = reply.value(QStringLiteral("clipping")).toObject().value(QStringLiteral("runs")).toInt();
    view.hasEvents = reply.contains(QStringLiteral("events"));
    view.events = reply.value(QStringLiteral("events")).toInt();
    view.hasSyncCounts = reply.contains(QStringLiteral("sync_counts"));
    const QJsonObject syncCounts = reply.value(QStringLiteral("sync_counts")).toObject();
    view.syncOk = syncCounts.value(QStringLiteral("ok")).toInt();
    view.syncOff = syncCounts.value(QStringLiteral("off")).toInt();
    for (const QJsonValue &value : reply.value(QStringLiteral("sections")).toArray()) {
        const QJsonObject section = value.toObject();
        view.sections.append(drift::mcp::AudioSheetSection{.start = section.value(QStringLiteral("start")).toDouble(),
                                                            .end = section.value(QStringLiteral("end")).toDouble(),
                                                            .label = section.value(QStringLiteral("label")).toString()});
    }
    for (const QJsonValue &value : reply.value(QStringLiteral("tagged_events")).toArray()) {
        const QJsonObject event = value.toObject();
        view.taggedEvents.append(drift::mcp::AudioSheetTaggedEvent{.at = event.value(QStringLiteral("at")).toDouble(),
                                                                   .sound = event.value(QStringLiteral("sound")).toString(),
                                                                   .label = event.value(QStringLiteral("label")).toString()});
    }
    view.hasPresence = reply.contains(QStringLiteral("presence"));
    const QJsonObject presence = reply.value(QStringLiteral("presence")).toObject();
    view.presence.speechSeconds = presence.value(QStringLiteral("speech_seconds")).toDouble();
    view.presence.musicSeconds = presence.value(QStringLiteral("music_seconds")).toDouble();
    for (const QJsonValue &value : presence.value(QStringLiteral("segments")).toArray()) {
        const QJsonObject segment = value.toObject();
        view.presence.segments.append(drift::mcp::AudioSheetSegment{.start = segment.value(QStringLiteral("start")).toDouble(),
                                                                    .end = segment.value(QStringLiteral("end")).toDouble(),
                                                                    .kind = segment.value(QStringLiteral("kind")).toString()});
    }
    return view;
}

drift::mcp::AssetSoundView assetSoundView(const QJsonObject &reply)
{
    drift::mcp::AssetSoundView view;
    view.ok = reply.value(QStringLiteral("ok")).toBool();
    view.term = reply.value(QStringLiteral("term")).toString();
    view.summary = reply.value(QStringLiteral("summary")).toString();
    view.error = reply.value(QStringLiteral("error")).toString();
    view.detail = reply.value(QStringLiteral("detail")).toString();
    for (const QJsonValue &term : reply.value(QStringLiteral("closest")).toArray())
        view.closest.append(term.toString());
    for (const QJsonValue &value : reply.value(QStringLiteral("results")).toArray()) {
        const QJsonObject row = value.toObject();
        view.results.append(drift::mcp::AssetSoundRow{.asset = row.value(QStringLiteral("asset")).toString(),
                             .name = row.value(QStringLiteral("name")).toString(),
                             .z = row.value(QStringLiteral("z")).toDouble(),
                             .cosine = row.value(QStringLiteral("cosine")).toDouble(),
                             .verdict = row.value(QStringLiteral("verdict")).toString(),
                             .nearSilent = row.value(QStringLiteral("near_silent")).toBool(),
                             .soundsMostLike = row.value(QStringLiteral("sounds_most_like")).toString()});
    }
    return view;
}

} // namespace

void McpController::generateAudioSheet(const QVariantMap &options)
{
    using namespace drift::mcp;
    if (m_audioSheetBusy)
        return;
    AudioRequest request;
    request.mode = options.value(QStringLiteral("mode"), QStringLiteral("timeline")).toString();
    request.track = options.value(QStringLiteral("track"), -1).toInt();
    request.clip = options.value(QStringLiteral("clip"), -1).toInt();
    request.start = options.value(QStringLiteral("start")).toDouble();
    request.duration = options.value(QStringLiteral("duration")).toDouble();
    request.width = options.value(QStringLiteral("width"), request.width).toInt();
    request.frames = options.value(QStringLiteral("frames"), true).toBool();
    request.tags = options.value(QStringLiteral("tags"), true).toBool();

    std::shared_ptr<AudioSheetJob> job;
    if (const QJsonObject failure = prepareAudioSheet(request, &job); !failure.isEmpty()) {
        m_audioSheetResult = audioSheetView(failure);
        emit audioSheetChanged();
        return;
    }
    m_audioSheetBusy = true;
    emit audioSheetChanged();

    auto sheet = std::make_shared<QImage>();
    auto *watcher = new QFutureWatcher<QJsonObject>(this);
    connect(watcher, &QFutureWatcher<QJsonObject>::finished, this, [this, watcher, sheet]() {
        QJsonObject meta = watcher->result();
        watcher->deleteLater();
        if (meta.value(QStringLiteral("ok")).toBool()) {
            const QString dir = m_imageLog->sessionDir();
            const QString path = dir.isEmpty() ? QString()
                                               : QDir(dir).filePath(QStringLiteral("audio-sheet-%1.png").arg(++m_audioSheetSeq));
            if (path.isEmpty() || !sheet->save(path, "PNG")) {
                meta = err("capture_failed", QStringLiteral("Could not write PNG"));
            } else {
                if (!m_audioSheetPath.isEmpty())
                    QFile::remove(m_audioSheetPath);
                m_audioSheetPath = path;
                meta.insert(QStringLiteral("path"), path);
                meta.insert(QStringLiteral("url"), QUrl::fromLocalFile(path).toString());
                meta.insert(QStringLiteral("w"), sheet->width());
                meta.insert(QStringLiteral("h"), sheet->height());
            }
        }
        meta.remove(QStringLiteral("sync_items"));
        m_audioSheetResult = audioSheetView(meta);
        m_audioSheetBusy = false;
        emit audioSheetChanged();
    });
    watcher->setFuture(QtConcurrent::run([job, sheet]() { return renderAudioSheet(*job, sheet.get()); }));
}

struct McpController::AudioSearchIndex
{
    drift::MomentIndex moments;
};

QStringList McpController::audioVocabulary() const
{
    return drift::ClapTagger::modelPresent() ? drift::ClapTagger::instance().vocabularyTerms() : QStringList();
}

void McpController::searchAudioSheet(const QVariantMap &options)
{
    using namespace drift::mcp;
    if (m_audioSearchBusy)
        return;
    auto finish = [this](const QJsonObject &result) {
        m_audioSearchResult = audioSearchView(result);
        m_audioSearchBusy = false;
        emit audioSearchChanged();
    };
    AudioRequest request;
    request.mode = options.value(QStringLiteral("mode"), QStringLiteral("timeline")).toString();
    request.track = options.value(QStringLiteral("track"), -1).toInt();
    request.clip = options.value(QStringLiteral("clip"), -1).toInt();
    request.start = options.value(QStringLiteral("start")).toDouble();
    request.duration = options.value(QStringLiteral("duration")).toDouble();
    const QString term = options.value(QStringLiteral("term")).toString().trimmed();

    m_audioSearchBusy = true;
    emit audioSearchChanged();
    if (!drift::ClapTagger::modelPresent())
        return finish(err("addon_missing", QStringLiteral("Install the audio tagging add-on to search by sound")));
    const int termIndex = drift::ClapTagger::instance().termIndex(term);
    if (termIndex < 0)
        return finish(term.isEmpty() ? err("bad_args", QStringLiteral("Type a sound to look for")) : unknownTerm(term));
    auto audio = std::make_shared<ResolvedAudio>();
    if (const QJsonObject failure = resolveAudio(request, kMcpMaxAnalysisSeconds, audio.get()); !failure.isEmpty())
        return finish(failure);

    const QString key = QStringLiteral("%1|%2|%3|%4|%5|%6|%7")
                            .arg(request.mode).arg(request.track).arg(request.clip).arg(request.assetId)
                            .arg(audio->start).arg(audio->duration).arg(m_editRevision);
    const std::shared_ptr<AudioSearchIndex> cached = key == m_audioSearchKey ? m_audioSearchIndex : nullptr;

    struct Outcome
    {
        QJsonObject result;
        std::shared_ptr<AudioSearchIndex> index;
    };
    auto *watcher = new QFutureWatcher<Outcome>(this);
    connect(watcher, &QFutureWatcher<Outcome>::finished, this, [this, watcher, key, finish]() {
        const Outcome outcome = watcher->result();
        watcher->deleteLater();
        if (outcome.index) {
            m_audioSearchIndex = outcome.index;
            m_audioSearchKey = key;
        }
        finish(outcome.result);
    });
    watcher->setFuture(QtConcurrent::run([audio, cached, termIndex]() -> Outcome {
        drift::ClapTagger &clap = drift::ClapTagger::instance();
        if (!clap.available())
            return {err("addon_missing", clap.lastError()), nullptr};
        std::shared_ptr<AudioSearchIndex> index = cached;
        if (!index) {
            const MixedAudio mixed = mixAnalysis(audio->snap, audio->start, audio->duration, true, false);
            const drift::AudioEventsResult found = detectEvents(mixed.mono, audio->start, audio->leadIn);
            const QVector<float> mono = modelGain(mixed.mono);
            index = std::make_shared<AudioSearchIndex>();
            index->moments = drift::indexMoments(clap, mono.constData(), mono.size(), audio->start, found.events);
            if (!index->moments.valid())
                return {err("internal", clap.lastError()), nullptr};
        }
        const QList<drift::AudioMoment> moments = drift::findMoments(clap, index->moments, termIndex, 8);
        QJsonArray rows;
        for (const drift::AudioMoment &m : moments)
            rows.append(momentJson(m, audio->start));
        const QString canonical = clap.vocabularyTerms().at(termIndex);
        return {ok({{QStringLiteral("term"), canonical},
                    {QStringLiteral("moments"), rows},
                    {QStringLiteral("summary"), findSummary(canonical, moments)}}),
                index};
    }));
}

void McpController::searchAssetsBySound(const QString &term)
{
    if (m_assetSoundBusy)
        return;
    m_assetSoundBusy = true;
    emit assetSoundChanged();
    QTimer::singleShot(0, this, [this, term]() {
        AudioRequest request;
        request.term = term;
        request.top = 100;
        m_assetSoundResult = assetSoundView(audioRank(request));
        m_assetSoundBusy = false;
        emit assetSoundChanged();
    });
}

QJsonObject McpController::normalizeVolume(int trackIndex, int clipIndex, double targetLufs)
{
    using namespace drift::mcp;
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return err("not_found", QStringLiteral("Unknown clip"));
    const QJsonObject measured = analyzeLoudness(trackIndex, clipIndex, 0, 0);
    if (!measured.value(QStringLiteral("ok")).toBool())
        return measured;
    return applyNormalizeGain(trackIndex, clipIndex,
                              measured.value(QStringLiteral("lufs")).toDouble(),
                              measured.value(QStringLiteral("true_peak_db")).toDouble(),
                              targetLufs);
}

QJsonObject McpController::applyNormalizeGain(int trackIndex, int clipIndex, double lufs,
                                              double peakDb, double targetLufs)
{
    const double deltaDb = targetLufs - lufs;
    // The measurement was taken through the clip's current volume, so the correction is relative
    // to it. Writing the gain as an absolute value discards whatever level the clip was already
    // set to, which also made calling the op twice give two different answers.
    const drift::Clip &target = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const double currentVolume =
        m_app->propertyValueAt(trackIndex, clipIndex, QStringLiteral("volume"),
                        drift::usToSeconds(target.timelineStart), 1.0);
    const double gain = currentVolume * qPow(10.0, deltaDb / 20.0);
    const QJsonObject set = setClipVolume(trackIndex, clipIndex, gain, false, 0);
    QJsonObject out = set;
    out.insert(QStringLiteral("measured_lufs"), lufs);
    out.insert(QStringLiteral("target_lufs"), targetLufs);
    // Hitting a loudness target can still put the peaks over the top; say so rather than leaving
    // the caller to discover it in the render.
    const double projectedPeakDb = peakDb + deltaDb;
    if (projectedPeakDb > -1.0) {
        out.insert(QStringLiteral("clipping"), true);
        out.insert(QStringLiteral("projected_true_peak_db"), projectedPeakDb);
    }
    return out;
}

QJsonObject McpController::duckUnder(int musicTrack, int musicClip, int overTrack,
                                        const QStringList &overClips,
                                        const drift::DuckSettings &settings, double sensitivity,
                                        const QString &method)
{
    using namespace drift::mcp;
    if (!m_app->isValidClipIndex(musicTrack, musicClip))
        return err("not_found", QStringLiteral("Unknown music clip"));
    if (overClips.isEmpty() && (overTrack < 0 || overTrack >= m_app->m_project.tracks().size()))
        return err("bad_args", QStringLiteral("over_track or over_clips required"));

    AudioAlignController::DuckRequest request;
    request.overTrack = overTrack;
    request.overClips = overClips;
    request.settings = settings;
    request.sensitivity = qBound(0.0, sensitivity, 1.0);
    request.detect = method == QLatin1String("energy") ? QStringLiteral("level")
                     : method == QLatin1String("vad")  ? QStringLiteral("voice")
                                                       : QStringLiteral("auto");
    const AudioAlignController::DuckJob job =
        AudioAlignController::makeDuckJob(m_app->m_project, musicTrack, musicClip, request);
    if (!job.error.isEmpty())
        return err("bad_args", job.error);

    auto detection = std::make_shared<AudioAlignController::DuckDetection>();
    {
        QEventLoop loop;
        (void)QtConcurrent::run([&job, detection, &loop]() {
            *detection = AudioAlignController::detectDuckSpeech(job, {});
            QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
        });
        loop.exec();
    }
    if (!detection->ok)
        return err("failed", detection->error);

    beginBatch();
    drift::Clip &music = m_app->m_project.tracks()[musicTrack].clips[musicClip];
    // Replaces what a previous pass wrote: keys are addressed by exact microsecond, so a re-run
    // with any changed argument would otherwise interleave a fresh set beside the old one.
    const int keys =
        drift::applyDuckEnvelope(music, detection->dips, job.owned, settings, 1.0);
    endBatch(QStringLiteral("Duck under speech"), keys > 0 || batchChangedProject());

    // The rest level is per dip, so report the first one and say when they differ rather than
    // implying the whole clip was held at one level.
    const double gain = qPow(10.0, qMin(0.0, settings.reduceDb) / 20.0);
    const drift::Clip &written = m_app->m_project.tracks().at(musicTrack).clips.at(musicClip);
    const double clipStart = drift::usToSeconds(written.timelineStart);
    const double clipEnd = drift::usToSeconds(written.timelineEnd());
    QList<double> restLevels;
    for (const drift::DuckSpan &dip : std::as_const(detection->dips)) {
        const double mid = (qMax(dip.start, clipStart) + qMin(dip.end, clipEnd)) / 2.0;
        if (dip.end <= clipStart || dip.start >= clipEnd)
            continue;
        const double ducked =
            written.volume.evaluateAt(drift::secondsToUs(mid) - written.timelineStart);
        restLevels.append(gain > 0.0 ? ducked / gain : 1.0);
    }
    const double firstRest = restLevels.isEmpty() ? 1.0 : restLevels.first();
    bool restVaries = false;
    for (const double level : restLevels)
        restVaries = restVaries || qAbs(level - firstRest) > 1e-6;
    QJsonObject reply{{QStringLiteral("keys"), keys},
                      {QStringLiteral("speech"), int(detection->dips.size())},
                      {QStringLiteral("rest"), round3(firstRest)},
                      {QStringLiteral("ducked"), round3(firstRest * gain)},
                      {QStringLiteral("method"), detection->method}};
    if (restVaries)
        reply.insert(QStringLiteral("rest_varies"), true);
    return ok(reply);
}

QJsonObject McpController::assistEqualizer(int trackIndex, int clipIndex, int effectIndex, drift::EqHelp help)
{
    using namespace drift::mcp;
    EqualizerController *equalizer = m_app->equalizer();
    const std::optional<EqualizerController::Request> prepared =
        equalizer->prepare(help, trackIndex, clipIndex, effectIndex);
    if (!prepared)
        return err("not_found", QStringLiteral("audio effect %1 is not an equalizer: add utility.eq first").arg(effectIndex));

    const auto request = std::make_shared<EqualizerController::Request>(*prepared);
    const auto spectrum = std::make_shared<drift::LongTermSpectrum>();
    {
        QEventLoop loop;
        (void)QtConcurrent::run([request, spectrum, &loop]() {
            *spectrum = drift::measureClipSpectrum(request->snapshot, request->sourceId, request->startUs,
                                                   request->durationUs);
            QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
        });
        loop.exec();
    }
    if (!equalizer->apply(*request, *spectrum))
        return err("not_found", QStringLiteral("the equalizer was removed while the clip was being measured"));

    QJsonArray bands;
    for (const drift::EqMove &move : equalizer->lastMoves()) {
        const drift::EqBandSpec &spec = drift::kEqBands[move.band];
        bands.append(QJsonObject{{QStringLiteral("key"), QLatin1String(spec.gainKey)},
                                 {QStringLiteral("gain"), move.gainDb},
                                 {QStringLiteral("freq"), move.freq},
                                 {QStringLiteral("q"), move.q}});
    }
    return ok({{QStringLiteral("measured"), !spectrum->isEmpty()},
               {QStringLiteral("bands"), bands},
               {QStringLiteral("message"), equalizer->lastMessage()}});
}

QJsonObject McpController::listFaceTrack(int trackIndex, int clipIndex) const
{
    using namespace drift::mcp;
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return err("not_found", QStringLiteral("Unknown clip"));
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    if (clip.faceTrackPath.isEmpty())
        return err("not_found", QStringLiteral("No face track — call detect_faces first"));
    const std::shared_ptr<const drift::FaceTrack> track = drift::loadFaceTrackCached(clip.faceTrackPath);
    if (!track || track->isEmpty())
        return err("not_found", QStringLiteral("Face track file is missing or empty"));

    const int total = track->frames.size();
    const int cap = 200;
    const int step = qMax(1, (total + cap - 1) / cap);
    QJsonArray frames;
    for (int i = 0; i < total; i += step) {
        const drift::TimeUs relUs = track->fps > 0
                                        ? drift::TimeUs(i * drift::kUsPerSecond / track->fps)
                                        : 0;
        QJsonArray faces;
        for (const drift::FaceAnchors &face : track->frames.at(i).faces) {
            faces.append(QJsonObject{
                {QStringLiteral("cx"), face.faceCenter.x()},
                {QStringLiteral("cy"), face.faceCenter.y()},
                {QStringLiteral("rx"), face.faceRx},
                {QStringLiteral("ry"), face.faceRy},
                {QStringLiteral("valid"), face.valid},
            });
        }
        frames.append(QJsonObject{{QStringLiteral("t"), drift::usToSeconds(relUs)},
                                  {QStringLiteral("faces"), faces}});
    }
    return ok({{QStringLiteral("fps"), track->fps},
               {QStringLiteral("n"), total},
               {QStringLiteral("frames"), frames},
               {QStringLiteral("truncated"), step > 1}});
}

QJsonObject McpController::listAddons() const
{
    using namespace drift::mcp;
    QJsonArray addons;
    QSet<QString> seen;
    if (m_app->m_addonManager) {
        for (const AddonRow &row : m_app->m_addonManager->catalog()) {
            const QString id = row.id;
            if (id.isEmpty())
                continue;
            seen.insert(id);
            const QString state = row.state;
            QJsonArray requiredIds;
            for (const AddonRequirement &requirement : row.requirements) {
                if (!requirement.id.isEmpty())
                    requiredIds.append(requirement.id);
            }
            QJsonObject addon{
                {QStringLiteral("id"), id},
                {QStringLiteral("name"), row.name},
                {QStringLiteral("kind"), row.kind},
                {QStringLiteral("version"), row.version},
                {QStringLiteral("state"), state},
                {QStringLiteral("installed"),
                 state == QLatin1String("installed") || state == QLatin1String("update-available")},
                {QStringLiteral("categories"), QJsonArray::fromStringList(row.categories)},
                {QStringLiteral("tagline"), row.tagline},
                {QStringLiteral("requires"), requiredIds},
            };
            if (row.system)
                addon.insert(QStringLiteral("system"), true);
            addons.append(addon);
        }
    }
    for (const drift::addon::InstalledAddon &inst : drift::addon::installedAddons()) {
        if (seen.contains(inst.id))
            continue;
        QJsonObject addon{
            {QStringLiteral("id"), inst.id},
            {QStringLiteral("name"), inst.name},
            {QStringLiteral("version"), inst.version},
            {QStringLiteral("state"), QStringLiteral("installed")},
            {QStringLiteral("installed"), true},
        };
        if (inst.system)
            addon.insert(QStringLiteral("system"), true);
        addons.append(addon);
    }
    return ok({{QStringLiteral("addons"), addons}});
}

QJsonObject McpController::addonPlanReply(const AddonPlan &plan)
{
    QJsonArray added;
    for (const AddonPlanAdded &a : plan.added) {
        added.append(QJsonObject{{QStringLiteral("id"), a.id},
                                 {QStringLiteral("name"), a.name},
                                 {QStringLiteral("reason"), a.reason},
                                 {QStringLiteral("forName"), a.forName}});
    }
    QJsonArray missing;
    for (const AddonPlanMissing &m : plan.missing) {
        missing.append(QJsonObject{{QStringLiteral("forId"), m.forId},
                                   {QStringLiteral("requirement"), m.requirement}});
    }
    return {{QStringLiteral("started"), !plan.ids.isEmpty()},
            {QStringLiteral("ids"), QJsonArray::fromStringList(plan.ids)},
            {QStringLiteral("added"), added},
            {QStringLiteral("missing"), missing},
            {QStringLiteral("downloadSize"), plan.downloadSize}};
}

QJsonObject McpController::installAddons(const QStringList &ids)
{
    using namespace drift::mcp;
    if (!m_app->m_addonManager)
        return err("bad_args", QStringLiteral("Addon manager is only available in the running editor"));
    QStringList cleaned;
    for (const QString &id : ids) {
        if (!id.trimmed().isEmpty())
            cleaned.append(id.trimmed());
    }
    if (cleaned.isEmpty())
        return err("bad_args", QStringLiteral("ids required"));
    const AddonPlan plan = m_app->m_addonManager->planInstall(cleaned);
    m_app->m_addonManager->installMany(cleaned);
    return ok(addonPlanReply(plan));
}

QJsonObject McpController::installAddon(const QString &id)
{
    using namespace drift::mcp;
    if (id.trimmed().isEmpty())
        return err("bad_args", QStringLiteral("id required"));
    QJsonObject reply = installAddons({id});
    if (!reply.contains(QStringLiteral("error")))
        reply.insert(QStringLiteral("id"), id);
    return reply;
}

QJsonObject McpController::addonDetails(const QString &id)
{
    using namespace drift::mcp;
    if (!m_app->m_addonManager)
        return err("bad_args", QStringLiteral("Addon manager is only available in the running editor"));
    const AddonRow row = m_app->m_addonManager->entry(id);
    if (row.id.isEmpty())
        return err("not_found", QStringLiteral("No add-on with id %1").arg(id));
    QJsonObject out = drift::json::toObject(row);
    // Only add-ons installed from a file or the custom folder carry `custom`.
    if (!row.fromFile)
        out.remove(QStringLiteral("custom"));
    return ok(out);
}

QJsonObject McpController::cancelAddonInstall(const QString &id)
{
    using namespace drift::mcp;
    if (!m_app->m_addonManager)
        return err("bad_args", QStringLiteral("Addon manager is only available in the running editor"));
    m_app->m_addonManager->cancel(id);
    return ok({{QStringLiteral("cancelled"), true}, {QStringLiteral("id"), id}});
}

QJsonObject McpController::setAcceleration(const QString &variant)
{
    using namespace drift::mcp;
    if (!m_app->m_addonManager)
        return err("bad_args", QStringLiteral("Addon manager is only available in the running editor"));
    if (variant.trimmed().isEmpty())
        return err("bad_args", QStringLiteral("variant required"));
    m_app->m_addonManager->setAcceleration(variant);
    return ok({{QStringLiteral("variant"), m_app->m_addonManager->acceleration()}});
}

// ---------------------------------------------------------------------------------------------
// Transcripts

namespace {

QString speakerLabel(const drift::Transcript &t, int speaker)
{
    if (speaker < 0)
        return {};
    if (speaker < t.speakers.size() && !t.speakers.at(speaker).id.isEmpty())
        return t.speakers.at(speaker).id;
    return QStringLiteral("S%1").arg(speaker + 1);
}

QString clockLabel(double seconds)
{
    return QString::number(seconds, 'f', 2);
}

} // namespace

void McpController::storeTranscript(const QString &assetId, std::shared_ptr<drift::Transcript> transcript)
{
    const drift::MediaAsset *asset = m_app->m_project.asset(assetId);
    if (!asset || !transcript)
        return;
    if (!transcript->source.isEmpty() && !transcript->source.matches(asset->path))
        return;
    m_app->m_project.setTranscript(assetId, std::move(transcript));
    bumpEditRevision();
    m_app->projectFile()->setDirty(true);
}

QJsonObject McpController::transcribe(const QStringList &assetIds, const drift::mcp::TranscribeArgs &args)
{
    using namespace drift::mcp;
    if (assetIds.isEmpty())
        return err("bad_args", QStringLiteral("asset, clip or clips required"));
    const TranscribeEngine engine = args.engine.value_or(TranscribeEngine::local);
    const bool force = args.force.value_or(false);

    drift::LocalTranscribeOptions local;
    local.language = args.language.value_or(QString()).trimmed().toLower();
    local.align = args.align.value_or(true);
    local.diarize = args.diarize.value_or(false);
    local.numSpeakers = args.num_speakers.value_or(-1);

    QJsonArray started;
    QJsonArray cached;
    const QPointer<McpController> self(this);
    for (const QString &assetId : assetIds) {
        const drift::MediaAsset *asset = m_app->m_project.asset(assetId);
        if (!asset)
            return err("not_found", QStringLiteral("Unknown asset %1").arg(assetId));
        if (asset->path.isEmpty() || !asset->sequenceId.isEmpty()
            || (asset->kind != drift::MediaKind::Audio && asset->kind != drift::MediaKind::Video)
            || (asset->hasAudioKnown && !asset->hasAudio))
            return err("type_mismatch", QStringLiteral("%1 has no audio to transcribe").arg(asset->name));
        const drift::TranscriptPtr existing = m_app->m_project.transcript(assetId);
        if (!force && existing && existing->source.matches(asset->path)) {
            cached.append(assetId);
            continue;
        }
        if (m_app->m_jobs->hasActive(QStringLiteral("transcribe"), assetId))
            return err("busy", QStringLiteral("%1 is already being transcribed").arg(asset->name));
        if (engine == TranscribeEngine::local && !drift::WhisperTranscriber::modelPresent())
            return err("addon_missing", QStringLiteral("Local transcription needs the whisper-model addon: "
                                                       "list_addons, then install_addon."));

        const QString path = asset->path;
        const drift::SourceFingerprint fingerprint = drift::SourceFingerprint::of(path);
        auto holder = std::make_shared<std::shared_ptr<drift::Transcript>>();
        if (engine == TranscribeEngine::elevenlabs) {
            const QJsonObject unavailable = cloudUnavailable(QString::fromLatin1(CloudProviders::kElevenLabs));
            if (!unavailable.isEmpty())
                return unavailable;
            const QString key = m_app->m_cloud->apiKey(QString::fromLatin1(CloudProviders::kElevenLabs));
            const QString model = m_app->m_cloud->setting(QString::fromLatin1(CloudProviders::kElevenLabs), QStringLiteral("stt_model"));
            const QStringList keyterms = args.keyterms ? QStringList(args.keyterms->begin(), args.keyterms->end()) : QStringList();
            const QString id = m_app->m_jobs->start(
                QStringLiteral("transcribe"), assetId, JobRegistry::Lane::Network,
                [path, key, model, local, keyterms, fingerprint, holder](JobContext &ctx) {
                    bool cancelled = false;
                    const std::vector<float> pcm = drift::readMono16k(
                        path, 0, -1,
                        [&ctx](double f) {
                            ctx.progress(0.1 * f, QStringLiteral("Reading audio…"));
                            return !ctx.cancelled();
                        },
                        &cancelled);
                    if (cancelled)
                        return;
                    if (pcm.empty())
                        return ctx.fail(QStringLiteral("no_audio"), QStringLiteral("No audio decoded"));
                    const auto flacResult = drift::writeTempFlac16k(pcm);
                    if (!flacResult)
                        return ctx.fail(QStringLiteral("internal"), flacResult.error());
                    const QString flac = *flacResult;
                    ctx.progress(0.15, QStringLiteral("Uploading to ElevenLabs…"));
                    drift::cloud::CloudError cloudError;
                    auto transcript = drift::cloud::elevenlabs::speechToText(
                        key, model, flac, local.language, local.diarize, local.numSpeakers, keyterms,
                        [&ctx] { return ctx.cancelled(); },
                        [&ctx](double f) {
                            ctx.progress(0.15 + 0.5 * f, f < 1.0 ? QStringLiteral("Uploading to ElevenLabs…")
                                                                 : QStringLiteral("ElevenLabs is transcribing…"));
                        },
                        &cloudError);
                    QFile::remove(flac);
                    if (cloudError.isError())
                        return ctx.fail(cloudError.code, cloudError.message);
                    transcript->source = fingerprint;
                    *holder = transcript;
                    ctx.succeed({{QStringLiteral("words"), transcript->speechTokenCount()},
                                 {QStringLiteral("engine"), transcript->engine},
                                 {QStringLiteral("language"), transcript->language},
                                 {QStringLiteral("aligned"), true},
                                 {QStringLiteral("diarized"), transcript->diarized}});
                },
                [self, assetId, holder](const QJsonObject &job) {
                    if (!self)
                        return QJsonObject{};
                    if (job.value(QStringLiteral("ok")).toBool())
                        self->storeTranscript(assetId, *holder);
                    return QJsonObject{};
                });
            started.append(QJsonObject{{QStringLiteral("asset"), assetId}, {QStringLiteral("job_id"), id}});
            continue;
        }
        const QString id = m_app->m_jobs->start(
            QStringLiteral("transcribe"), assetId, JobRegistry::Lane::Model,
            [path, local, fingerprint, holder](JobContext &ctx) {
                bool cancelled = false;
                const std::vector<float> pcm = drift::readMono16k(
                    path, 0, -1,
                    [&ctx](double f) {
                        ctx.progress(0.05 * f, QStringLiteral("Reading audio…"));
                        return !ctx.cancelled();
                    },
                    &cancelled);
                if (cancelled)
                    return;
                if (pcm.empty())
                    return ctx.fail(QStringLiteral("no_audio"), QStringLiteral("No audio decoded"));
                const drift::LocalTranscribeResult r = drift::transcribeLocal(
                    pcm, 0, local, [&ctx](double f, const QString &status) {
                        ctx.progress(0.05 + 0.95 * f, status);
                        return !ctx.cancelled();
                    });
                if (r.cancelled)
                    return;
                if (!r.transcript)
                    return ctx.fail(QStringLiteral("model_error"), r.error);
                r.transcript->source = fingerprint;
                *holder = r.transcript;
                ctx.succeed({{QStringLiteral("words"), r.transcript->speechTokenCount()},
                             {QStringLiteral("engine"), r.transcript->engine},
                             {QStringLiteral("language"), r.transcript->language},
                             {QStringLiteral("aligned"), r.transcript->wordTimingsAligned}});
            },
            [self, assetId, holder](const QJsonObject &job) {
                if (!self)
                    return QJsonObject{};
                if (job.value(QStringLiteral("ok")).toBool())
                    self->storeTranscript(assetId, *holder);
                return QJsonObject{};
            });
        started.append(QJsonObject{{QStringLiteral("asset"), assetId}, {QStringLiteral("job_id"), id}});
    }
    return ok({{QStringLiteral("jobs"), started},
               {QStringLiteral("cached"), cached},
               {QStringLiteral("hint"), started.isEmpty()
                                            ? QStringLiteral("All cached; read with get_transcript.")
                                            : QStringLiteral("Poll get_job({id}) until active is false, "
                                                             "then get_transcript.")}});
}

QJsonObject McpController::getTranscript(const QString &assetId, int trackIndex, int clipIndex,
                                            double startSeconds, double endSeconds,
                                            const drift::mcp::GetTranscriptArgs &args) const
{
    using namespace drift::mcp;
    const TranscriptView view = args.view.value_or(TranscriptView::phrases);
    const double breakOnSilence = args.break_on_silence.value_or(0.7);
    const int maxWords = args.max_words.value_or(0);
    const int offset = qMax(0, args.offset.value_or(0));
    const int limit = qBound(1, args.limit.value_or(view == TranscriptView::words ? 400 : 200), 2000);
    const QList<TranscriptInclude> include = args.include.value_or(QList<TranscriptInclude>());
    const bool withFillers = include.contains(TranscriptInclude::fillers);
    const bool withEvents = include.contains(TranscriptInclude::events);

    // A transcript to read, and the word index each of its entries came from. Asset mode reads
    // the asset's own transcript in source time; clip and range modes rebuild it on the timeline.
    drift::Transcript viewT;
    QList<int> sourceIndex;
    QList<QString> sourceAsset;
    QString mode;
    drift::TranscriptPtr primary;

    auto collect = [&](drift::TimeUs viewStart, drift::TimeUs viewEnd, const QString &onlyClipId) {
        for (const drift::TimelineWord &tw : drift::transcriptWordsOnTimeline(m_app->m_project, viewStart, viewEnd, onlyClipId)) {
            if (!primary)
                primary = m_app->m_project.transcript(tw.assetId);
            viewT.words.append(tw.word);
            sourceIndex.append(tw.index);
            sourceAsset.append(tw.assetId);
        }
    };

    if (!assetId.isEmpty()) {
        primary = m_app->m_project.transcript(assetId);
        if (!primary)
            return err("not_found", QStringLiteral("No transcript for this asset; run transcribe first"));
        mode = QStringLiteral("source");
        viewT = *primary;
        for (int i = 0; i < primary->words.size(); ++i) {
            sourceIndex.append(i);
            sourceAsset.append(assetId);
        }
    } else if (trackIndex >= 0 && clipIndex >= 0) {
        if (!m_app->isValidClipIndex(trackIndex, clipIndex))
            return err("not_found", QStringLiteral("Unknown clip"));
        const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
        primary = m_app->m_project.transcript(clip.assetId);
        if (!primary)
            return err("not_found", QStringLiteral("No transcript for this clip's media; run transcribe first"));
        mode = QStringLiteral("timeline");
        collect(clip.timelineStart, clip.timelineEnd(), clip.id);
    } else {
        if (endSeconds <= startSeconds)
            return err("bad_args", QStringLiteral("asset, clip, or start+end required"));
        mode = QStringLiteral("timeline");
        collect(drift::secondsToUs(startSeconds), drift::secondsToUs(endSeconds), {});
        if (!primary)
            return err("not_found", QStringLiteral("No transcribed media in that range"));
    }
    if (mode == QLatin1String("timeline"))
        viewT.speakers = primary->speakers;

    const drift::MediaAsset *primaryAsset = nullptr;
    for (auto it = m_app->m_project.assets().cbegin(); it != m_app->m_project.assets().cend(); ++it) {
        if (m_app->m_project.transcript(it.key()) == primary)
            primaryAsset = &it.value();
    }
    QJsonArray speakers;
    for (int sp = 0; sp < primary->speakers.size(); ++sp)
        speakers.append(QJsonObject{{QStringLiteral("id"), speakerLabel(*primary, sp)},
                                    {QStringLiteral("label"), primary->speakers.at(sp).label}});
    QJsonObject meta{
        {QStringLiteral("time"), mode},
        {QStringLiteral("engine"), primary->engine},
        {QStringLiteral("language"), primary->language},
        {QStringLiteral("aligned"), primary->wordTimingsAligned},
        {QStringLiteral("diarized"), primary->diarized},
        {QStringLiteral("stale"), primaryAsset ? !primary->source.matches(primaryAsset->path) : false},
        {QStringLiteral("speakers"), speakers},
    };

    const bool multiAsset = QSet<QString>(sourceAsset.cbegin(), sourceAsset.cend()).size() > 1;
    if (view == TranscriptView::words) {
        QJsonArray words;
        int total = 0;
        for (int i = 0; i < viewT.words.size(); ++i) {
            const drift::TranscriptWord &w = viewT.words.at(i);
            if (w.type == drift::TranscriptTokenType::Spacing)
                continue;
            if ((w.type == drift::TranscriptTokenType::Filler && !withFillers && !include.isEmpty())
                || (w.type == drift::TranscriptTokenType::AudioEvent && !withEvents && !include.isEmpty()))
                continue;
            if (total++ < offset || words.size() >= limit)
                continue;
            QJsonObject o{{QStringLiteral("i"), sourceIndex.at(i)},
                          {QStringLiteral("start"), drift::usToSeconds(w.startUs)},
                          {QStringLiteral("end"), drift::usToSeconds(w.endUs)},
                          {QStringLiteral("text"), w.text}};
            if (w.type != drift::TranscriptTokenType::Word)
                o.insert(QStringLiteral("type"), drift::transcriptTokenTypeToString(w.type));
            if (w.speaker >= 0)
                o.insert(QStringLiteral("speaker"), speakerLabel(*primary, w.speaker));
            if (!std::isnan(w.confidence))
                o.insert(QStringLiteral("conf"), std::round(w.confidence * 100.0) / 100.0);
            if (w.interpolated)
                o.insert(QStringLiteral("estimated"), true);
            if (multiAsset)
                o.insert(QStringLiteral("asset"), sourceAsset.at(i));
            words.append(o);
        }
        meta.insert(QStringLiteral("words"), words);
        meta.insert(QStringLiteral("total"), total);
        if (offset + words.size() < total)
            meta.insert(QStringLiteral("next_offset"), offset + words.size());
        return ok(meta);
    }

    // Phrases break on silence or speaker change; fillers are shown (as they are editorial signal)
    // unless the caller narrowed `include`.
    const bool phraseFillers = include.isEmpty() || withFillers;
    const bool phraseEvents = include.isEmpty() || withEvents;
    const QList<drift::TranscriptPhrase> phrases = drift::packTranscriptPhrases(
        viewT, std::numeric_limits<drift::TimeUs>::min() / 2, std::numeric_limits<drift::TimeUs>::max() / 2,
        drift::secondsToUs(qMax(0.05, breakOnSilence)), maxWords, phraseFillers, phraseEvents);

    if (view == TranscriptView::text) {
        QStringList parts;
        for (const drift::TranscriptPhrase &p : phrases)
            parts.append(p.text);
        meta.insert(QStringLiteral("text"), parts.join(QLatin1Char(' ')));
        return ok(meta);
    }

    QJsonArray out;
    QStringList compact;
    const int end = qMin(phrases.size(), offset + limit);
    for (int i = offset; i < end; ++i) {
        const drift::TranscriptPhrase &p = phrases.at(i);
        const QString who = speakerLabel(*primary, p.speaker);
        QJsonObject o{{QStringLiteral("start"), drift::usToSeconds(p.startUs)},
                      {QStringLiteral("end"), drift::usToSeconds(p.endUs)},
                      {QStringLiteral("text"), p.text},
                      {QStringLiteral("words"), QJsonArray{sourceIndex.at(p.firstWord), sourceIndex.at(p.lastWord)}}};
        if (!who.isEmpty())
            o.insert(QStringLiteral("speaker"), who);
        if (multiAsset)
            o.insert(QStringLiteral("asset"), sourceAsset.at(p.firstWord));
        out.append(o);
        compact.append(QStringLiteral("[%1-%2]%3 %4")
                           .arg(clockLabel(drift::usToSeconds(p.startUs)), clockLabel(drift::usToSeconds(p.endUs)),
                                who.isEmpty() ? QString() : QLatin1Char(' ') + who, p.text));
    }
    meta.insert(QStringLiteral("phrases"), out);
    meta.insert(QStringLiteral("compact"), compact.join(QLatin1Char('\n')));
    meta.insert(QStringLiteral("total"), phrases.size());
    if (end < phrases.size())
        meta.insert(QStringLiteral("next_offset"), end);
    return ok(meta);
}

QJsonObject McpController::diarize(const QString &assetId, const drift::mcp::DiarizeArgs &args)
{
    using namespace drift::mcp;
    const drift::MediaAsset *asset = m_app->m_project.asset(assetId);
    if (!asset)
        return err("not_found", QStringLiteral("Unknown asset"));
    if (asset->path.isEmpty() || (asset->hasAudioKnown && !asset->hasAudio))
        return err("type_mismatch", QStringLiteral("%1 has no audio").arg(asset->name));
    if (!drift::SpeakerDiarizer::modelPresent())
        return err("addon_missing", QStringLiteral("Speaker labels need the diarize-model addon: "
                                                   "list_addons, then install_addon."));
    drift::DiarizeParams params;
    params.numSpeakers = args.num_speakers.value_or(-1);
    params.threshold = static_cast<float>(args.threshold.value_or(0.5));
    params.minDurationOn = static_cast<float>(args.min_on.value_or(0.3));
    params.minDurationOff = static_cast<float>(args.min_off.value_or(0.5));

    const QString path = asset->path;
    auto turns = std::make_shared<QList<drift::DiarizeSegment>>();
    const QPointer<McpController> self(this);
    const QString id = m_app->m_jobs->start(
        QStringLiteral("diarize"), assetId, JobRegistry::Lane::Model,
        [path, params, turns](JobContext &ctx) {
            bool cancelled = false;
            const std::vector<float> pcm = drift::readMono16k(
                path, 0, -1,
                [&ctx](double f) {
                    ctx.progress(0.1 * f, QStringLiteral("Reading audio…"));
                    return !ctx.cancelled();
                },
                &cancelled);
            if (cancelled)
                return;
            if (pcm.empty())
                return ctx.fail(QStringLiteral("no_audio"), QStringLiteral("No audio decoded"));
            drift::SpeakerDiarizer &diarizer = drift::SpeakerDiarizer::instance();
            if (!diarizer.available())
                return ctx.fail(QStringLiteral("model_error"), diarizer.lastError());
            *turns = diarizer.diarize(
                pcm, params,
                [&ctx](double f) {
                    ctx.progress(0.1 + 0.9 * f, QStringLiteral("Telling speakers apart…"));
                    return !ctx.cancelled();
                },
                &cancelled);
            if (cancelled)
                return;
            QJsonArray segments;
            int speakers = 0;
            for (const drift::DiarizeSegment &t : std::as_const(*turns)) {
                segments.append(QJsonObject{{QStringLiteral("start"), drift::usToSeconds(t.startUs)},
                                            {QStringLiteral("end"), drift::usToSeconds(t.endUs)},
                                            {QStringLiteral("speaker"), QStringLiteral("S%1").arg(t.speaker + 1)}});
                speakers = qMax(speakers, t.speaker + 1);
            }
            ctx.succeed({{QStringLiteral("speakers"), speakers}, {QStringLiteral("segments"), segments}});
        },
        [self, assetId, turns](const QJsonObject &job) {
            if (!self)
                return QJsonObject{};
            if (!job.value(QStringLiteral("ok")).toBool())
                return QJsonObject{};
            // Label an existing transcript's words; the turns themselves are in the job result.
            if (const drift::TranscriptPtr t = self->m_app->m_project.transcript(assetId)) {
                auto labelled = std::make_shared<drift::Transcript>(*t);
                drift::assignSpeakers(*labelled, *turns);
                self->storeTranscript(assetId, labelled);
                return QJsonObject{{QStringLiteral("transcript_labelled"), true}};
            }
            return QJsonObject{};
        });
    return ok({{QStringLiteral("job_id"), id}});
}

QJsonObject McpController::cloudUnavailable(const QString &provider) const
{
    using namespace drift::mcp;
    const QString name = provider == QLatin1String(CloudProviders::kElevenLabs) ? QStringLiteral("ElevenLabs")
                                                                                : QStringLiteral("Fish Audio");
    if (!m_app->m_cloud->configured(provider))
        return err("not_configured", QStringLiteral("%1 has no API key. Ask the user to add one in Settings → "
                                                    "Cloud providers (or set %2).")
                                         .arg(name, provider == QLatin1String(CloudProviders::kElevenLabs)
                                                        ? QStringLiteral("ELEVENLABS_API_KEY")
                                                        : QStringLiteral("FISH_API_KEY")));
    if (!m_app->m_cloud->consent(provider))
        return err("consent_required", QStringLiteral("The user hasn't allowed Drift to send audio or text to %1 "
                                                      "yet. Ask them to allow it in Settings → Cloud providers.")
                                           .arg(name));
    return {};
}

namespace {

bool placeRequested(const std::optional<drift::mcp::VoicePlace> &place)
{
    if (!place)
        return false;
    const bool *on = std::get_if<bool>(&*place);
    return !on || *on;
}

drift::mcp::VoicePlaceArgs placeTarget(const std::optional<drift::mcp::VoicePlace> &place)
{
    if (place) {
        if (const auto *where = std::get_if<drift::mcp::VoicePlaceArgs>(&*place))
            return *where;
    }
    return {};
}

} // namespace

QJsonObject McpController::importGeneratedAudio(const QString &path, const QJsonObject &generator,
                                                const std::optional<drift::mcp::VoicePlace> &place)
{
    using namespace drift::mcp;
    const bool doPlace = placeRequested(place);
    const VoicePlaceArgs where = placeTarget(place);
    const double at = where.at.value_or(m_app->playheadSeconds());
    const int track = where.track.value_or(-1);
    const AppController::GeneratedAudioImport imported = m_app->importGeneratedAudio(path, generator, doPlace, at, track);
    if (!imported.ok)
        return err(imported.errorCode.toUtf8().constData(), imported.error);
    QJsonObject result{{QStringLiteral("asset"), imported.assetId}, {QStringLiteral("path"), path}};
    if (imported.durationSeconds >= 0.0)
        result.insert(QStringLiteral("duration"), imported.durationSeconds);
    if (!imported.clipId.isEmpty())
        result.insert(QStringLiteral("clip"), imported.clipId);
    return ok(result);
}

namespace {

QString generatedPath(const QString &kind, const QString &provider, const QString &text)
{
    return TtsController::generatedAudioPath(kind, provider, text);
}

} // namespace

QJsonObject McpController::ttsGenerate(const drift::mcp::TtsGenerateArgs &args)
{
    using namespace drift::mcp;
    const TtsProvider kind = args.provider.value_or(TtsProvider::elevenlabs);
    if (kind == TtsProvider::local)
        return ttsGenerateLocal(args);
    const QString provider = QString::fromLatin1(kind == TtsProvider::fish ? CloudProviders::kFish : CloudProviders::kElevenLabs);
    const QString text = args.text.trimmed();
    if (text.isEmpty())
        return err("bad_args", QStringLiteral("text required"));
    if (text.size() > 5000)
        return err("bad_args", QStringLiteral("text is over 5000 characters; split it into several calls"));
    const QJsonObject unavailable = cloudUnavailable(provider);
    if (!unavailable.isEmpty())
        return unavailable;
    QString voice = args.voice.value_or(QString()).trimmed();
    if (voice.isEmpty())
        voice = m_app->m_cloud->setting(provider, QStringLiteral("voice"));
    if (voice.isEmpty() && provider == QLatin1String(CloudProviders::kElevenLabs))
        return err("bad_args", QStringLiteral("voice required (list_voices), or set a default voice in Settings"));
    QString model = args.model.value_or(QString()).trimmed();
    if (model.isEmpty())
        model = m_app->m_cloud->setting(provider, QStringLiteral("tts_model"));
    const QString key = m_app->m_cloud->apiKey(provider);
    const double speed = args.speed.value_or(1.0);
    const QString language = args.language.value_or(QString());
    QJsonObject voiceSettings;
    if (args.stability)
        voiceSettings.insert(QStringLiteral("stability"), *args.stability);
    if (args.similarity_boost)
        voiceSettings.insert(QStringLiteral("similarity_boost"), *args.similarity_boost);
    if (args.style)
        voiceSettings.insert(QStringLiteral("style"), *args.style);
    if (provider == QLatin1String(CloudProviders::kElevenLabs) && !qFuzzyCompare(speed, 1.0))
        voiceSettings.insert(QStringLiteral("speed"), qBound(0.7, speed, 1.2));
    const QString path = generatedPath(QStringLiteral("tts"), provider, text);
    const QJsonObject generator{{QStringLiteral("provider"), provider}, {QStringLiteral("kind"), QStringLiteral("tts")},
                                {QStringLiteral("voice"), voice},     {QStringLiteral("model"), model},
                                {QStringLiteral("text"), text}};
    const std::optional<VoicePlace> place = args.place;
    const QPointer<McpController> self(this);

    const QString id = m_app->m_jobs->start(
        QStringLiteral("tts"), provider, JobRegistry::Lane::Network,
        [provider, key, voice, model, text, voiceSettings, language, speed, path](JobContext &ctx) {
            ctx.progress(0.1, QStringLiteral("Generating voice…"));
            drift::cloud::CloudError error;
            const auto cancel = [&ctx] { return ctx.cancelled(); };
            const QByteArray audio = provider == QLatin1String(CloudProviders::kElevenLabs)
                                         ? drift::cloud::elevenlabs::textToSpeech(key, voice, model, text, voiceSettings,
                                                                                  language, cancel, &error)
                                         : drift::cloud::fish::textToSpeech(key, model, voice, text, speed, cancel, &error);
            if (error.isError())
                return ctx.fail(error.code, error.message);
            QFile file(path);
            if (audio.isEmpty() || !file.open(QIODevice::WriteOnly) || file.write(audio) != audio.size())
                return ctx.fail(QStringLiteral("internal"), QStringLiteral("Could not write %1").arg(path));
            ctx.succeed({{QStringLiteral("chars"), text.size()}});
        },
        [self, path, generator, place](const QJsonObject &job) {
            if (!self)
                return QJsonObject{};
            if (!job.value(QStringLiteral("ok")).toBool())
                return QJsonObject{};
            QJsonObject imported = self->importGeneratedAudio(path, generator, place);
            imported.remove(QStringLiteral("ok"));
            return imported;
        });
    return ok({{QStringLiteral("job_id"), id}});
}

QJsonObject McpController::localTtsUnavailable() const
{
    using namespace drift::mcp;
    if (!m_app->m_tts->available())
        return err("addon_missing", QStringLiteral("Local voices need the tts-model addon and ONNX Runtime: "
                                                   "list_addons, then install_addon."));
    if (m_app->m_tts->running())
        return err("busy", QStringLiteral("A voiceover is already being generated; poll get_job or cancel_job it first"));
    return {};
}

QJsonObject McpController::ttsGenerateLocal(const drift::mcp::TtsGenerateArgs &args)
{
    using namespace drift::mcp;
    TtsController *tts = m_app->m_tts;
    const QString text = args.text.trimmed();
    if (text.isEmpty())
        return err("bad_args", QStringLiteral("text required"));
    if (text.size() > 5000)
        return err("bad_args", QStringLiteral("text is over 5000 characters; split it into several calls"));
    QString voice = args.voice.value_or(QString()).trimmed();
    if (voice.isEmpty())
        voice = tts->lastVoice();
    if (m_app->m_voices->indexOfId(voice) < 0)
        return err("not_found", QStringLiteral("Unknown voice %1 (list_local_voices)").arg(voice));
    QString language = args.language.value_or(QString()).trimmed();
    if (language.isEmpty())
        language = tts->lastLanguage();
    if (!drift::ChatterboxTts::supportedLanguages().contains(language))
        return err("bad_args", QStringLiteral("Unsupported language %1 (local_tts_status lists them)").arg(language));
    const double exaggeration = args.exaggeration.value_or(tts->lastExaggeration());
    if (exaggeration < 0.25 || exaggeration > 2.0)
        return err("bad_args", QStringLiteral("exaggeration must be 0.25-2"));
    const bool doPlace = placeRequested(args.place);
    const VoicePlaceArgs where = placeTarget(args.place);
    const double at = where.at.value_or(-1.0);
    const int track = where.track.value_or(-1);
    const QJsonObject unavailable = localTtsUnavailable();
    if (!unavailable.isEmpty())
        return unavailable;
    const QString id = tts->generate(text, voice, language, exaggeration, doPlace, at, track);
    if (id.isEmpty())
        return err("internal", QStringLiteral("Could not start the voiceover"));
    return ok({{QStringLiteral("job_id"), id}});
}

QJsonObject McpController::localTtsStatus(bool warmUp)
{
    using namespace drift::mcp;
    TtsController *tts = m_app->m_tts;
    if (warmUp)
        tts->warmUp();
    QJsonArray languages;
    for (const drift::LanguageOption &option : tts->languageOptions())
        languages.append(QJsonObject{{QStringLiteral("code"), option.code}, {QStringLiteral("label"), option.label}});
    return ok({{QStringLiteral("available"), tts->available()},
               {QStringLiteral("model_loaded"), tts->modelLoaded()},
               {QStringLiteral("loading"), tts->loading()},
               {QStringLiteral("running"), tts->running()},
               {QStringLiteral("addon_id"), QStringLiteral("tts-model")},
               {QStringLiteral("languages"), languages},
               {QStringLiteral("last_voice"), tts->lastVoice()},
               {QStringLiteral("last_language"), tts->lastLanguage()},
               {QStringLiteral("last_exaggeration"), tts->lastExaggeration()}});
}

QJsonObject McpController::listLocalVoices() const
{
    using namespace drift::mcp;
    const VoiceLibrary *voices = m_app->m_voices;
    QJsonArray list;
    for (int i = 0; i < voices->rowCount(); ++i) {
        const QModelIndex row = voices->index(i);
        list.append(QJsonObject{{QStringLiteral("id"), voices->data(row, VoiceLibrary::IdRole).toString()},
                                {QStringLiteral("name"), voices->data(row, VoiceLibrary::NameRole).toString()},
                                {QStringLiteral("built_in"), voices->data(row, VoiceLibrary::BuiltInRole).toBool()},
                                {QStringLiteral("source"), voices->data(row, VoiceLibrary::SourceRole).toString()}});
    }
    return ok({{QStringLiteral("voices"), list}});
}

QJsonObject McpController::addVoice(const drift::mcp::AddVoiceArgs &args, int trackIndex, int clipIndex)
{
    using namespace drift::mcp;
    const QString name = args.name.trimmed();
    if (name.isEmpty())
        return err("bad_args", QStringLiteral("name required"));
    QString path;
    double in = 0.0;
    double out = -1.0;
    const bool fromClip = trackIndex >= 0 && clipIndex >= 0;
    if (fromClip) {
        const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
        const drift::MediaAsset *asset = m_app->m_project.asset(clip.assetId);
        if (!asset || asset->path.isEmpty() || (asset->hasAudioKnown && !asset->hasAudio))
            return err("type_mismatch", QStringLiteral("That clip has no audio"));
        path = asset->path;
        in = drift::usToSeconds(clip.srcIn);
        out = drift::usToSeconds(clip.srcOut);
        in = args.in.value_or(in);
        out = args.out.value_or(out);
    } else {
        path = args.path.value_or(QString()).trimmed();
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path or clip required"));
        in = args.in.value_or(in);
        out = args.out.value_or(out);
    }
    const QUrl url(path);
    const QString local = url.isLocalFile() ? url.toLocalFile() : path;
    if (!QFileInfo::exists(local))
        return err("not_found", QStringLiteral("No such file: %1").arg(local));
    if (in < 0.0 || (out >= 0.0 && out - in < VoiceLibrary::kMinReferenceSeconds))
        return err("bad_args", QStringLiteral("The sample must be %1-%2 seconds of speech")
                                   .arg(VoiceLibrary::kMinReferenceSeconds).arg(VoiceLibrary::kMaxReferenceSeconds));
    const QJsonObject unavailable = localTtsUnavailable();
    if (!unavailable.isEmpty())
        return unavailable;
    VoiceLibrary *voices = m_app->m_voices;
    if (voices->encoding())
        return err("busy", QStringLiteral("Another voice is still being prepared"));
    QString failure;
    const QMetaObject::Connection conn = connect(voices, &VoiceLibrary::error, this,
                                                 [&failure](const QString &message) { failure = message; }); // clazy:exclude=lambda-in-connect (direct: emitted on this thread before disconnect)
    const QString id = (fromClip || args.in || args.out)
                           ? voices->addFromMedia(local, in, out, name)
                           : voices->addFromFile(local, name);
    disconnect(conn);
    if (id.isEmpty())
        return err("internal", failure.isEmpty() ? QStringLiteral("Could not start preparing the voice") : failure);
    return ok({{QStringLiteral("job_id"), id}});
}

QJsonObject McpController::renameVoice(const QString &id, const QString &name)
{
    using namespace drift::mcp;
    VoiceLibrary *voices = m_app->m_voices;
    if (voices->indexOfId(id) < 0)
        return err("not_found", QStringLiteral("Unknown voice %1 (list_local_voices)").arg(id));
    if (id == QLatin1String("default"))
        return err("bad_args", QStringLiteral("The built-in voice can't be renamed"));
    if (name.trimmed().isEmpty())
        return err("bad_args", QStringLiteral("name required"));
    voices->rename(id, name);
    return ok({{QStringLiteral("id"), id}, {QStringLiteral("name"), voices->nameFor(id)}});
}

QJsonObject McpController::removeVoice(const QString &id)
{
    using namespace drift::mcp;
    VoiceLibrary *voices = m_app->m_voices;
    if (voices->indexOfId(id) < 0)
        return err("not_found", QStringLiteral("Unknown voice %1 (list_local_voices)").arg(id));
    if (id == QLatin1String("default"))
        return err("bad_args", QStringLiteral("The built-in voice can't be removed"));
    voices->remove(id);
    return ok({{QStringLiteral("removed"), id}});
}

QJsonObject McpController::voiceoverFromSubtitles(int trackIndex, int clipIndex, const drift::mcp::VoiceoverFromSubtitlesArgs &args)
{
    using namespace drift::mcp;
    TtsController *tts = m_app->m_tts;
    if (m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Subtitle)
        return err("type_mismatch", QStringLiteral("clip must be a subtitle clip"));
    QString voice = args.voice.value_or(QString()).trimmed();
    if (voice.isEmpty())
        voice = tts->lastVoice();
    if (m_app->m_voices->indexOfId(voice) < 0)
        return err("not_found", QStringLiteral("Unknown voice %1 (list_local_voices)").arg(voice));
    QString language = args.language.value_or(QString()).trimmed();
    if (language.isEmpty())
        language = tts->lastLanguage();
    if (!drift::ChatterboxTts::supportedLanguages().contains(language))
        return err("bad_args", QStringLiteral("Unsupported language %1 (local_tts_status lists them)").arg(language));
    const double exaggeration = args.exaggeration.value_or(tts->lastExaggeration());
    if (exaggeration < 0.25 || exaggeration > 2.0)
        return err("bad_args", QStringLiteral("exaggeration must be 0.25-2"));
    bool hasText = false;
    for (const drift::SubtitleCue &cue : m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).subtitleCues)
        hasText = hasText || !cue.text.simplified().isEmpty();
    if (!hasText)
        return err("bad_args", QStringLiteral("This subtitle clip has no text to speak"));
    const QJsonObject unavailable = localTtsUnavailable();
    if (!unavailable.isEmpty())
        return unavailable;
    const QString id = tts->voiceoverFromSubtitles(trackIndex, clipIndex, voice, language, exaggeration);
    if (id.isEmpty())
        return err("internal", QStringLiteral("Could not start the voiceover"));
    return ok({{QStringLiteral("job_id"), id}});
}

QJsonObject McpController::sfxGenerate(const drift::mcp::SfxGenerateArgs &args)
{
    using namespace drift::mcp;
    const QString provider = QString::fromLatin1(CloudProviders::kElevenLabs);
    const QString prompt = args.prompt.trimmed();
    if (prompt.isEmpty())
        return err("bad_args", QStringLiteral("prompt required"));
    const QJsonObject unavailable = cloudUnavailable(provider);
    if (!unavailable.isEmpty())
        return unavailable;
    const double duration = args.duration.value_or(0.0);
    const double influence = args.prompt_influence.value_or(0.3);
    const bool loop = args.loop.value_or(false);
    const std::optional<VoicePlace> place = args.place;
    const QPointer<McpController> self(this);
    const QString id = m_app->tts()->startSfxJob(
        prompt, duration, influence, loop, [self, place](const QString &path, const QJsonObject &generator) {
            if (!self)
                return QJsonObject{};
            QJsonObject imported = self->importGeneratedAudio(path, generator, place);
            imported.remove(QStringLiteral("ok"));
            return imported;
        });
    return ok({{QStringLiteral("job_id"), id}});
}

QJsonObject McpController::listVoices(const drift::mcp::ListVoicesArgs &args) const
{
    using namespace drift::mcp;
    const QString provider = QString::fromLatin1(args.provider.value_or(VoiceListProvider::elevenlabs) == VoiceListProvider::fish
                                                     ? CloudProviders::kFish
                                                     : CloudProviders::kElevenLabs);
    if (!m_app->m_cloud->configured(provider))
        return cloudUnavailable(provider);
    const QString key = m_app->m_cloud->apiKey(provider);
    const QString search = args.search.value_or(QString());
    const int limit = qBound(1, args.limit.value_or(30), 100);
    const bool mine = args.mine.value_or(false);
    // ElevenLabs pages by cursor string, Fish by number; each reads only its own kind.
    const QString pageToken = args.page && std::holds_alternative<QString>(*args.page) ? std::get<QString>(*args.page) : QString();
    const int pageNumber = args.page && std::holds_alternative<int>(*args.page) ? std::get<int>(*args.page) : 1;
    QJsonObject result;
    drift::cloud::CloudError error;
    QEventLoop loop;
    (void)QtConcurrent::run([&]() {
        result = provider == QLatin1String(CloudProviders::kElevenLabs)
                     ? drift::cloud::elevenlabs::voices(key, search, pageToken, limit, &error)
                     : drift::cloud::fish::voices(key, search, mine, qMax(1, pageNumber), limit, &error);
        QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
    });
    loop.exec();
    if (error.isError())
        return err(error.code.toUtf8().constData(), error.message);
    result.insert(QStringLiteral("default_voice"), m_app->m_cloud->setting(provider, QStringLiteral("voice")));
    return ok(result);
}

QJsonObject McpController::cloudProviderStatus() const
{
    return drift::mcp::ok(m_app->m_cloud->statusJson());
}

QJsonObject McpController::keepRanges(int trackIndex, int clipIndex, const QJsonArray &ranges,
                                         double padding, double declick, bool ripple)
{
    using namespace drift::mcp;
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return err("not_found", QStringLiteral("Unknown clip"));
    const drift::Clip clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    if (clip.path.isEmpty() && clip.sequenceId.isEmpty())
        return err("type_mismatch", QStringLiteral("keep_ranges works on media clips"));
    if (clip.hasSpeedCurve())
        return err("type_mismatch", QStringLiteral("This clip has a speed ramp; flatten it first"));
    QList<drift::TimeRangeUs> source;
    for (const QJsonValue &v : ranges) {
        const QJsonObject r = v.toObject();
        const double a = r.value(QStringLiteral("start")).toDouble(-1);
        const double b = r.value(QStringLiteral("end")).toDouble(-1);
        if (a < 0 || b <= a)
            return err("bad_args", QStringLiteral("each range needs start < end (source seconds)"));
        source.append({drift::secondsToUs(a), drift::secondsToUs(b)});
    }
    if (source.isEmpty())
        return err("bad_args", QStringLiteral("ranges required"));

    const drift::TimeUs mediaDur = m_app->sourceDurationForClip(clip);
    const drift::TimeUs padUs = drift::secondsToUs(qBound(0.0, padding, 1.0));
    const drift::TimeUs declickUs = drift::secondsToUs(qBound(0.0, declick, 0.5));
    QString buildError;
    const drift::Project before = m_app->m_project;
    AppController::SegmentReplaceResult replaced;
    const auto replacedResult = m_app->replaceClipGroupWithSegments(
        trackIndex, clipIndex,
        [&](const drift::Clip &member) {
            auto segments = drift::segmentsFromSourceRanges(member, source, mediaDur, padUs, declickUs);
            if (!segments) {
                buildError = segments.error();
                return QList<drift::Clip>();
            }
            return *segments;
        },
        ripple, &replaced);
    if (!replacedResult)
        return err(replacedResult.error() == QLatin1String("would_overlap") ? "would_overlap" : "bad_args",
                   replacedResult.error() == QLatin1String("would_overlap")
                       ? QStringLiteral("The result is longer and would run into the next clip; pass ripple:true")
                       : replacedResult.error());
    if (replaced.ids.isEmpty())
        return err("bad_args", buildError.isEmpty() ? QStringLiteral("Nothing left to keep") : buildError);
    m_app->pushProjectEdit(before, AppController::tr("Keep ranges"));
    m_app->finishEdit(AppController::tr("Keep ranges"));

    QJsonArray applied;
    drift::TimeUs end = clip.timelineStart;
    for (const QString &id : std::as_const(replaced.ids)) {
        int t = -1, c = -1;
        if (!findClipById(m_app->m_project, id, &t, &c))
            continue;
        const drift::Clip &seg = m_app->m_project.tracks().at(t).clips.at(c);
        applied.append(QJsonObject{{QStringLiteral("id"), id},
                                   {QStringLiteral("src_start"), drift::usToSeconds(seg.srcIn)},
                                   {QStringLiteral("src_end"), drift::usToSeconds(seg.srcOut)},
                                   {QStringLiteral("start"), drift::usToSeconds(seg.timelineStart)},
                                   {QStringLiteral("end"), drift::usToSeconds(seg.timelineEnd())}});
        end = qMax(end, seg.timelineEnd());
    }
    return ok({{QStringLiteral("clips"), applied},
               {QStringLiteral("duration"), drift::usToSeconds(end - clip.timelineStart)},
               {QStringLiteral("delta"), drift::usToSeconds(replaced.deltaUs)}});
}

QJsonObject McpController::assemble(const QJsonArray &edl, int trackIndex, bool atGiven, double atSeconds,
                                       double padding, double declick)
{
    using namespace drift::mcp;
    struct Run
    {
        QString asset;
        QJsonArray ranges;
    };
    QList<Run> runs;
    for (const QJsonValue &v : edl) {
        const QJsonObject e = v.toObject();
        const QString asset = e.value(QStringLiteral("asset")).toString();
        if (!m_app->m_project.asset(asset))
            return err("not_found", QStringLiteral("Unknown asset %1").arg(asset));
        const QJsonObject range{{QStringLiteral("start"), e.value(QStringLiteral("start"))},
                                {QStringLiteral("end"), e.value(QStringLiteral("end"))}};
        if (runs.isEmpty() || runs.last().asset != asset)
            runs.append(Run{asset, {}});
        runs.last().ranges.append(range);
    }
    if (runs.isEmpty())
        return err("bad_args", QStringLiteral("edl required: [{asset, start, end}]"));
    if (trackIndex >= m_app->m_project.tracks().size())
        return err("bad_args", QStringLiteral("track out of range"));

    beginBatch();
    const auto abort = [this](const QJsonObject &error) {
        // Nothing half-built stays behind: roll back to the start of the batch.
        const auto transcripts = m_app->m_project.transcripts();
        m_app->m_project = batchBefore();
        m_app->m_project.setTranscripts(transcripts);
        endBatch(QString(), false);
        return error;
    };

    int track = trackIndex;
    double cursor = atSeconds;
    QJsonArray placed;
    for (const Run &run : std::as_const(runs)) {
        const int assetIndex = m_app->m_project.assetIndex(run.asset);
        if (track < 0) {
            track = drift::defaultTrackForClipType(
                m_app->m_project, drift::clipTypeFromString(drift::mediaKindToString(m_app->m_project.asset(run.asset)->kind)));
        }
        if (!atGiven && placed.isEmpty()) {
            // Append after whatever the target track already holds.
            cursor = 0.0;
            if (track >= 0)
                for (const drift::Clip &c : m_app->m_project.tracks().at(track).clips)
                    cursor = qMax(cursor, drift::usToSeconds(c.timelineEnd()));
        }
        QSet<QString> before;
        for (const drift::Track &t : m_app->m_project.tracks())
            for (const drift::Clip &c : t.clips)
                before.insert(c.id);
        if (track >= 0 && m_app->trackAcceptsAsset(track, assetIndex))
            m_app->addClipFromAssetAt(assetIndex, track, cursor);
        else
            m_app->addClipFromAssetOnNewTrackAt(assetIndex, qMax(0, track), cursor);
        // The clip carrying the asset's picture (or sound, for audio); a linked audio companion
        // follows it through keep_ranges.
        QString mainId;
        for (int t = 0; t < m_app->m_project.tracks().size() && mainId.isEmpty(); ++t) {
            for (const drift::Clip &c : m_app->m_project.tracks().at(t).clips) {
                if (!before.contains(c.id) && c.assetId == run.asset
                    && (m_app->m_project.tracks().at(t).type != drift::TrackType::Audio
                        || m_app->m_project.asset(run.asset)->kind == drift::MediaKind::Audio)) {
                    mainId = c.id;
                    track = t;
                    break;
                }
            }
        }
        if (mainId.isEmpty())
            return abort(err("bad_args", QStringLiteral("Could not place asset %1 at %2 s").arg(run.asset).arg(cursor)));
        int t = -1, c = -1;
        findClipById(m_app->m_project, mainId, &t, &c);
        const QJsonObject kept = keepRanges(t, c, run.ranges, padding, declick, true);
        if (!kept.value(QStringLiteral("ok")).toBool())
            return abort(kept);
        for (const QJsonValue &seg : kept.value(QStringLiteral("clips")).toArray()) {
            placed.append(seg);
            cursor = qMax(cursor, seg.toObject().value(QStringLiteral("end")).toDouble());
        }
    }
    endBatch(AppController::tr("Assemble"), true);
    return ok({{QStringLiteral("clips"), placed},
               {QStringLiteral("track"), track},
               {QStringLiteral("end"), cursor}});
}

namespace {

QString matchKey(const QString &text)
{
    QString out;
    for (const QChar c : text.toLower()) {
        if (c.isLetterOrNumber() || c == QLatin1Char('\''))
            out.append(c);
    }
    return out;
}

// Timeline-free: the quietest 10 ms of the source between a and b, for a cut that lands in silence.
drift::TimeUs quietestPoint(const QString &path, drift::TimeUs a, drift::TimeUs b)
{
    if (b - a < 20'000)
        return (a + b) / 2;
    const std::vector<float> pcm = drift::readMono16k(path, a, b);
    constexpr int kBucket = drift::kSpeechSampleRate / 100;
    size_t best = 0;
    double bestEnergy = std::numeric_limits<double>::max();
    for (size_t off = 0; off + kBucket <= pcm.size(); off += kBucket / 2) {
        double e = 0.0;
        for (int i = 0; i < kBucket; ++i)
            e += double(pcm[off + i]) * pcm[off + i];
        if (e < bestEnergy) {
            bestEnergy = e;
            best = off + kBucket / 2;
        }
    }
    return qBound(a, a + drift::speechSamplesToUs(best), b);
}

} // namespace

QJsonObject McpController::cutWords(int trackIndex, int clipIndex, const drift::mcp::CutWordsArgs &args)
{
    using namespace drift::mcp;
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return err("not_found", QStringLiteral("Unknown clip"));
    const drift::Clip clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::TranscriptPtr t = m_app->m_project.transcript(clip.assetId);
    if (!t)
        return err("not_found", QStringLiteral("No transcript for this clip's media; run transcribe first"));
    const CutWordsSnap snap = args.snap.value_or(CutWordsSnap::boundary);
    const drift::TimeUs pad = drift::secondsToUs(qBound(0.03, args.padding.value_or(0.05), 0.2));
    const drift::TimeUs declickUs = drift::secondsToUs(qBound(0.0, args.declick.value_or(0.03), 0.5));
    const bool dryRun = args.dry_run.value_or(false);

    // Speech tokens in order; runs are expressed as positions in this list.
    QList<int> speech;
    for (int i = 0; i < t->words.size(); ++i)
        if (drift::isSpeechToken(t->words.at(i)))
            speech.append(i);
    QHash<int, int> position;
    for (int p = 0; p < speech.size(); ++p)
        position.insert(speech.at(p), p);

    QSet<int> remove; // positions in `speech`
    for (const QList<int> &pair : args.words.value_or(QList<QList<int>>())) {
        const int a = pair.size() > 0 ? pair.at(0) : -1;
        const int b = pair.size() > 1 ? pair.at(1) : a;
        if (a < 0 || b < a || b >= t->words.size())
            return err("bad_args", QStringLiteral("words entries are word indices [i, j] from get_transcript"));
        for (int i = a; i <= b; ++i)
            if (position.contains(i))
                remove.insert(position.value(i));
    }
    QStringList texts;
    if (args.text) {
        if (const QString *single = std::get_if<QString>(&*args.text))
            texts.append(*single);
        else
            for (const QString &text : std::get<std::vector<QString>>(*args.text))
                texts.append(text);
    }
    const bool phrase = args.match.value_or(CutWordsMatch::word) == CutWordsMatch::phrase;
    for (const QString &text : std::as_const(texts)) {
        const QStringList needle = [&] {
            QStringList out;
            for (const QString &w : text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts))
                if (!matchKey(w).isEmpty())
                    out.append(matchKey(w));
            return out;
        }();
        if (needle.isEmpty())
            continue;
        if (!phrase) {
            for (int p = 0; p < speech.size(); ++p)
                if (needle.contains(matchKey(t->words.at(speech.at(p)).text)))
                    remove.insert(p);
            continue;
        }
        for (int p = 0; p + needle.size() <= speech.size(); ++p) {
            bool hit = true;
            for (int k = 0; k < needle.size() && hit; ++k)
                hit = matchKey(t->words.at(speech.at(p + k)).text) == needle.at(k);
            if (hit)
                for (int k = 0; k < needle.size(); ++k)
                    remove.insert(p + k);
        }
    }
    if (remove.isEmpty())
        return err("not_found", QStringLiteral("No matching words"));

    // Only words this clip plays, grouped into runs of neighbouring speech.
    QList<int> positions(remove.cbegin(), remove.cend());
    std::sort(positions.begin(), positions.end());
    QList<QPair<int, int>> runs;
    for (const int p : std::as_const(positions)) {
        const drift::TranscriptWord &w = t->words.at(speech.at(p));
        if (w.endUs <= clip.srcIn || w.startUs >= clip.srcOut)
            continue;
        if (!runs.isEmpty() && runs.last().second + 1 == p)
            runs.last().second = p;
        else
            runs.append({p, p});
    }
    if (runs.isEmpty())
        return err("not_found", QStringLiteral("Those words aren't in the part of the media this clip plays"));

    QList<drift::TimeRangeUs> removedTimeline;
    QJsonArray plan;
    QJsonArray removedWords;
    for (const auto &[a, b] : std::as_const(runs)) {
        const drift::TranscriptWord &first = t->words.at(speech.at(a));
        const drift::TranscriptWord &last = t->words.at(speech.at(b));
        const drift::TimeUs L0 = a > 0 ? qMax(clip.srcIn, t->words.at(speech.at(a - 1)).endUs) : clip.srcIn;
        const drift::TimeUs L1 = qMax(L0, first.startUs);
        const drift::TimeUs R0 = qMin(clip.srcOut, last.endUs);
        const drift::TimeUs R1 = b + 1 < speech.size() ? qMax(R0, qMin(clip.srcOut, t->words.at(speech.at(b + 1)).startUs))
                                                       : clip.srcOut;
        drift::TimeUs cutS;
        drift::TimeUs cutE;
        if (snap == CutWordsSnap::silence) {
            cutS = quietestPoint(clip.path, L0, L1);
            cutE = quietestPoint(clip.path, R0, R1);
        } else {
            // Take the pauses around the removed words too, leaving `pad` of air beside the
            // words that stay (less when the gap is shorter than that).
            cutS = L0 == clip.srcIn ? clip.srcIn : qMin(L0 + qMin(pad, (L1 - L0) / 2), L1);
            cutE = R1 == clip.srcOut ? clip.srcOut : qMax(R1 - qMin(pad, (R1 - R0) / 2), R0);
        }
        drift::TimeRangeUs tl;
        if (!drift::sourceRangeToTimeline(clip, {cutS, cutE}, tl))
            continue;
        removedTimeline.append(tl);
        QStringList said;
        for (int p = a; p <= b; ++p) {
            said.append(t->words.at(speech.at(p)).text);
            removedWords.append(QJsonObject{{QStringLiteral("i"), speech.at(p)},
                                            {QStringLiteral("text"), t->words.at(speech.at(p)).text}});
        }
        plan.append(QJsonObject{{QStringLiteral("start"), drift::usToSeconds(tl.startUs)},
                                {QStringLiteral("end"), drift::usToSeconds(tl.endUs)},
                                {QStringLiteral("text"), said.join(QLatin1Char(' '))}});
    }
    QJsonObject result{{QStringLiteral("removed"), plan}, {QStringLiteral("removed_words"), removedWords}};
    if (dryRun) {
        result.insert(QStringLiteral("dry_run"), true);
        return ok(result);
    }

    const QList<drift::TimeRangeUs> kept =
        drift::keptTimelineIntervals(clip, removedTimeline, qMax<drift::TimeUs>(drift::kCutMinEdgeUs, 2 * declickUs));
    const drift::Project before = m_app->m_project;
    AppController::SegmentReplaceResult replaced;
    if (const auto replacedResult = m_app->replaceClipGroupWithSegments(
            trackIndex, clipIndex,
            [&kept, declickUs](const drift::Clip &member) { return drift::packedSegments(member, kept, declickUs); },
            true, &replaced);
        !replacedResult)
        return err("bad_args", replacedResult.error());
    m_app->pushProjectEdit(before, AppController::tr("Cut words"));
    m_app->finishEdit(AppController::tr("Cut words"));
    result.insert(QStringLiteral("clips"), QJsonArray::fromStringList(replaced.ids));
    result.insert(QStringLiteral("delta"), drift::usToSeconds(replaced.deltaUs));
    return ok(result);
}

QJsonObject McpController::getJob(const QString &id) const
{
    using namespace drift::mcp;
    const QJsonObject job = m_app->m_jobs->job(id);
    if (job.isEmpty())
        return err("not_found", QStringLiteral("Unknown job"));
    return ok(job);
}

QJsonObject McpController::cancelJob(const QString &id)
{
    using namespace drift::mcp;
    if (m_app->m_jobs->job(id).isEmpty())
        return err("not_found", QStringLiteral("Unknown job"));
    return ok({{QStringLiteral("cancelled"), m_app->m_jobs->cancel(id)}});
}

#include "moc_McpController.cpp"
