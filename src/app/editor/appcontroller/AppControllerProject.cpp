#include "app/platform/FileDialogs.h"
#include "engine/platform/AndroidUri.h"
#include "app/editor/appcontroller/AppControllerInternal.h"
#include "app/editor/sessions/CurveEditorController.h"
#include "app/jobs/render/BakeController.h"
#include "app/jobs/vision/FaceTrackingController.h"
#include "app/jobs/vision/SegmentationController.h"
#include "app/bin/MediaBinController.h"
#include "app/jobs/vision/StabilizeController.h"
#include "app/editor/sessions/SpeedCurveController.h"
#include "app/editor/ProjectFileController.h"
#include "app/mcp/McpController.h"
#include "app/mcp/protocol/McpJson.h"
#include "app/scenegraph/SceneGraphService.h"
#include "ui/preview/PreviewController.h"

#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/diagnostics/DebugReport.h"
#include "engine/project/ProjectDependencies.h"
#include "engine/encode/export/Exporter.h"
#include "engine/packages/assets/EmojiCatalog.h"
#include "core/project/parts/SaveParts.h"
#include "core/project/SaveFileJson.h"
// Engine-internal by its own header comment, and included here only for releaseCaches(): the GPU
// caches have no other owner outside src/engine to ask. A one-line forwarder on GpuCompositor
// would restore the boundary.
#include "engine/gpu/GlRuntime.h"
#include "playback/stats/PlaybackDiagnostics.h"
#include "engine/packages/assets/StickerCatalog.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"
#ifdef DRIFT_WITH_SKIA
#include "engine/render2d/text/SkiaTextPainter.h"
#endif

#include <QBuffer>
#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>

#include <QFileInfo>
#include <QMimeData>
#include <QMimeDatabase>
#include <QProcess>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <QCryptographicHash>
#include <QTimer>
#include "app/editor/PreferencesController.h"
#include <QSettings>
#include <QStandardPaths>
#include <QDir>
#include <QSaveFile>
using namespace drift::appdetail;
using drift::mcpdetail::findClipById;
using drift::mcpdetail::runBeatAnalysis;
using namespace drift::appcontroller_detail;


QByteArray AppController::serializeProjectJson() const
{
    drift::SaveParts parts;
    drift::json::wire::SessionDoc session;
    session.playheadUs = m_playheadUs;
    session.snapEnabled = m_snapEnabled;
    session.rippleEnabled = m_rippleEnabled;
    session.allowClipOverlap = m_allowClipOverlap;
    session.mediaViewMode = m_mediaViewMode;
    session.loopWorkArea = m_loopWorkAreaEnabled;
    // History settings and guides are filled below from the same places sessionJson reads.
    // sessionJson still serves the project folder's guide block.
    const QJsonObject legacy = sessionJson();
    if (legacy.contains(QStringLiteral("undoHistorySettings"))) {
        const QJsonObject history = legacy.value(QStringLiteral("undoHistorySettings")).toObject();
        drift::json::wire::UndoHistorySettings settings;
        if (history.contains(QStringLiteral("steps")))
            settings.steps = history.value(QStringLiteral("steps")).toInt();
        if (history.contains(QStringLiteral("persist")))
            settings.persist = history.value(QStringLiteral("persist")).toBool();
        session.undoHistorySettings = settings;
    }
    const QJsonObject guides = legacy.value(QStringLiteral("guides")).toObject();
    drift::json::wire::GuidesDoc guidesDoc;
    guidesDoc.enabled = guides.value(QStringLiteral("enabled")).toBool();
    for (const QJsonValue &id : guides.value(QStringLiteral("active")).toArray())
        guidesDoc.active.append(id.toString());
    for (const QJsonValue &value : guides.value(QStringLiteral("sets")).toArray()) {
        if (auto set = drift::guideSetFromJson(value.toObject()); set && !set->id.isEmpty())
            guidesDoc.sets.push_back(std::move(*set));
    }
    session.guides = guidesDoc;
    parts.session = std::move(session);
    if (persistsUndoHistory())
        parts.history = drift::historyDocForSave(drift::captureHistory(m_undoStack));
    return drift::writeProjectFile(m_project, parts, true);
}

// What a saved project records beside the project itself: view and editing state, read on the GUI
// thread so the project half can be serialized anywhere.
QJsonObject AppController::sessionJson() const
{
    QJsonObject root;
    root.insert(QStringLiteral("playheadUs"), static_cast<double>(m_playheadUs));
    root.insert(QStringLiteral("snapEnabled"), m_snapEnabled);
    root.insert(QStringLiteral("rippleEnabled"), m_rippleEnabled);
    root.insert(QStringLiteral("allowClipOverlap"), m_allowClipOverlap);
    root.insert(QStringLiteral("mediaViewMode"), m_mediaViewMode);
    root.insert(QStringLiteral("loopWorkArea"), m_loopWorkAreaEnabled);
    if (hasProjectHistorySettings()) {
        QJsonObject history;
        if (m_projectHistorySteps != kProjectHistoryUnset)
            history.insert(QStringLiteral("steps"), m_projectHistorySteps);
        if (m_projectHistoryPersist >= 0)
            history.insert(QStringLiteral("persist"), m_projectHistoryPersist == 1);
        root.insert(QStringLiteral("undoHistorySettings"), history);
    }
    QJsonArray guideSets;
    for (const QString &id : m_activeGuideSets) {
        const drift::GuideSet *set = findGuideSet(id);
        if (set && !set->builtIn)
            guideSets.append(drift::guideSetToJson(*set));
    }
    root.insert(QStringLiteral("guides"), QJsonObject{
        {QStringLiteral("enabled"), m_preview->guidesEnabled()},
        {QStringLiteral("active"), QJsonArray::fromStringList(m_activeGuideSets)},
        {QStringLiteral("sets"), guideSets},
    });
    return root;
}

void AppController::resetSessionState()
{
    // A replace whose probe the bin is about to drop would leave its row busy for good.
    if (m_bin)
        m_bin->dropPendingReplace();
    ++m_documentGeneration;
    m_projectHistorySteps = kProjectHistoryUnset;
    m_projectHistoryPersist = -1;
    // These end up editing the project, so they have to run while it is still the one they were
    // opened against.
    m_speedCurve->end();
    m_curves->endFade();
    m_segmentation->endSession();
    endMulticamSession();

    m_clipboard.clear();
    // Keyed by timeline position rather than by source, so entries from the old project would be
    // served for the same span in the new one.
    m_subtitleWaveformCache.clear();
    m_subtitleWaveformPending.clear();
    // Beats are timeline-absolute for the same reason.
    clearBeatAnalysis();
    // Also drops the failed-source blacklist, so media that was missing gets another chance.
    m_filmstripTiles.clear();
    // Blocks are keyed by source path, so they would not go stale across documents — this is
    // about memory. Nothing else evicts them beyond the size budget, so a session that opens
    // several projects in turn would otherwise hold the peaks of every source in all of them.
    m_waveformBlocks.clear();

    m_sequencePlayheads.clear();
    m_pendingEffectTemplate.reset();
    m_previewDragActive = false;
    m_previewDragAuto = false;
    m_previewDragDirty = false;
    m_previewAutoCommit->stop();
    if (m_transitionPreview.active) {
        m_transitionPreview = {};
        m_playback.clearPreviewRange();
    }
    m_keyframeGraphHiddenProperties.clear();
    m_preview->setCanvasCropMode(false);
    m_preview->setGuideEditSetId(QString());
    setSubtitleEditing(false);
    setSelectedSubtitleCue(-1);

    emit projectReset();
}

Expected<> AppController::applyProjectJson(const QByteArray &data)
{
    Expected<ParsedProject> parsed = parseProjectJson(data);
    if (!parsed)
        return std::unexpected(parsed.error());
    // An earlier state of the open document: what its file holds of a newer Drift is still in the file.
    parsed->preserved = m_projectFile->preservedParts();
    applyParsedProject(std::move(*parsed));
    return {};
}

Expected<AppController::ParsedProject> AppController::parseProjectJson(const QByteArray &data)
{
    auto loaded = drift::readProjectFile(data);
    if (!loaded)
        return std::unexpected(loaded.error());
    drift::parts::LoadedParts parts;
    parts.project = std::move(loaded->project);
    parts.session = std::move(loaded->session);
    parts.history = std::move(loaded->history);
    parts.recovery = std::move(loaded->recovery);
    return parsedFrom(std::move(parts));
}

AppController::ParsedProject AppController::parsedFrom(drift::parts::LoadedParts loaded)
{
    ParsedProject parsed;
    parsed.project = std::move(loaded.project);
    parsed.history = std::move(loaded.history);
    parsed.report = std::move(loaded.report);
    parsed.preserved = std::move(loaded.preserved);
    if (loaded.session || loaded.recovery) {
        ParsedSession session;
        if (const auto &doc = loaded.session) {
            session.snapEnabled = doc->snapEnabled;
            session.rippleEnabled = doc->rippleEnabled;
            session.allowClipOverlap = doc->allowClipOverlap;
            session.mediaViewMode = doc->mediaViewMode;
            session.loopWorkArea = doc->loopWorkArea;
            session.hasPlayhead = true;
            session.playheadUs = doc->playheadUs;
            if (doc->guides) {
                session.guidesPresent = true;
                session.guidesEnabled = doc->guides->enabled;
                session.guidesActive = doc->guides->active;
                for (const drift::GuideSet &set : doc->guides->sets)
                    session.guideSets.append(set);
            }
            if (doc->undoHistorySettings) {
                session.historySteps = doc->undoHistorySettings->steps;
                session.historyPersist = doc->undoHistorySettings->persist;
            }
        }
        parsed.session = std::move(session);
    }
    if (loaded.recovery)
        parsed.fromRecovery = true;
    return parsed;
}

