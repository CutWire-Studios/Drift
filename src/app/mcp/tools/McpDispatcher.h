#pragma once

#include "core/animation/SpeedCurve.h"
#include "app/editor/CameraState.h"
#include "app/editor/ExportGadgets.h"
#include "app/mcp/args/McpArgs.h"
#include "app/mcp/args/AiArgs.h"
#include "app/mcp/args/AudioArgs.h"
#include "app/mcp/args/CanvasArgs.h"
#include "app/mcp/args/EffectsArgs.h"
#include "app/mcp/args/GeneratorsArgs.h"
#include "app/mcp/args/KeyframesArgs.h"
#include "app/mcp/args/MarketArgs.h"
#include "app/mcp/args/MediaArgs.h"
#include "app/mcp/args/Model3dArgs.h"
#include "app/mcp/args/MotionArgs.h"
#include "app/mcp/args/MulticamArgs.h"
#include "app/mcp/args/PlaybackArgs.h"
#include "app/mcp/args/ProceduralArgs.h"
#include "app/mcp/args/ProjectArgs.h"
#include "app/mcp/args/SceneArgs.h"
#include "app/mcp/args/SegmentationArgs.h"
#include "app/mcp/args/ShapesArgs.h"
#include "app/mcp/args/SpeedArgs.h"
#include "app/mcp/args/SubtitlesArgs.h"
#include "app/mcp/args/TextArgs.h"
#include "app/mcp/args/TimelineArgs.h"
#include "app/mcp/args/TranscriptArgs.h"
#include "app/mcp/args/UiArgs.h"
#include "app/mcp/args/VoiceArgs.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class AppController;

namespace drift::mcp {

struct RegisteredOp;

// An effect catalog id reduced for matching: lower case, '.' and '_' interchangeable, the
// builtin.effects. prefix dropped — the same leniency add_effect applies to ids.
QString effectCatalogKey(const QString &id);

// What the render queue did with queue_chapter_exports: the queued job ids, or why nothing was.
struct ChapterQueueResult
{
    QStringList jobIds;
    QString error;
};

// How queue_chapter_exports reaches the editor's render queue, which MCP tools cannot link against
// (Android, WASM and tst_mcp build without RenderQueue). Takes (outputDir, settings, target, hold).
// Unset in a process without a queue.
using ChapterQueueHook =
    std::function<ChapterQueueResult(const QUrl &, const drift::ExportOptions &, const QString &, bool)>;
void setChapterQueueHook(ChapterQueueHook hook);

class McpDispatcher
{
public:
    explicit McpDispatcher(AppController *controller);

    QJsonObject inspect(const QJsonObject &args) const;
    QJsonObject apply(const QJsonObject &args);
    // Validates against the op schema, then runs; appends ignored:[unknown keys] on success.
    // reportGeometry false: a batch's own ops, whose changes the batch reports once.
    QJsonObject applyOne(const QString &tool, const QJsonObject &args, bool reportGeometry = true);
    QJsonObject applyOneUnchecked(const QString &tool, const QJsonObject &args);
    QJsonObject applyOneExtended(const QString &tool, const QJsonObject &args);
    QJsonObject capture(const QJsonObject &args);
    QJsonObject frames(const QJsonObject &args);
    QJsonObject activity(const QJsonObject &args);

private:
    // The registration functions in args/<Toolbox>Ops.cpp take the address of the typed op
    // handlers below (docs/dev-notes-glaze.md).
    friend void addMediaOps(QList<RegisteredOp> &ops);
    friend void addTimelineOps(QList<RegisteredOp> &ops);
    friend void addCanvasOps(QList<RegisteredOp> &ops);
    friend void addPlaybackOps(QList<RegisteredOp> &ops);
    friend void addTextOps(QList<RegisteredOp> &ops);
    friend void addEffectsOps(QList<RegisteredOp> &ops);
    friend void addProjectOps(QList<RegisteredOp> &ops);
    friend void addKeyframesOps(QList<RegisteredOp> &ops);
    friend void addSpeedOps(QList<RegisteredOp> &ops);
    friend void addUiOps(QList<RegisteredOp> &ops);
    friend void addShapesOps(QList<RegisteredOp> &ops);
    friend void addMotionOps(QList<RegisteredOp> &ops);
    friend void addModel3dOps(QList<RegisteredOp> &ops);
    friend void addSubtitlesOps(QList<RegisteredOp> &ops);
    friend void addSegmentationOps(QList<RegisteredOp> &ops);
    friend void addAiOps(QList<RegisteredOp> &ops);
    friend void addAudioOps(QList<RegisteredOp> &ops);
    friend void addSceneOps(QList<RegisteredOp> &ops);
    friend void addMulticamOps(QList<RegisteredOp> &ops);
    friend void addMarketOps(QList<RegisteredOp> &ops);
    friend void addTranscriptOps(QList<RegisteredOp> &ops);
    friend void addVoiceOps(QList<RegisteredOp> &ops);
    friend void addProceduralOps(QList<RegisteredOp> &ops);
    friend void addGeneratorsOps(QList<RegisteredOp> &ops);
    struct ClipRef {
        int track = -1;
        int clip = -1;
        QString id;
        bool valid() const { return track >= 0 && clip >= 0; }
    };

    ClipRef resolveClip(const ClipRefArgs &args) const;
    ClipRef resolveClip(const QJsonObject &args) const;
    // "video", "audio", "image", "text", "subtitle", "shape", "adjustment", "vector", "model3d".
    QString clipKind(const ClipRef &ref) const;
    // type_mismatch unless the clip's kind is one of `kinds`; empty when it is.
    QJsonObject requireKind(const ClipRef &ref, const QStringList &kinds, const char *what) const;
    int resolveAsset(const QJsonValue &value) const;
    // A bin folder by id, then by unique name. "" (or a missing value) is the bin root. False
    // when nothing matches or the name is ambiguous.
    bool resolveFolder(const QJsonValue &value, QString *id) const;
    // transitionKinds() rows carry their id under "kind"; the catalog helpers key on "id".
    QVariantList transitionCatalog() const;
    QJsonObject clipFeedback(const ClipRef &ref, const QJsonObject &extra = {}) const;
    QJsonObject effectHost(const QString &clipId, bool audio, QJsonObject extra) const;
    QJsonObject waitImport(const QStringList &ids);
    // Ids among `ids` an import or load re-probed because their file changed in place, read
    // before waiting on them (landing clears the mark).
    QStringList refreshingIds(const QStringList &ids) const;
    // After waitImport: sorts refreshed ids into reprobed (now describing the file on disk) and
    // stale (refused, or still running), inserting each list into `result` when non-empty.
    void addRefreshOutcome(QJsonObject &result, const QStringList &refreshed);
    bool isUndoable(const QString &tool) const;
    // applyOne's checks before an op runs: known op, args against its schema (ignored keys go to
    // `ignored`), clip required where index means something else. Empty when the op may run.
    QJsonObject checkOp(const QString &tool, QJsonObject *args, QStringList *ignored) const;
    QJsonObject dryRunOp(const QString &tool, const QJsonObject &args) const;
    void moveClipToRequested(const ClipRef &ref, double at);