Expected<AppController::ParsedProject> AppController::parseProjectJson(const QJsonObject &root)
{
    return parseProjectJson(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

void AppController::applyParsedProject(ParsedProject parsed)
{
    const ParsedSession *session = parsed.session ? &*parsed.session : nullptr;

    resetSessionState();
    m_projectFile->openPackages(parsed.project);
    m_projectFile->takeLoadOutcome(std::move(parsed.preserved), parsed.report);
    m_project = std::move(parsed.project);

    // Stickers moved out of the QRC and into an addon, so projects saved before that store paths
    // like ":/qt/qml/Drift/resources/stickers/grinning.png" that no longer resolve. Repoint them
    // at the installed pack; a sticker with no installed pack keeps its old path and simply fails
    // to load, which is the same outcome as a missing media file.
    //
    // Media that travelled inside the bundle now lives in this machine's extraction directory, so
    // the saved absolute paths have to be repointed before anything probes them. Same class of
    // fix-up as the two migrations around it.
    //
    // Emoji clips point at a raster in this machine's app data cache, which a project opened
    // elsewhere will not have. The glyph sequence is what was saved, so re-derive the path — the
    // render is cached, and without the font addon it comes back empty and the clip fails to load
    // like any other missing file.
    //
    // Undo history states are full projects and get the same treatment, once per distinct state.
    const QHash<QString, QString> pathRemap = m_projectFile->pendingPathRemap();
    m_projectFile->pendingPathRemap().clear();
    const auto migrate = [&pathRemap](drift::Project &project) {
        for (drift::MediaAsset &asset : project.assets()) {
            const QString migrated = resolveLegacyStickerPath(asset.path);
            if (!migrated.isEmpty())
                asset.path = migrated;
        }
        ProjectFileController::remapPaths(project, pathRemap);
        project.forEachTrackList([&](QList<drift::Track> &tracks) {
            for (drift::Track &track : tracks) {
                for (drift::Clip &clip : track.clips) {
                    if (clip.emoji.isEmpty())
                        continue;
                    const QString path = emojiImagePath(clip.emoji);
                    if (path.isEmpty())
                        continue;
                    clip.path = path;
                    clip.thumbnailPath = path;
                    clip.filmstripPath = path;
                }
            }
        });
    };
    if (!pathRemap.isEmpty())
        m_filmstripTiles.clear();
    migrate(m_project);
    if (parsed.history) {
        for (drift::Project &state : parsed.history->states)
            migrate(state);
    }

    m_stabilize->migrateLegacyClips();

    if (m_assetLibrary)
        m_assetLibrary->setProject(&m_project, true);
    m_bin->folderModel()->setProject(&m_project);
    m_bin->setCurrentFolderId(QString());

    m_projectFile->rehydrateMissingSources();

    m_projectFile->reportMissingCatalogEntries();

    setPlaying(false);
    m_snapEnabled = session ? session->snapEnabled : true;
    m_rippleEnabled = session ? session->rippleEnabled : false;
    m_allowClipOverlap = session ? session->allowClipOverlap : false;

    if (session && session->mediaViewMode)
        setMediaViewMode(*session->mediaViewMode);

    if (session && session->loopWorkArea)
        setLoopWorkAreaEnabled(*session->loopWorkArea);
    else
        m_playback.setLoopWorkArea(m_loopWorkAreaEnabled);

    // Projects from before guides were saved keep whatever the session had.
    if (session && session->guidesPresent) {
        m_preview->restoreGuidesEnabled(session->guidesEnabled);
        m_projectGuideSets.clear();
        for (const drift::GuideSet &set : session->guideSets) {
            if (!set.id.isEmpty())
                m_projectGuideSets.append(set);
        }
        m_activeGuideSets.clear();
        for (const QString &id : session->guidesActive) {
            if (findGuideSet(id) && !m_activeGuideSets.contains(id))
                m_activeGuideSets.append(id);
        }
    }

    if (session && session->hasPlayhead)
        setPlayheadUs(session->playheadUs);
    else
        setPlayheadSeconds(0);

    restoreFilmstripsAfterLoad();
    // Face Swap landmarks are derived from the photo and deliberately not bundled, so a project
    // opened anywhere but where it was made has none. Re-derive them in the background; the
    // effect renders pass-through until each lands.
    m_faces->ingestSwapSourcesInProject();
    m_playback.setProject(&m_project);
    m_undoStack.clear();
    // With history kept per session (or off), a history saved earlier is not brought back: it
    // would only be dropped on the next save, after costing the memory this setting avoids. A
    // recovery file's history is the crashed session's own, so "session" restores it.
    {
        // Before the history itself: the project's own setting decides whether it is restored.
        m_projectHistorySteps = session && session->historySteps ? *session->historySteps : kProjectHistoryUnset;
        m_projectHistoryPersist = session && session->historyPersist ? (*session->historyPersist ? 1 : 0) : -1;
    }
    const bool restoreHistory =
        parsed.fromRecovery ? undoHistoryCap() != 0 : persistsUndoHistory();
    if (parsed.history && restoreHistory) {
        const drift::Project loaded = m_project;
        QList<drift::HistoryStatePtr> states;
        states.reserve(parsed.history->states.size());
        for (drift::Project &state : parsed.history->states)
            states.append(std::make_shared<const drift::HistoryState>(std::move(state)));
        {
            const QSignalBlocker blocker(&m_undoStack);
            for (const drift::HistoryStep &step : std::as_const(parsed.history->steps)) {
                auto *command = new drift::ProjectSnapshotCommand(
                    &m_project, states.at(step.before), states.at(step.after), step.text);
                command->adoptApplied();
                m_undoStack.push(command);
            }
            m_undoStack.setIndex(parsed.history->index);
        }
        m_project = loaded;
        // Signals were blocked while it was rebuilt, so the limit is applied here.
        scheduleUndoHistoryTrim();
    }
    emit undoHistoryChanged();
    emit undoStackChanged();
    clearSelection();
    m_projectFile->setDirty(false);
    m_projectFile->sweepBrushMattes();
    emit snapEnabledChanged();
    emit rippleEnabledChanged();
    emit allowClipOverlapChanged();
    notifyTracksChanged();
    emit sequenceTabsChanged();
    emit bookmarksChanged();
    emit workAreaChanged();
    emit m_projectFile->projectNameChanged();
    emit m_projectFile->projectMetadataChanged();
    emit m_projectFile->backgroundChanged();
    emit guidesChanged();
}


void AppController::releaseTransientCaches()
{
    ClipReaderPool::instance().releaseAll();
    FrameCompositor::clearStillImageCache();
    drift::text::clearLayoutCache();
#ifdef DRIFT_WITH_SKIA
    drift::skia::clearTextGeometryCache();
#endif
    // Uploaded textures and the FBO pool, without tearing the context down. Runs on the GL thread
    // and blocks, which is what makes it safe from here; it returns without creating a context if
    // GL was never brought up at all.
    drift::gl::runtime().releaseCaches();
}


namespace {

// The engine's settings fields are the dialog's, with the fps clamp Exporter::settingsFromMap
// applies to a map: a nonsensical rate falls back to the project rate.
ExportSettings exportSettingsOf(const drift::ExportOptions &o)
{
    ExportSettings s;
    s.targetHeight = o.targetHeight;
    s.fpsNum = o.fpsNum;
    s.fpsDen = o.fpsDen;
    if (s.fpsNum <= 0 || s.fpsDen <= 0) {
        s.fpsNum = 0;
        s.fpsDen = 1;
    } else if (static_cast<int64_t>(s.fpsNum) > static_cast<int64_t>(kMaxExportFps) * s.fpsDen) {
        s.fpsNum = kMaxExportFps;
        s.fpsDen = 1;
    }
    s.videoCodecId = o.videoCodecId;
    s.rateControl = o.rateControl;
    s.crf = o.crf;
    s.videoBitrateKbps = o.videoBitrateKbps;
    s.videoPreset = o.videoPreset;
    s.audioCodecId = o.audioCodecId;
    s.audioBitrateKbps = o.audioBitrateKbps;
    s.audioOnly = o.audioOnly;
    s.gifExport = o.gifExport;
    s.metadataTitle = o.metadataTitle;
    s.metadataArtist = o.metadataArtist;
    s.metadataAlbum = o.metadataAlbum;
    s.metadataComment = o.metadataComment;
    s.startUs = o.startUs;
    s.endUs = o.endUs;
    s.embedChapters = o.embedChapters;
    return s;
}

} // namespace

QList<drift::ExportPreset> AppController::exportPresets() const
{
    QList<drift::ExportPreset> out;
    for (const ExportScalePreset &preset : Exporter::scalePresets()) {
        drift::ExportPreset item;
        item.id = preset.id;
        item.label = preset.label;
        out.append(item);
    }
    return out;
}

QList<drift::ExportScaleOption> AppController::exportScaleOptions() const
{
    QList<drift::ExportScaleOption> out;
    for (const QVariant &v : Exporter::scaleOptions(m_project.width(), m_project.height())) {
        const QVariantMap m = v.toMap();
        drift::ExportScaleOption item;
        item.id = m.value(QStringLiteral("id")).toString();
        item.label = m.value(QStringLiteral("label")).toString();
        item.targetHeight = m.value(QStringLiteral("targetHeight")).toInt();
        item.width = m.value(QStringLiteral("width")).toInt();
        item.height = m.value(QStringLiteral("height")).toInt();
        item.videoBitrateKbps = m.value(QStringLiteral("videoBitrateKbps")).toInt();
        out.append(item);
    }
    return out;
}

QList<drift::ExportFrameRateOption> AppController::exportFrameRateOptions() const
{
    QList<drift::ExportFrameRateOption> out;
    for (const QVariant &v : Exporter::frameRateOptions(m_project.fps())) {
        const QVariantMap m = v.toMap();
        drift::ExportFrameRateOption item;
        item.id = m.value(QStringLiteral("id")).toString();
        item.label = m.value(QStringLiteral("label")).toString();
        item.fpsNum = m.value(QStringLiteral("fpsNum")).toInt();
        item.fpsDen = m.value(QStringLiteral("fpsDen")).toInt();
        out.append(item);
    }
    return out;
}

QList<drift::ExportVideoCodec> AppController::exportVideoCodecs() const
{
    QList<drift::ExportVideoCodec> out;
    for (const QVariant &v : Exporter::videoCodecs()) {
        const QVariantMap m = v.toMap();
        drift::ExportVideoCodec item;
        item.id = m.value(QStringLiteral("id")).toString();
        item.label = m.value(QStringLiteral("label")).toString();
        item.available = m.value(QStringLiteral("available")).toBool();
        item.hardware = m.value(QStringLiteral("hardware")).toBool();
        item.encoderName = m.value(QStringLiteral("encoderName")).toString();
        item.supportsCrf = m.value(QStringLiteral("supportsCrf")).toBool();
        item.supportsBitrate = m.value(QStringLiteral("supportsBitrate")).toBool();
        item.lossless = m.value(QStringLiteral("lossless")).toBool();
        item.supportsPreset = m.value(QStringLiteral("supportsPreset")).toBool();
        item.presets = m.value(QStringLiteral("presets")).toStringList();
        item.defaultPreset = m.value(QStringLiteral("defaultPreset")).toString();
        item.defaultCrf = m.value(QStringLiteral("defaultCrf")).toInt();
        item.container = m.value(QStringLiteral("container")).toString();
        item.hasAlpha = m.value(QStringLiteral("hasAlpha")).toBool();
        out.append(item);
    }
    return out;
}

QList<drift::ExportAudioCodec> AppController::exportAudioCodecs() const
{
    QList<drift::ExportAudioCodec> out;
    for (const QVariant &v : Exporter::audioCodecs()) {
        const QVariantMap m = v.toMap();
        drift::ExportAudioCodec item;
        item.id = m.value(QStringLiteral("id")).toString();
        item.label = m.value(QStringLiteral("label")).toString();
        item.available = m.value(QStringLiteral("available")).toBool();
        item.lossless = m.value(QStringLiteral("lossless")).toBool();
        item.container = m.value(QStringLiteral("container")).toString();
        out.append(item);
    }
    return out;
}

bool AppController::exportGifAvailable() const
{
    return Exporter::gifAvailable();
}

drift::ExportSizeForecast AppController::estimateExportSize(const drift::ExportOptions &settings) const
{
    const ExportSettings s = exportSettingsOf(settings);
    const QSize size = Exporter::scaledSize(m_project.width(), m_project.height(), s.targetHeight);
    const double fps = s.fpsNum > 0 && s.fpsDen > 0 ? static_cast<double>(s.fpsNum) / s.fpsDen : m_project.fps();
    drift::TimeUs durationUs = 0;
    if (settings.sequenceId == m_project.activeSequenceId()) {
        durationUs = renderedDurationUs(m_project, s);
    } else {
        // Another timeline than the open one. The dialog re-evaluates this on every edit, so the
        // range is clamped to that timeline's length here instead of resolving it on a project copy.
        const drift::TimeUs total = m_project.sequenceDurationUs(settings.sequenceId);
        const drift::TimeUs end = s.endUs > 0 ? qMin(s.endUs, total) : total;
        durationUs = end > s.startUs ? end - s.startUs : total;
    }
    const double seconds = static_cast<double>(durationUs) / 1e6;
    const ExportSizeEstimate e = Exporter::estimateSize(s, size.width(), size.height(), fps, seconds);
    drift::ExportSizeForecast out;
    out.bytes = e.bytes;
    out.approximate = e.approximate;
    return out;
}

drift::ExportOptions AppController::exportDefaultSettings() const
{
    const ExportSettings s = Exporter::defaultSettings();
    drift::ExportOptions o;
    o.targetHeight = s.targetHeight;
    o.fpsNum = s.fpsNum;
    o.fpsDen = s.fpsDen;
    o.videoCodecId = s.videoCodecId;
    o.rateControl = s.rateControl;
    o.crf = s.crf;
    o.videoBitrateKbps = s.videoBitrateKbps;
    o.videoPreset = s.videoPreset;
    o.audioCodecId = s.audioCodecId;
    o.audioBitrateKbps = s.audioBitrateKbps;
    o.audioOnly = s.audioOnly;
    o.gifExport = s.gifExport;
    return o;
}

bool AppController::hasLastExportSettings() const
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("export"));
    return settings.contains(QStringLiteral("videoCodecId"))
           || settings.contains(QStringLiteral("audioCodecId"))
           || settings.contains(QStringLiteral("scaleId"));
}

drift::ExportOptions AppController::lastExportSettings() const
{
    // A relaunch re-parses the INI and hands every value back as a QString, so the
    // types have to be restored here. QML sees these directly, and in JavaScript the
    // string "false" is truthy — an untyped audioOnly would put the export dialog in
    // audio mode on every launch after the first.
    drift::ExportOptions out = exportDefaultSettings();
    QSettings settings;
    settings.beginGroup(QStringLiteral("export"));
    const auto takeString = [&](const QString &key, QString &field) {
        if (settings.contains(key))
            field = settings.value(key).toString();
    };
    const auto takeInt = [&](const QString &key, int &field) {
        if (settings.contains(key))
            field = settings.value(key).toInt();
    };
    const auto takeBool = [&](const QString &key, bool &field) {
        if (settings.contains(key))
            field = settings.value(key).toBool();
    };
    takeString(QStringLiteral("scaleId"), out.scaleId);
    takeInt(QStringLiteral("targetHeight"), out.targetHeight);
    takeInt(QStringLiteral("fpsNum"), out.fpsNum);
    takeInt(QStringLiteral("fpsDen"), out.fpsDen);
    takeString(QStringLiteral("videoCodecId"), out.videoCodecId);
    takeString(QStringLiteral("rateControl"), out.rateControl);
    takeInt(QStringLiteral("crf"), out.crf);
    takeInt(QStringLiteral("videoBitrateKbps"), out.videoBitrateKbps);
    takeString(QStringLiteral("videoPreset"), out.videoPreset);
    takeString(QStringLiteral("audioCodecId"), out.audioCodecId);
    takeInt(QStringLiteral("audioBitrateKbps"), out.audioBitrateKbps);
    takeBool(QStringLiteral("audioOnly"), out.audioOnly);
    takeBool(QStringLiteral("gifExport"), out.gifExport);
    takeBool(QStringLiteral("exportWorkAreaOnly"), out.exportWorkAreaOnly);
    takeBool(QStringLiteral("embedChapters"), out.embedChapters);
    return out;
}

QString AppController::lastExportFolder() const
{
    const QString folder = QSettings().value(QStringLiteral("export/lastFolder")).toString();
    if (folder.isEmpty() || !QDir(folder).exists())
        return {};
    return folder;
}

void AppController::rememberExportChoice(const QString &outputPath, const drift::ExportOptions &settings)
{
    QSettings store;
    if (!outputPath.isEmpty()) {
        const QFileInfo info(outputPath);
        const QString folder = info.absolutePath();
        if (!folder.isEmpty() && QDir(folder).exists())
            store.setValue(QStringLiteral("export/lastFolder"), folder);
    }

    store.beginGroup(QStringLiteral("export"));
    store.setValue(QStringLiteral("scaleId"), settings.scaleId);
    store.setValue(QStringLiteral("targetHeight"), settings.targetHeight);
    store.setValue(QStringLiteral("fpsNum"), settings.fpsNum);
    store.setValue(QStringLiteral("fpsDen"), settings.fpsDen);
    store.setValue(QStringLiteral("videoCodecId"), settings.videoCodecId);
    store.setValue(QStringLiteral("rateControl"), settings.rateControl);
    store.setValue(QStringLiteral("crf"), settings.crf);
    store.setValue(QStringLiteral("videoBitrateKbps"), settings.videoBitrateKbps);
    store.setValue(QStringLiteral("videoPreset"), settings.videoPreset);
    store.setValue(QStringLiteral("audioCodecId"), settings.audioCodecId);
    store.setValue(QStringLiteral("audioBitrateKbps"), settings.audioBitrateKbps);
    store.setValue(QStringLiteral("audioOnly"), settings.audioOnly);
    store.setValue(QStringLiteral("gifExport"), settings.gifExport);
    store.setValue(QStringLiteral("exportWorkAreaOnly"), settings.exportWorkAreaOnly);
    store.setValue(QStringLiteral("embedChapters"), settings.embedChapters);
    store.endGroup();
}

QString AppController::exportPreferredAudioOnlyContainer(const QString &audioCodecId) const
{
    return Exporter::preferredAudioOnlyContainer(audioCodecId);
}

QString AppController::exportPreferredContainer(const QString &videoCodecId,
                                                const QString &audioCodecId) const
{
    return Exporter::preferredContainer(videoCodecId, audioCodecId);
}

QStringList AppController::exportSaveFilters(const QString &container, bool audioOnly) const
{
    return Exporter::saveFilters(container, audioOnly);
}

QString AppController::exportDefaultSuffix(const QString &container, bool audioOnly) const
{
    return Exporter::defaultSuffix(container, audioOnly);
}

double AppController::exportProgress() const
{
    return m_exportProgress;
}

QByteArray AppController::exportSnapshotJson() const
{
    // The render queue copies the project's packages along with this.
    m_sceneGraph->flush();
    return QJsonDocument(m_project.exportView({}).toJson()).toJson(QJsonDocument::Compact);
}

void AppController::cancelExport()
{
    if (m_exportInProgress)
        m_exportCancel.storeRelaxed(1);
}

void AppController::exportProject(const QUrl &outputUrl)
{
    exportWithSettings(outputUrl, exportDefaultSettings());
}

void AppController::exportCurrentFrame(const QUrl &outputUrl)
{
    captureCurrentFrame(outputUrl, false);
}

void AppController::copyCurrentFrame()
{
    captureCurrentFrame({}, true);
}