    QJsonObject opImportMedia(const QJsonObject &args);
    QJsonObject opListAssets(const QJsonObject &args) const;
    QJsonObject opRemoveUnusedAssets(const QJsonObject &args);
    QJsonObject opRenameAsset(const QJsonObject &args);
    QJsonObject opAddTrack(const QJsonObject &args);
    QJsonObject opMakeTransformLayer(const QJsonObject &args);
    QJsonObject opAddCamera(const QJsonObject &args);
    QJsonObject opSetTransformSpan(const QJsonObject &args);
    // {end, covers} for the transform layer at `track`.
    QJsonObject transformSpanJson(int track) const;
    // The transform layers moving the clip's track, outermost first.
    QJsonArray transformedBy(int track) const;
    QJsonObject opRemoveTrack(const QJsonObject &args);
    QJsonObject opSetTrack(const QJsonObject &args);
    QJsonObject opPlaceClip(const QJsonObject &args);
    QJsonObject opInsertClip(const QJsonObject &args);
    QJsonObject opMoveClip(const QJsonObject &args);
    QJsonObject opSwapClips(const QJsonObject &args);
    QJsonObject opReplaceClip(const QJsonObject &args);
    QJsonObject opSetSequence(const QJsonObject &args);
    QJsonObject opSetDuration(const SetDurationArgs &args);
    QJsonObject opSetTrim(const QJsonObject &args);
    QJsonObject opSlipClip(const QJsonObject &args);
    QJsonObject opMoveToTrack(const QJsonObject &args);
    QJsonObject opSplitClip(const QJsonObject &args);
    QJsonObject opDeleteClip(const QJsonObject &args);
    QJsonObject opDeleteClips(const QJsonObject &args);
    QJsonObject opDuplicateClip(const QJsonObject &args);
    QJsonObject opUndo();
    QJsonObject opRedo();
    QJsonObject opSetOverlap(const QJsonObject &args);
    QJsonObject opSetTransform(const QJsonObject &args);
    QJsonObject opResetTransform(const QJsonObject &args);
    QJsonObject opSeek(const QJsonObject &args);
    QJsonObject opPlay();
    QJsonObject opPause();
    QJsonObject opSetWorkArea(const QJsonObject &args);
    QJsonObject opClearWorkArea();
    QJsonObject opAddText(const QJsonObject &args);
    QJsonObject opSetText(const QJsonObject &args);
    // An error reply when a layer patch's paint.texture.asset names no video or image in the bin, else empty.
    QJsonObject textureAssetError(const QVariantMap &layerPatch) const;
    QJsonObject opListEffects(const QJsonObject &args) const;
    QJsonObject opListAudioEffects(const QJsonObject &args) const;
    QJsonObject opListTransitions(const QJsonObject &args) const;
    QJsonObject opListAnimations(const QJsonObject &args) const;
    QJsonObject opAddEffect(const QJsonObject &args);
    QJsonObject opRemoveEffect(const QJsonObject &args);
    QJsonObject opCopyEffects(const QJsonObject &args);
    QJsonObject opRemoveAllEffects(const QJsonObject &args);
    QJsonObject opSetEffectParam(const QJsonObject &args);
    QJsonObject opAddAudioEffect(const QJsonObject &args);
    QJsonObject opRemoveAudioEffect(const QJsonObject &args);
    QJsonObject opSetAudioEffectParam(const QJsonObject &args);
    QJsonObject opAddTransition(const QJsonObject &args);
    QJsonObject opRemoveTransition(const QJsonObject &args);
    QJsonObject opSetProjectSetup(const QJsonObject &args);
    QJsonObject opSetBackground(const QJsonObject &args);
    QJsonObject opSetMetadata(const QJsonObject &args);
    QJsonObject opSaveProject(const QJsonObject &args);
    QJsonObject opQuitInstance(const QJsonObject &args);
    QJsonObject opListExportOptions() const;
    QJsonObject opExportVideo(const QJsonObject &args);
    QJsonObject opQueueChapterExports(const QJsonObject &args);
    QJsonObject opExportStatus() const;
    QJsonObject opWaitIdle(const QJsonObject &args);
    QJsonObject opExport(const QJsonObject &args);
    QJsonObject opListAnimatedProperties(const QJsonObject &args) const;
    QJsonObject opListKeyframes(const QJsonObject &args) const;
    QJsonObject opSetKeyframe(const QJsonObject &args);
    QJsonObject opSetKeyframes(const QJsonObject &args);
    QJsonObject opRemoveKeyframe(const QJsonObject &args);
    QJsonObject opSetKeyframeInterpolation(const QJsonObject &args);
    QJsonObject opSetKeyframeTangents(const QJsonObject &args);
    QJsonObject opSetKeyframeHold(const QJsonObject &args);
    QJsonObject opSetKeyframeEasing(const QJsonObject &args);
    QJsonObject opListEasingPresets() const;
    QJsonObject opSetPropertyKeyframesEnabled(const QJsonObject &args);
    QJsonObject opListSpeedCurve(const QJsonObject &args);
    QJsonObject opSetSpeedCurve(const QJsonObject &args);
    QJsonObject opClearSpeedCurve(const QJsonObject &args);
    QJsonObject opSplitOnBeats(const QJsonObject &args);
    QJsonObject opSnapClipsToBeats(const QJsonObject &args);
    QJsonObject opGetCameraState(const QJsonObject &args);
    QJsonObject opResetCamera(const QJsonObject &args);
    QJsonObject opCameraLookAt(const QJsonObject &args);
    QJsonObject opCameraMove(const QJsonObject &args);
    // create_proxies, proxy_status, remove_proxies, cancel_proxies.
    QJsonObject opProxies(const QString &tool, const QJsonObject &args);
    // list_bakes, bake_range, rebake, delete_bake, cancel_bake.
    QJsonObject opBakes(const QString &tool, const QJsonObject &args);
    // export_video / export_with_preset: {bakes: mode, bakes_reused: {n, stale, stale_skipped}}.
    QJsonObject bakeReuseReply(const QString &mode, const drift::ExportOptions &options) const;
    // The camera clip a camera tool acts on: the named one, else the one covering `at`. Fills
    // `state` (cameraStateAt) and returns an error object, or {} on success.
    QJsonObject resolveCamera(const QJsonObject &args, double at, CameraState *state);
    QJsonObject opSplitOnScenes(const QJsonObject &args);
    QJsonObject opGetUiPreferences() const;
    QJsonObject opSetTheme(const QJsonObject &args);
    QJsonObject opListShortcuts(const QJsonObject &args) const;
    QJsonObject opSetShortcut(const QJsonObject &args);
    QJsonObject opResetShortcuts(const QJsonObject &args);

    static QJsonArray speedPointsToJson(const QList<drift::SpeedPoint> &points);
    static QList<drift::SpeedPoint> speedPointsFromJson(const QJsonArray &points);

    // Typed handlers that were inline branches of applyOneExtended, one section per toolbox so
    // parallel migrations never edit the same lines. A handler that already had a declaration
    // keeps it where it is.

    // media

    // timeline

    // canvas

    // playback

    // text

    // effects

    // project
    QJsonObject opExportChapters(const ExportChaptersArgs &args);

    // keyframes

    // speed

    // ui

    // shapes

    // motion

    // model3d

    // subtitles

    // segmentation

    // ai

    // audio

    // scene

    // multicam

    // market

    // transcript

    // voice

    // procedural

    // generators

    AppController *m_controller = nullptr;
};

} // namespace drift::mcp