void AppController::captureCurrentFrame(const QUrl &outputUrl, bool copyToClipboard)
{
    if (m_exportInProgress || m_imageExportInProgress) {
        setLastMessage(tr("Another export is already in progress"), QStringLiteral("warning"));
        return;
    }

    m_sceneGraph->flush(); // before the check: it can find that files were changed outside Drift
    if (ProceduralPackageStore::drawsWithheldCode(m_project.exportView(m_project.activeSequenceId()), m_playheadUs,
                                                  m_playheadUs + 1)) {
        m_projectFile->showSceneCodeNotice();
        setLastMessage(Exporter::sceneCodeMessage(), QStringLiteral("error"));
        emit imageExportFinished(false);
        return;
    }

    QString outputPath;
    bool disposable = false;
    if (!copyToClipboard) {
        outputPath = writeTargetPath(outputUrl, QStringLiteral("png"));
        if (outputPath.isEmpty()) {
            const QString problem = exportTargetProblem(outputUrl, outputPath);
            setLastMessage(problem.isEmpty() ? tr("That save location isn’t valid") : problem,
                           QStringLiteral("error"));
            emit imageExportFinished(false);
            return;
        }
        disposable = writeTargetIsDisposable(outputUrl);
        // The chosen location, not the staging file, as for a video export.
#ifdef Q_OS_ANDROID
        const QString chosenPath = AndroidUri::filePath(outputUrl);
#else
        const QString &chosenPath = outputPath;
#endif
        const QFileInfo chosen(chosenPath);
        if (!chosenPath.isEmpty() && chosen.absoluteDir().exists())
            QSettings().setValue(QStringLiteral("export/lastFolder"), chosen.absolutePath());
    }

    setPlaying(false);
    m_imageExportInProgress = true;
    emit imageExportInProgressChanged();
    setLastMessage(copyToClipboard ? tr("Copying current frame…") : tr("Saving current frame…"));

    const drift::TimeUs playheadUs = m_playheadUs;
    // The timeline on screen (an open composite included), seen as an export sees it: review
    // tracks marked excludeFromExport stay out of the image.
    const auto snapshot = std::make_shared<const drift::Project>(
        m_project.exportView(m_project.activeSequenceId()).detachedCopy());
    m_exportFuture = QtConcurrent::run(
        [this, snapshot, playheadUs, outputPath, outputUrl, disposable, copyToClipboard]() {
            QString error = copyToClipboard ? QString() : exportTargetProblem(outputUrl, outputPath);
            QImage frame;
            if (error.isEmpty()) {
                FrameCompositor compositor;
                compositor.setProject(snapshot.get());
                FrameCompositor::RenderOptions options;
                options.exporting = true;
                frame = compositor.compositeAt(playheadUs, options);
                if (frame.isNull())
                    error = tr("Couldn’t render the current frame");
            }
            bool ok = error.isEmpty();
            QByteArray png;
            if (ok && copyToClipboard) {
                QBuffer buffer(&png);
                ok = buffer.open(QIODevice::WriteOnly) && frame.save(&buffer, "PNG");
                if (!ok)
                    error = tr("Couldn’t encode the current frame");
            } else if (ok) {
                QSaveFile file(outputPath);
                ok = file.open(QIODevice::WriteOnly) && frame.save(&file, "PNG") && file.commit();
                if (!ok)
                    error = file.errorString();
                if (ok) {
                    const auto committed = commitWriteTarget(outputPath, outputUrl, {});
                    ok = committed.has_value();
                    if (!committed)
                        error = committed.error();
                }
            }
            if (!ok && !copyToClipboard)
                discardWriteTarget(outputPath, outputUrl, disposable);

            QMetaObject::invokeMethod(
                this,
                [this, ok, error, frame, png, copyToClipboard]() {
                    if (ok && copyToClipboard) {
                        auto *data = new QMimeData;
                        data->setImageData(frame);
                        data->setData(QStringLiteral("image/png"), png);
                        QGuiApplication::clipboard()->setMimeData(data);
                    }
                    m_imageExportInProgress = false;
                    emit imageExportInProgressChanged();
                    if (ok) {
                        setLastMessage(copyToClipboard
                                           ? tr("Copied %1 × %2 frame").arg(frame.width()).arg(frame.height())
                                           : tr("Saved %1 × %2 frame").arg(frame.width()).arg(frame.height()),
                                       QStringLiteral("success"));
                    } else {
                        setLastMessage(error.isEmpty() ? tr("Current frame export failed") : error,
                                       QStringLiteral("error"));
                    }
                    emit imageExportFinished(ok);
                },
                Qt::QueuedConnection);
        });
}

void AppController::exportWithPreset(const QUrl &outputUrl, const QString &presetId, const QString &bakes)
{
    drift::ExportOptions options = exportDefaultSettings();
    if (const ExportScalePreset *preset = Exporter::scalePresetById(presetId)) {
        options.scaleId = preset->id;
        options.targetHeight = preset->targetHeight;
        options.videoBitrateKbps = preset->videoBitrateKbps;
    }
    if (!bakes.isEmpty())
        options.bakes = bakes;
    exportWithSettings(outputUrl, options);
}

QList<QPair<drift::TimeUs, drift::TimeUs>> AppController::exportReviewSpans() const
{
    // A bake there has a review track burnt in.
    QList<QPair<drift::TimeUs, drift::TimeUs>> reviewSpans;
    if (m_project.hasExportExcludedTracks()) {
        for (const drift::Track &track : m_project.rootTracks()) {
            for (const drift::Clip &clip : track.clips) {
                bool review = track.excludeFromExport;
                if (!review && clip.type == drift::ClipType::Composite) {
                    for (const drift::Track &inner : m_project.sequenceTracks(clip.sequenceId))
                        review = review || inner.excludeFromExport;
                }
                if (!review)
                    continue;
                // A transition draws the clip up to its duration past its own edges.
                drift::TimeUs pad = 0;
                for (const drift::Transition &transition : track.transitions) {
                    if (transition.fromClipId == clip.id || transition.toClipId == clip.id)
                        pad = qMax(pad, transition.durationUs);
                }
                reviewSpans.append({clip.timelineStart - pad, clip.timelineEnd() + pad});
            }
        }
    }
    return reviewSpans;
}

bool AppController::exportNeedsSceneCode(const drift::ExportOptions &settings) const
{
    if (withheldProcedurals().isEmpty() || !m_project.hasSequence(settings.sequenceId))
        return false;
    return Exporter::needsSceneCode(m_project.exportView(settings.sequenceId), exportSettingsOf(settings));
}

void AppController::exportWithSettings(const QUrl &outputUrl, const drift::ExportOptions &settings,
                                       bool rememberChoice)
{
    if (!m_project.hasSequence(settings.sequenceId)) {
        setLastMessage(tr("The timeline to export is no longer in the project"), QStringLiteral("error"));
        emit exportFinished(false);
        return;
    }

    m_sceneGraph->flush(); // before the check: it can find that files were changed outside Drift
    if (exportNeedsSceneCode(settings)) {
        m_projectFile->showSceneCodeNotice();
        setLastMessage(Exporter::sceneCodeMessage(), QStringLiteral("error"));
        emit exportFinished(false);
        return;
    }

    ExportSettings exportSettings = exportSettingsOf(settings);
    // "bakes": "all" (default) | "fresh" (skip stale bakes) | "none"; useBakes false is "none".
    // Bakes and their review spans are cut from the main timeline, so another one renders live.
    const QString bakeMode =
        settings.useBakes && settings.sequenceId.isEmpty() ? settings.bakes : QStringLiteral("none");
    exportSettings.useBakes = bakeMode != QLatin1String("none");
    if (exportSettings.useBakes) {
        exportSettings.bakes = m_bakes->exportPool(bakeMode != QLatin1String("fresh"), exportReviewSpans());
    }

    // The muxer is chosen from the output file's extension, and a created document's URI has
    // none — so the staging file the encoder writes is given the one the settings imply.
    const QString container =
        exportSettings.gifExport
            ? QStringLiteral("gif")
            : exportSettings.audioOnly
                  ? Exporter::preferredAudioOnlyContainer(exportSettings.audioCodecId)
                  : Exporter::preferredContainer(exportSettings.videoCodecId, exportSettings.audioCodecId);
    const QString outputPath =
        writeTargetPath(outputUrl, Exporter::defaultSuffix(container, exportSettings.audioOnly));
    if (outputPath.isEmpty()) {
        const QString problem = exportTargetProblem(outputUrl, outputPath);
        setLastMessage(problem.isEmpty() ? tr("That save location isn’t valid") : problem,
                       QStringLiteral("error"));
        emit exportFinished(false);
        return;
    }

    if (m_exportInProgress || m_imageExportInProgress) {
        setLastMessage(tr("Export already in progress"), QStringLiteral("warning"));
        return;
    }

    // The chosen location, not the staging file: remembering the latter would point the next
    // export dialog at this app's cache.
    if (rememberChoice) {
#ifdef Q_OS_ANDROID
        rememberExportChoice(AndroidUri::filePath(outputUrl), settings);
#else
        rememberExportChoice(outputPath, settings);
#endif
    }

    // Stop playback so the decode pool isn't driven from two threads at once.
    setPlaying(false);

    m_exportCancel.storeRelaxed(0);
    m_exportProgress = 0.0;
    emit exportProgressChanged();
    m_exportInProgress = true;
    m_exportByAgent = m_exportRequestedByAgent;
    m_exportAudioOnly = exportSettings.audioOnly && !exportSettings.gifExport;
#ifndef Q_OS_ANDROID
    m_lastExportUrl.clear();
#endif
    emit exportInProgressChanged();
    setLastMessage(tr("Exporting…"));

    // Snapshot the project so edits during export can't race the encoder. The timeline is the
    // one the settings name, whichever tab is open.
    // Review tracks (excludeFromExport) are hidden and muted in what gets rendered.
    const drift::Project snapshot = m_project.exportView(settings.sequenceId);

    const bool disposable = writeTargetIsDisposable(outputUrl);

    m_exportFuture = QtConcurrent::run([this, snapshot, exportSettings, outputPath, outputUrl, disposable]() {
        // Spans the encode *and* the copy into the user's document. Exporter::run takes its own
        // hold, but that one ends when run() returns — and the commit below is the phase that
        // would otherwise lose a multi-minute render to a screen that idled out mid-copy. The
        // holds are refcounted, so the inner one nests without restarting the service.
        Exporter::BackgroundHold hold(QStringLiteral("Exporting"), /*cancellable=*/true);
        QString error;
        const auto report = [this](double fraction) {
            QMetaObject::invokeMethod(
                this,
                [this, fraction]() {
                    m_exportProgress = fraction;
                    emit exportProgressChanged();
                },
                Qt::QueuedConnection);
            // Either route into the same stop: the in-app Cancel button sets m_exportCancel, the
            // notification's action sets the service flag.
            return m_exportCancel.loadRelaxed() == 0 && !Exporter::BackgroundHold::cancelRequested();
        };
        // On the worker: probing a disconnected network share can block for many seconds.
        error = exportTargetProblem(outputUrl, outputPath);
        bool ok = error.isEmpty();
        if (ok) {
            const auto exported = Exporter::run(snapshot, exportSettings, outputPath, report);
            ok = exported.has_value();
            if (!ok)
                error = exported.error();
        }
        // Before the commit: on Android the staged file is gone once it has been streamed out.
        const qint64 sizeBytes = ok ? QFileInfo(outputPath).size() : 0;
        // Android: the encoder needs a real file, and the document the user picked is only
        // reachable through the resolver, so the finished encode is streamed into it — the bar
        // runs a second time for that, and cancel still lands.
        if (ok) {
            const auto committed = commitWriteTarget(
                outputPath, outputUrl,
                [&report](qint64 done, qint64 total) {
                    const double fraction = total > 0 ? double(done) / double(total) : 0.0;
                    Exporter::BackgroundHold::setPercent(static_cast<int>(fraction * 100.0));
                    return report(fraction);
                });
            ok = committed.has_value();
            if (!committed)
                error = committed.error();
        }
        // An empty document is one this export created through the save picker: without disposing
        // of it a cancel at 5% leaves a 0-byte file the user's gallery shows as a video. A document
        // that already had bytes is one the user chose to replace, and a cancel never reached it.
        if (!ok)
            discardWriteTarget(outputPath, outputUrl, disposable);

        QString thumbnail;
        if (ok) {
            const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
            const QString hash =
                QString::fromLatin1(QCryptographicHash::hash(outputUrl.toString().toUtf8(),
                                                             QCryptographicHash::Sha1).toHex().left(16));
            const QString thumbPath = QDir(base).filePath(QStringLiteral("thumbs/export-%1.jpg").arg(hash));
            FrameCompositor compositor;
            compositor.setProject(&snapshot);
            QImage frame = compositor.compositeAt(0);
            if (!frame.isNull()) {
                if (frame.width() > 320)
                    frame = frame.scaledToWidth(320, Qt::SmoothTransformation);
                QDir().mkpath(QFileInfo(thumbPath).absolutePath());
                if (frame.convertToFormat(QImage::Format_RGB32).save(thumbPath, "JPEG", 85))
                    thumbnail = thumbPath;
            }
        }
        // What was rendered, by the rule the export itself used: hidden tracks (review tracks among
        // them) and audio the mixer drops don't stretch it, and an explicit range is honoured.
        const double durationSeconds = drift::usToSeconds(renderedDurationUs(snapshot, exportSettings));

        QMetaObject::invokeMethod(
            this,
            [this, ok, error, outputUrl, sizeBytes, thumbnail, durationSeconds]() {
                m_exportInProgress = false;
                m_exportProgress = ok ? 1.0 : 0.0;
                if (ok)
                    recordExport(outputUrl, durationSeconds, sizeBytes, thumbnail);
                m_lastExportUrl = ok ? outputUrl : QUrl();
#ifdef Q_OS_ANDROID
                m_lastExportName = ok ? exportDisplayName(outputUrl) : QString();
                emit canShareExportChanged();
#endif
                emit exportProgressChanged();
                emit exportInProgressChanged();
                const bool cancelled = error == QLatin1String("Export cancelled")
                                       || error == QLatin1String("Cancelled");
                const QString severity = ok          ? QStringLiteral("success")
                                         : cancelled ? QStringLiteral("info")
                                                     : QStringLiteral("error");
                setLastMessage(ok ? tr("Export complete")
                                  : error.isEmpty() ? tr("Export failed") : error,
                               severity);
                emit exportFinished(ok);
            },
            Qt::QueuedConnection);
    });
}

void AppController::recordExport(const QUrl &url, double durationSeconds, qint64 sizeBytes,
                                 const QString &thumbnail)
{
    const QString uri = url.toString();
    const QString name = exportDisplayName(url);
    QSettings settings;
    QVariantList history = settings.value(QStringLiteral("exports/history")).toList();
    for (qsizetype i = history.size() - 1; i >= 0; --i) {
        if (history.at(i).toMap().value(QStringLiteral("uri")).toString() == uri)
            history.removeAt(i);
    }
    history.prepend(QVariantMap{
        {QStringLiteral("uri"), uri},
        {QStringLiteral("name"), name},
        {QStringLiteral("created"), QDateTime::currentDateTime().toString(Qt::ISODate)},
        {QStringLiteral("durationSeconds"), durationSeconds},
        {QStringLiteral("sizeBytes"), sizeBytes},
        {QStringLiteral("mime"),
         QMimeDatabase().mimeTypeForFile(name, QMimeDatabase::MatchExtension).name()},
        {QStringLiteral("thumbnail"), thumbnail.isEmpty() ? QString() : QUrl::fromLocalFile(thumbnail).toString()},
    });
    while (history.size() > 100)
        history.removeLast();
    settings.setValue(QStringLiteral("exports/history"), history);
    emit exportHistoryChanged();
}

QList<drift::ExportHistoryEntry> AppController::exportHistory() const
{
    const QVariantList history = QSettings().value(QStringLiteral("exports/history")).toList();
    QList<drift::ExportHistoryEntry> out;
    for (const QVariant &entry : history) {
        const QVariantMap map = entry.toMap();
        const QUrl url(map.value(QStringLiteral("uri")).toString());
        bool exists;
#ifdef Q_OS_ANDROID
        if (AndroidUri::isContentUri(url))
            exists = AndroidUri::openForRead(url) != nullptr;
        else
#endif
            exists = QFileInfo::exists(url.toLocalFile());
        if (!exists)
            continue;
        drift::ExportHistoryEntry item;
        item.uri = map.value(QStringLiteral("uri")).toString();
        item.name = map.value(QStringLiteral("name")).toString();
        item.created = map.value(QStringLiteral("created")).toString();
        item.durationSeconds = map.value(QStringLiteral("durationSeconds")).toDouble();
        item.sizeBytes = map.value(QStringLiteral("sizeBytes")).toLongLong();
        item.mime = map.value(QStringLiteral("mime")).toString();
        item.thumbnail = map.value(QStringLiteral("thumbnail")).toString();
        const QString thumb = QUrl(item.thumbnail).toLocalFile();
        if (!thumb.isEmpty() && !QFileInfo::exists(thumb))
            item.thumbnail.clear();
        out.append(item);
    }
    return out;
}

void AppController::removeExport(const QString &uri)
{
    QSettings settings;
    QVariantList history = settings.value(QStringLiteral("exports/history")).toList();
    bool removed = false;
    for (qsizetype i = history.size() - 1; i >= 0; --i) {
        const QVariantMap map = history.at(i).toMap();
        if (map.value(QStringLiteral("uri")).toString() != uri)
            continue;
        const QString thumb = QUrl(map.value(QStringLiteral("thumbnail")).toString()).toLocalFile();
        if (!thumb.isEmpty())
            QFile::remove(thumb);
        history.removeAt(i);
        removed = true;
    }
    if (!removed)
        return;
    settings.setValue(QStringLiteral("exports/history"), history);
    emit exportHistoryChanged();
}

void AppController::openExportedFile(const QString &uri, bool share)
{
    const QUrl source(uri);
    if (source.isEmpty())
        return;
#ifdef Q_OS_ANDROID
    if (m_sharingExport)
        return;
    m_sharingExport = true;
    emit canShareExportChanged();
    setLastMessage(share ? tr("Getting your video ready to share…") : tr("Opening your video…"));

    const QString name = exportDisplayName(source);
    (void)QtConcurrent::run([this, source, name, share]() {
        Exporter::BackgroundHold hold(QStringLiteral("Preparing to share"));
        const auto result = Exporter::publishToGallery(source, name);
        const QUrl published = result.value_or(QUrl());
        const QString error = result ? QString() : result.error();
        QMetaObject::invokeMethod(
            this,
            [this, published, error, share]() {
                m_sharingExport = false;
                emit canShareExportChanged();
                if (published.isEmpty()) {
                    setLastMessage(error, QStringLiteral("error"));
                    return;
                }
                const bool opened = share ? FileDialogs().shareFile(published) : FileDialogs().viewFile(published);
                if (!opened)
                    setLastMessage(share ? tr("Nothing on this device can share that file")
                                         : tr("Nothing on this device can play that file"),
                                   QStringLiteral("error"));
            },
            Qt::QueuedConnection);
    });
#else
    if (!share && !QDesktopServices::openUrl(source))
        setLastMessage(tr("No app is set up to open this file"), QStringLiteral("warning"));
#endif
}

void AppController::shareFile(const QString &uri)
{
    openExportedFile(uri, true);
}

void AppController::viewFile(const QString &uri)
{
    openExportedFile(uri, false);
}

QUrl AppController::lastLocalExport() const
{
#if defined(Q_OS_ANDROID) || defined(Q_OS_WASM)
    return {};
#else
    return m_lastExportUrl.isLocalFile() ? m_lastExportUrl : QUrl();
#endif
}

void AppController::revealExport(const QUrl &url)
{
    if (!url.isLocalFile())
        return;
    const QFileInfo info(url.toLocalFile());
#if defined(Q_OS_WIN)
    if (info.exists()) {
        QProcess explorer;
        explorer.setProgram(QStringLiteral("explorer.exe"));
        // Explorer requires the path quoted separately from the /select, prefix.
        explorer.setNativeArguments(QStringLiteral("/select,\"%1\"")
                                        .arg(QDir::toNativeSeparators(info.absoluteFilePath())));
        if (explorer.startDetached())
            return;
    }
#elif defined(Q_OS_MACOS)
    if (info.exists()
        && QProcess::startDetached(QStringLiteral("open"), {QStringLiteral("-R"), info.absoluteFilePath()}))
        return;
#endif
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath())))
        setLastMessage(tr("Could not open the export folder"), QStringLiteral("warning"));
}

bool AppController::canShareExport() const
{
#ifdef Q_OS_ANDROID
    return !m_lastExportUrl.isEmpty() && !m_sharingExport;
#else
    return false;
#endif
}

void AppController::saveToGallery(const QString &filePath, const QString &displayName)
{
#ifdef Q_OS_ANDROID
    if (filePath.isEmpty())
        return;

    const QString name = displayName.isEmpty() ? QFileInfo(filePath).fileName() : displayName;
    const QUrl source = QUrl::fromLocalFile(filePath);
    const QString mime = QMimeDatabase().mimeTypeForFile(name, QMimeDatabase::MatchExtension).name();
    const QString location = mime.startsWith(QLatin1String("audio/")) ? QStringLiteral("Music/Drift")
                             : mime.startsWith(QLatin1String("image/"))
                                 ? QStringLiteral("Pictures/Drift")
                                 : QStringLiteral("Movies/Drift");

    (void)QtConcurrent::run([this, source, name, location]() {
        Exporter::BackgroundHold hold(QStringLiteral("Saving to gallery"));
        const auto result = Exporter::publishToGallery(source, name);
        const QUrl published = result.value_or(QUrl());
        const QString error = result ? QString() : result.error();
        const bool ok = !published.isEmpty();
        QMetaObject::invokeMethod(
            this,
            [this, name, ok, location, error]() {
                emit savedToGallery(name, ok, ok ? location : QString(), error);
            },
            Qt::QueuedConnection);
    });
#else
    Q_UNUSED(filePath);
    Q_UNUSED(displayName);
#endif
}

void AppController::playLastExport()
{
#ifdef Q_OS_ANDROID
    if (m_lastExportUrl.isEmpty() || m_sharingExport)
        return;

    m_sharingExport = true;
    emit canShareExportChanged();
    setLastMessage(tr("Opening your video…"));

    const QUrl source = m_lastExportUrl;
    const QString name = m_lastExportName;
    (void)QtConcurrent::run([this, source, name]() {
        Exporter::BackgroundHold hold(QStringLiteral("Preparing to play"));
        const auto result = Exporter::publishToGallery(source, name);
        const QUrl published = result.value_or(QUrl());
        const QString error = result ? QString() : result.error();
        QMetaObject::invokeMethod(
            this,
            [this, published, error]() {
                m_sharingExport = false;
                emit canShareExportChanged();
                if (published.isEmpty()) {
                    setLastMessage(error, QStringLiteral("error"));
                    return;
                }
                if (!FileDialogs().viewFile(published))
                    setLastMessage(tr("Nothing on this device can play that file"),
                                   QStringLiteral("error"));
            },
            Qt::QueuedConnection);
    });
#endif
}

void AppController::shareLastExport()
{
#ifdef Q_OS_ANDROID
    if (m_lastExportUrl.isEmpty() || m_sharingExport)
        return;

    // publishToGallery streams every byte of the export into a MediaStore row, reading it back out
    // of the SAF document the user picked — which can be a cloud provider, so the copy is bounded
    // by the network. Inline, as this used to be, that is an ANR on anything longer than a clip.
    // Only the copy moves: shareFile starts an Activity and has to stay on the GUI thread.
    m_sharingExport = true;
    emit canShareExportChanged();
    setLastMessage(tr("Getting your video ready to share…"));

    const QUrl source = m_lastExportUrl;
    const QString name = m_lastExportName;
    (void)QtConcurrent::run([this, source, name]() {
        Exporter::BackgroundHold hold(QStringLiteral("Preparing to share"));
        const auto result = Exporter::publishToGallery(source, name);
        const QUrl published = result.value_or(QUrl());
        const QString error = result ? QString() : result.error();
        QMetaObject::invokeMethod(
            this,
            [this, published, error]() {
                m_sharingExport = false;
                emit canShareExportChanged();
                if (published.isEmpty()) {
                    setLastMessage(error, QStringLiteral("error"));
                    return;
                }
                if (!FileDialogs().shareFile(published))
                    setLastMessage(tr("Nothing on this device can share that file"),
                                   QStringLiteral("error"));
            },
            Qt::QueuedConnection);
    });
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

drift::DebugInfo AppController::debugInfo() const
{
    return DebugReport::collect();
}

drift::PlaybackDiagnosticsInfo AppController::playbackDiagnostics() const
{
    return PlaybackDiagnostics::collect(*m_playback.stats(), &m_project,
                                        m_playback.displayRefreshRate());
}

void AppController::startPlaybackBenchmark()
{
    if (m_benchmarkRunning.exchange(true))
        return;
    emit playbackBenchmarkRunningChanged();

    // The sweep opens its own readers against the same decoders and GL runtime the preview is
    // using. Leaving playback running has the two fight over hardware decoder sessions, which
    // measures neither of them, and the counters the report prints would describe the fight.
    m_playback.pause();

    // The reference clip is what makes two bug reports comparable; the timeline's own first
    // video clip is what reproduces the reporter's actual codec and frame rate. Measure both,
    // because either one alone leaves a question the other answers.
    QString timelineClip;
    for (const drift::Track &track : m_project.tracks()) {
        for (const drift::Clip &clip : track.clips) {
            if (clip.type == drift::ClipType::Video && !clip.path.isEmpty()) {
                timelineClip = clip.path;
                break;
            }
        }
        if (!timelineClip.isEmpty())
            break;
    }
    const QSize canvas(m_project.width(), m_project.height());

    // Off the GUI thread: the sweep decodes for a couple of seconds. Everything it touches —
    // the reader pool and the GL runtime — is already called from the compositor's own worker
    // threads, so this adds no new threading assumption.
    QThreadPool::globalInstance()->start([this, timelineClip, canvas] {
        QList<drift::BenchmarkResult> out;
        out.append(PlaybackDiagnostics::benchmarkClip({}, canvas));
        out.last().key = QStringLiteral("reference");
        if (!timelineClip.isEmpty()) {
            out.append(PlaybackDiagnostics::benchmarkClip(timelineClip, canvas));
            out.last().key = QStringLiteral("timeline");
        }
        QMetaObject::invokeMethod(
            this,
            [this, out] {
                m_benchmarkRunning.store(false);
                emit playbackBenchmarkRunningChanged();
                emit playbackBenchmarkFinished(out);
            },
            Qt::QueuedConnection);
    });
}

void AppController::copyDiagnosticsReport(const QList<drift::BenchmarkResult> &benchmarks)
{
    QString report = DebugReport::formatPlainText(DebugReport::collect());
    report += QLatin1Char('\n');
    report += PlaybackDiagnostics::formatPlainText(playbackDiagnostics(), benchmarks);
    copyToClipboard(report);
}

QString AppController::debugInfoText() const
{
    return DebugReport::formatPlainText(debugInfo());
}

void AppController::copyDebugInfo()
{
    copyToClipboard(debugInfoText());
}

void AppController::copyText(const QString &text) const
{
    copyToClipboard(text);
}
namespace {


// Every file a project state points at. Thread-safe: it only reads the project it is given.
QStringList stateMediaPaths(const drift::Project &project)
{
    QStringList list;
    for (const drift::MediaAsset &asset : project.assets())
        list.append(asset.path);
    for (const drift::bundle::MediaEntry &entry : drift::bundle::collectMedia(project, false))
        list.append(entry.originalPath);
    list.removeDuplicates();
    return list;
}

const drift::ProjectSnapshotCommand *historyCommand(const QUndoStack &stack, int commandIndex)
{
    return dynamic_cast<const drift::ProjectSnapshotCommand *>(stack.command(commandIndex));
}

} // namespace

QString AppController::historyHashAt(int stackIndex) const
{
    if (stackIndex < 0 || stackIndex > m_undoStack.count())
        return {};
    if (stackIndex == 0) {
        if (m_undoStack.count() == 0)
            return m_project.contentHash();
        const auto *cmd = historyCommand(m_undoStack, 0);
        return cmd ? cmd->beforeHash() : m_project.contentHash();
    }
    const auto *cmd = historyCommand(m_undoStack, stackIndex - 1);
    return cmd ? cmd->afterHash() : QString();
}

std::optional<drift::Project> AppController::historyProjectAt(int stackIndex) const
{
    if (stackIndex < 0 || stackIndex > m_undoStack.count())
        return std::nullopt;
    // The recorded states, as historyHashAt hashes them; "head" is the live project.
    if (m_undoStack.count() == 0)
        return m_project;
    const auto *cmd = historyCommand(m_undoStack, stackIndex == 0 ? 0 : stackIndex - 1);
    if (!cmd)
        return std::nullopt;
    return stackIndex == 0 ? cmd->before() : cmd->after();
}

int AppController::historyIndexForHash(const QString &prefix) const
{
    const QString needle = prefix.trimmed().toLower();
    if (needle.size() < 8)
        return -1;
    int exact = -1;
    int found = -1;
    int matches = 0;
    for (int i = 0; i <= m_undoStack.count(); ++i) {
        const QString hash = historyHashAt(i).toLower();
        if (hash == needle)
            exact = i;
        if (hash.startsWith(needle)) {
            ++matches;
            found = i;
        }
    }
    if (exact >= 0)
        return exact;
    return matches == 1 ? found : -1;
}

QSet<QString> AppController::historyMediaPaths() const
{
    QSet<QString> paths;
    const drift::HistoryCapture capture = drift::captureHistory(m_undoStack);
    const auto add = [&paths](const drift::HistoryStatePtr &state) {
        const QStringList list = state->mediaPaths(stateMediaPaths);
        for (const QString &path : list)
            paths.insert(path);
    };
    for (const drift::HistoryCapture::Step &step : capture.steps) {
        add(step.before);
        add(step.after);
    }
    return paths;
}

QString AppController::effectiveUndoHistoryMode() const
{
    const QString global = m_preferences ? m_preferences->undoHistoryMode() : QStringLiteral("session");
    if (m_projectHistorySteps == 0
        || (m_projectHistorySteps == kProjectHistoryUnset && global == QLatin1String("off")))
        return QStringLiteral("off");
    // A project that turns history on while the app has it off keeps it for the session unless
    // it asked to save it.
    const bool persist = m_projectHistoryPersist >= 0 ? m_projectHistoryPersist == 1
                                                      : global == QLatin1String("project");
    return persist ? QStringLiteral("project") : QStringLiteral("session");
}

QSet<QString> AppController::historyOnlyMediaPaths() const
{
    QSet<QString> paths = historyMediaPaths();
    for (const QString &path : stateMediaPaths(m_project))
        paths.remove(path);
    return paths;
}

bool AppController::persistsUndoHistory() const
{
    return effectiveUndoHistoryMode() == QLatin1String("project");
}

int AppController::undoHistoryCap() const
{
    if (effectiveUndoHistoryMode() == QLatin1String("off"))
        return 0;
    if (m_projectHistorySteps != kProjectHistoryUnset)
        return m_projectHistorySteps; // -1 (no limit) or N; 0 is "off", handled above
    const int limit = m_preferences ? m_preferences->undoHistoryLimit() : 0;
    return limit > 0 ? limit : -1;
}

// What the history is allowed to hold on to. A step keeps a copy of the whole project on each
// side, so its cost is the project's size and not the size of the edit: 200 steps of a project
// with a few thousand captioned words runs into gigabytes, which a cap counted in steps cannot
// see (#527 was killed by the OOM reaper at 44 GB of resident memory while subtitles were being
// edited, #669 sat at over 10 GB while idle).
qint64 AppController::s_undoHistoryBudgetBytes = 512ll << 20;

// How many of the oldest applied steps have to go for the states the stack keeps to fit the
// budget. Undone steps are kept whatever it says, the way the step cap keeps them, and one
// applied step always survives: dropping history cannot help a single snapshot that is bigger
// than the budget on its own.
static int undoHistoryByteDrop(const drift::HistoryCapture &capture, qint64 budget)
{
    qint64 total = 0;
    QSet<const drift::HistoryState *> counted;
    // A history read back from a saved project stores one state per distinct content, so two
    // steps can point at the same one; it costs memory once.
    const auto take = [&counted](const drift::HistoryStatePtr &state) -> qint64 {
        if (!state || counted.contains(state.get()))
            return 0;
        counted.insert(state.get());
        return state->bytes();
    };
    for (int i = int(capture.steps.size()) - 1; i >= capture.index; --i) {
        total += take(capture.steps.at(i).before);
        total += take(capture.steps.at(i).after);
    }
    int kept = 0;
    for (int i = capture.index - 1; i >= 0; --i) {
        const qint64 step = take(capture.steps.at(i).before) + take(capture.steps.at(i).after);
        if (kept > 0 && total + step > budget)
            return capture.index - kept;
        total += step;
        ++kept;
    }
    return 0;
}

void AppController::scheduleUndoHistoryTrim()
{
    // Unconditional: whether the stack is over either limit is for trimUndoHistory to work out,
    // and the budget cannot be read off the step count. One queued call per event loop turn.
    if (m_undoTrimQueued || m_undoStack.count() == 0)
        return;
    m_undoTrimQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_undoTrimQueued = false;
        trimUndoHistory();
    });
}

void AppController::flushUndoHistoryTrim()
{
    if (!m_undoTrimQueued)
        return;
    m_undoTrimQueued = false; // the queued call then finds nothing left to do
    trimUndoHistory();
}

void AppController::trimUndoHistory()
{
    const int cap = undoHistoryCap();
    if (m_undoStack.count() == 0)
        return;
    // QUndoStack can only drop its oldest commands through setUndoLimit, which it refuses on a
    // non-empty stack, so the kept steps are rebuilt the way a loaded history is. The states are
    // shared, so this copies pointers, not projects; the dropped ones are freed with the last
    // command holding them, and the media only they referenced stops being kept for them.
    if (cap == 0) {
        // History off: nothing is kept, redo included. clear() deletes the commands without
        // running them, and the project stays as it is.
        {
            const QSignalBlocker blocker(&m_undoStack);
            m_undoStack.clear();
        }
        emit undoHistoryChanged();
        emit undoStackChanged();
        return;
    }
    const drift::HistoryCapture capture = drift::captureHistory(m_undoStack);
    // The oldest applied steps beyond the cap go, and as many again as the memory budget needs.
    // Undone ones stay: dropping one would leave redo out of step, and the next edit drops them
    // anyway.
    const int drop = qMax(cap < 0 ? 0 : capture.index - cap,
                          undoHistoryByteDrop(capture, s_undoHistoryBudgetBytes));
    if (drop <= 0)
        return;
    rebuildUndoStack(capture, drop, int(capture.steps.size()), capture.index - drop);
}

void AppController::rebuildUndoStack(const drift::HistoryCapture &capture, int first, int last,
                                     int index)
{
    const drift::Project current = m_project;
    {
        const QSignalBlocker blocker(&m_undoStack);
        m_undoStack.clear();
        for (int i = first; i < last; ++i) {
            const drift::HistoryCapture::Step &step = capture.steps.at(i);
            auto *command = new drift::ProjectSnapshotCommand(&m_project, step.before, step.after, step.text);
            command->adoptApplied();
            m_undoStack.push(command);
        }
        m_undoStack.setIndex(index);
    }
    m_project = current;
    emit undoHistoryChanged();
    emit undoStackChanged();
}

void AppController::foldEditIntoHistory()
{
    flushUndoHistoryTrim();
    drift::HistoryCapture capture = drift::captureHistory(m_undoStack);
    if (capture.steps.isEmpty())
        return;
    if (capture.index > 0)
        capture.steps[capture.index - 1].after = std::make_shared<const drift::HistoryState>(m_project);
    rebuildUndoStack(capture, 0, capture.index, capture.index);
}

int AppController::clearUndoHistory(int keepLast)
{
    flushUndoHistoryTrim();
    const drift::HistoryCapture capture = drift::captureHistory(m_undoStack);
    const int keep = qBound(0, keepLast, capture.index);
    const int removed = int(capture.steps.size()) - keep;
    if (removed <= 0)
        return 0;
    rebuildUndoStack(capture, capture.index - keep, capture.index, keep);
    return removed;
}

QJsonObject AppController::historyJson(const drift::HistoryCapture &capture,
                                       QList<drift::HistoryStatePtr> *states)
{
    drift::HistoryDocument document = drift::historyToJson(capture);
    if (document.json.isEmpty())
        return {};
    QSet<QString> media;
    for (const drift::HistoryStatePtr &state : std::as_const(document.states)) {
        const QStringList list = state->mediaPaths(stateMediaPaths);
        for (const QString &path : list)
            media.insert(path);
    }
    document.json.insert(QStringLiteral("media"), QJsonArray::fromStringList(media.values()));
    if (states)
        *states = std::move(document.states);
    return document.json;
}

QString AppController::historySnapshotDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QStringLiteral("/history");
}

namespace {

// A snapshot file is named by the SHA-256 of its bytes. A file whose name no longer matches
// (an older format whose bytes were rewritten, or a truncated write) is not a snapshot.
bool snapshotBytesMatchName(const QFileInfo &info)
{
    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex());
    return hash.compare(info.completeBaseName(), Qt::CaseInsensitive) == 0;
}

} // namespace

void AppController::pruneHistorySnapshots()
{
    constexpr int kMax = 32;
    QDir dir(historySnapshotDir());
    if (!dir.exists())
        return;
    const QFileInfoList all = dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Time);
    for (const QFileInfo &info : all) {
        if (!snapshotBytesMatchName(info))
            QFile::remove(info.absoluteFilePath());
    }
    const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Time);
    for (int i = kMax; i < files.size(); ++i)
        QFile::remove(files.at(i).absoluteFilePath());
}

QByteArray AppController::historyJsonAt(int stackIndex) const
{
    if (stackIndex < 0 || stackIndex > m_undoStack.count())
        return {};
    if (stackIndex == 0) {
        if (m_undoStack.count() == 0)
            return m_project.toCompactJson();
        const auto *cmd = historyCommand(m_undoStack, 0);
        return cmd ? cmd->before().toCompactJson() : m_project.toCompactJson();
    }
    const auto *cmd = historyCommand(m_undoStack, stackIndex - 1);
    return cmd ? cmd->after().toCompactJson() : m_project.toCompactJson();
}

namespace {

QString historyShortHash(const QString &hash)
{
    return hash.left(12);
}

} // namespace

drift::HistoryJump AppController::jumpToHistory(int index, const QString &hash)
{
    flushUndoHistoryTrim(); // history indices as they will stay
    using namespace drift::mcp;
    int target = index;
    if (!hash.trimmed().isEmpty()) {
        target = historyIndexForHash(hash);
        if (target < 0)
            return {.ok = false,
                    .error = QStringLiteral("not_found"),
                    .detail = QStringLiteral("No history entry matches that hash"),
                    .index = 0,
                    .hash = {},
                    .shortHash = {},
                    .reset = false};
    } else if (index < 0) {
        return {.ok = false,
                .error = QStringLiteral("bad_args"),
                .detail = QStringLiteral("index or hash required"),
                .index = 0,
                .hash = {},
                .shortHash = {},
                .reset = false};
    }
    if (target < 0 || target > m_undoStack.count())
        return {.ok = false,
                .error = QStringLiteral("bad_args"),
                .detail = QStringLiteral("index out of range"),
                .index = 0,
                .hash = {},
                .shortHash = {},
                .reset = false};
    // Same as AppController::undo()/redo(): the selection is carried across by clip id, or the
    // jump leaves it on whatever clip now sits at the old indices.
    captureSelectionClipIds();
    const int from = m_undoStack.index();
    m_undoStack.setIndex(target);
    m_undoSelectionCaptured = false;
    if (mcp()) {
        mcp()->setPendingChangeLabel(QStringLiteral("Jump to version %1").arg(target));
        mcp()->bumpEditRevision(target < from ? McpController::ChangeKind::Undo : McpController::ChangeKind::Redo);
    }
    // Redoing forward can take the applied steps past the limit again; settle it before replying.
    flushUndoHistoryTrim();
    const QString at = historyHashAt(m_undoStack.index());
    return {
        .ok = true,
        .error = {},
        .detail = {},
        .index = m_undoStack.index(),
        .hash = at,
        .shortHash = historyShortHash(at),
        .reset = false,
    };
}

drift::HistorySettings AppController::historySettings() const
{
    return {
        .mode = effectiveUndoHistoryMode(),
        // Steps that can be undone at most: 0 with history off, -1 with no limit.
        .steps = undoHistoryCap(),
        .source = hasProjectHistorySettings() ? QStringLiteral("project") : QStringLiteral("global"),
    };
}

drift::HistoryLimitResult AppController::setHistoryLimit(bool reset, std::optional<int> steps, std::optional<bool> persist)
{
    if (!reset && !steps && !persist)
        return {.ok = false,
                .error = QStringLiteral("bad_args"),
                .detail = QStringLiteral("steps, persist or reset required"),
                .settings = {},
                .stepsKept = 0};
    if (steps && *steps < -1)
        return {.ok = false,
                .error = QStringLiteral("bad_args"),
                .detail = QStringLiteral("steps must be -1 (no limit), 0 (no history) or more"),
                .settings = {},
                .stepsKept = 0};
    const int stepsBefore = m_projectHistorySteps;
    const int persistBefore = m_projectHistoryPersist;
    if (reset) {
        m_projectHistorySteps = kProjectHistoryUnset;
        m_projectHistoryPersist = -1;
    }
    if (steps)
        m_projectHistorySteps = *steps;
    if (persist)
        m_projectHistoryPersist = *persist ? 1 : 0;
    // Saved with the project, so changing it changes the project.
    if (m_projectHistorySteps != stepsBefore || m_projectHistoryPersist != persistBefore)
        m_projectFile->setDirty(true);
    scheduleUndoHistoryTrim();
    flushUndoHistoryTrim();
    return {.ok = true, .error = {}, .detail = {}, .settings = historySettings(), .stepsKept = m_undoStack.count()};
}

drift::HistoryStats AppController::historyStats(bool size)
{
    flushUndoHistoryTrim();
    const drift::HistoryCapture capture = drift::captureHistory(m_undoStack);
    // Project snapshots held in memory (a step's before and after, shared where a step reuses
    // one). Each is a full project copy, though copies share data that did not change. Counted by
    // identity, so this serialises nothing.
    // Walked through the live commands, not the capture: a macro's inner steps hold snapshots
    // of their own, which the capture flattens away.
    QSet<const drift::HistoryState *> states;
    const std::function<void(const QUndoCommand *)> collect = [&](const QUndoCommand *command) {
        if (const auto *snapshot = dynamic_cast<const drift::ProjectSnapshotCommand *>(command)) {
            states.insert(snapshot->beforeState().get());
            states.insert(snapshot->afterState().get());
        }
        for (int c = 0; c < command->childCount(); ++c) // NOLINT(clang-analyzer-core.CallAndMessage): QUndoCommand::child() is non-null below childCount()
            collect(command->child(c));
    };
    for (int i = 0; i < m_undoStack.count(); ++i)
        collect(m_undoStack.command(i));
    QStringList media = historyOnlyMediaPaths().values();
    media.sort();
    const int mediaCount = media.size();
    if (media.size() > 20)
        media = media.mid(0, 20);
    drift::HistoryStats reply{
        .ok = true,
        .steps = m_undoStack.count(),
        .undoable = m_undoStack.index(),
        .redoable = m_undoStack.count() - m_undoStack.index(),
        .snapshots = int(states.size()),
        .savedWithProject = persistsUndoHistory(),
        .historyOnlyMedia = mediaCount,
        .historyOnlyMediaPaths = media,
        .settings = historySettings(),
    };
    if (size) {
        // Serialises every state on this thread, so only on request: the history as uncompressed
        // JSON, which is what a save adds before compression. Memory use is higher; it is not
        // measured here.
        const drift::HistoryDocument document = drift::historyToJson(capture);
        const qint64 bytes =
            document.json.isEmpty() ? 0 : QJsonDocument(document.json).toJson(QJsonDocument::Compact).size();
        reply.jsonBytes = double(bytes);
    }
    return reply;
}

drift::HistoryTake AppController::takeSnapshot(const QString &label)
{
    flushUndoHistoryTrim(); // history indices as they will stay
    using namespace drift::mcp;
    const int current = m_undoStack.index();
    const QByteArray json = historyJsonAt(current);
    const QString hash = historyHashAt(current);
    if (json.isEmpty() || hash.isEmpty())
        return {.ok = false,
                .error = QStringLiteral("bad_args"),
                .detail = QStringLiteral("Nothing to snapshot"),
                .hash = {},
                .shortHash = {},
                .path = {},
                .index = 0,
                .existed = false,
                .bytes = 0,
                .label = {}};

    const QString dir = historySnapshotDir();
    if (!QDir().mkpath(dir))
        return {.ok = false,
                .error = QStringLiteral("bad_args"),
                .detail = QStringLiteral("Could not create history folder"),
                .hash = {},
                .shortHash = {},
                .path = {},
                .index = 0,
                .existed = false,
                .bytes = 0,
                .label = {}};
    const QString path = dir + QLatin1Char('/') + hash + QStringLiteral(".json");
    bool existed = QFile::exists(path);
    if (!existed) {
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return {.ok = false,
                    .error = QStringLiteral("bad_args"),
                    .detail = QStringLiteral("Could not write snapshot"),
                    .hash = {},
                    .shortHash = {},
                    .path = {},
                    .index = 0,
                    .existed = false,
                    .bytes = 0,
                    .label = {}};
        file.write(json);
        if (!file.commit())
            return {.ok = false,
                    .error = QStringLiteral("bad_args"),
                    .detail = QStringLiteral("Could not write snapshot"),
                    .hash = {},
                    .shortHash = {},
                    .path = {},
                    .index = 0,
                    .existed = false,
                    .bytes = 0,
                    .label = {}};
        pruneHistorySnapshots();
    }
    drift::HistoryTake reply{
        .ok = true,
        .error = {},
        .detail = {},
        .hash = hash,
        .shortHash = historyShortHash(hash),
        .path = path,
        .index = current,
        .existed = existed,
        .bytes = json.size(),
        .label = {},
    };
    if (!label.trimmed().isEmpty())
        reply.label = label.trimmed();
    else if (current > 0)
        reply.label = m_undoStack.text(current - 1);
    else
        reply.label = QStringLiteral("Origin");
    return reply;
}

drift::HistorySnapshotList AppController::listSnapshots() const
{
    using namespace drift::mcp;
    QList<drift::HistorySnapshot> snapshots;
    QDir dir(historySnapshotDir());
    const QFileInfoList files =
        dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Time);
    for (const QFileInfo &info : files) {
        if (!snapshotBytesMatchName(info))
            continue;
        const QString hash = info.completeBaseName();
        snapshots.append(drift::HistorySnapshot{
            .hash = hash,
            .shortHash = historyShortHash(hash),
            .path = info.absoluteFilePath(),
            .bytes = info.size(),
            .savedAt = info.lastModified().toUTC().toString(Qt::ISODate),
        });
    }
    return {.ok = true, .snapshots = snapshots};
}

drift::HistoryJump AppController::restoreSnapshot(const QString &hash)
{
    using namespace drift::mcp;
    const QString needle = hash.trimmed();
    if (needle.size() < 8)
        return {.ok = false,
                .error = QStringLiteral("bad_args"),
                .detail = QStringLiteral("hash required"),
                .index = 0,
                .hash = {},
                .shortHash = {},
                .reset = false};

    flushUndoHistoryTrim(); // resolve against the stack as it will stay
    const int onStack = historyIndexForHash(needle);
    if (onStack >= 0)
        return jumpToHistory(onStack, {});

    QDir dir(historySnapshotDir());
    QString path;
    int matches = 0;
    const QFileInfoList files =
        dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QFileInfo &info : files) {
        if (!snapshotBytesMatchName(info))
            continue;
        const QString name = info.completeBaseName();
        if (name.startsWith(needle, Qt::CaseInsensitive) || needle.startsWith(name, Qt::CaseInsensitive)) {
            ++matches;
            path = info.absoluteFilePath();
            if (name.compare(needle, Qt::CaseInsensitive) == 0) {
                path = info.absoluteFilePath();
                matches = 1;
                break;
            }
        }
    }
    if (matches != 1 || path.isEmpty())
        return {.ok = false,
                .error = QStringLiteral("not_found"),
                .detail = QStringLiteral("No snapshot matches that hash"),
                .index = 0,
                .hash = {},
                .shortHash = {},
                .reset = false};

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {.ok = false,
                .error = QStringLiteral("bad_args"),
                .detail = QStringLiteral("Could not read snapshot"),
                .index = 0,
                .hash = {},
                .shortHash = {},
                .reset = false};
    QByteArray json = file.readAll();
    const QString fileHash = QString::fromLatin1(
        QCryptographicHash::hash(json, QCryptographicHash::Sha256).toHex());
    // Snapshots are the compact project object, with no version. A save file already has one.
    const QJsonDocument snapshot = QJsonDocument::fromJson(json);
    if (snapshot.isObject() && !snapshot.object().contains(QStringLiteral("version"))) {
        json = QJsonDocument(QJsonObject{{QStringLiteral("version"), drift::Project::kCurrentVersion},
                                         {QStringLiteral("project"), snapshot.object()}})
                   .toJson(QJsonDocument::Compact);
    }
    // Snapshots are hashed without transcripts; keep the session's so restoring one never loses them.
    const auto transcripts = m_project.transcripts();
    if (const auto applied = applyProjectJson(json); !applied) {
        return {.ok = false,
                .error = QStringLiteral("bad_args"),
                .detail = applied.error().isEmpty() ? QStringLiteral("Snapshot refused") : applied.error(),
                .index = 0,
                .hash = {},
                .shortHash = {},
                .reset = false};
    }
    for (auto it = transcripts.cbegin(); it != transcripts.cend(); ++it) {
        if (!m_project.transcript(it.key()))
            m_project.setTranscript(it.key(), it.value());
    }
    if (mcp()) {
        mcp()->setPendingChangeLabel(QStringLiteral("Restore snapshot"));
        mcp()->bumpEditRevision();
    }
    return {
        .ok = true,
        .error = {},
        .detail = {},
        .index = 0,
        .hash = fileHash,
        .shortHash = historyShortHash(fileHash),
        .reset = true,
    };
}

drift::HistoryLimitResult AppController::setProjectHistorySteps(int steps)
{
    return setHistoryLimit(false, steps, std::nullopt);
}

drift::HistoryLimitResult AppController::setProjectHistoryPersist(bool persist)
{
    return setHistoryLimit(false, std::nullopt, persist);
}

drift::HistoryLimitResult AppController::resetProjectHistory()
{
    return setHistoryLimit(true, std::nullopt, std::nullopt);
}
