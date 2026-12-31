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
#include "app/mcp/args/HomepageArgs.h"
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
#include <QVector3D>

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

    QJsonObject inspect(const QJsonObject &args);
    QJsonObject apply(const QJsonObject &args);
    // Reads the args strictly against the op schema (bad_args otherwise), then runs.
    // reportGeometry false: a batch's own ops, whose changes the batch reports once.
    QJsonObject applyOne(const QString &tool, const QJsonObject &args, bool reportGeometry = true);
    QJsonObject applyOneUnchecked(const QString &tool, const QJsonObject &args);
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
    friend const QList<RegisteredOp> &homepageOps();
    struct ClipRef {
        int track = -1;
        int clip = -1;
        QString id;
        bool valid() const { return track >= 0 && clip >= 0; }
    };

    ClipRef resolveClip(const ClipRefArgs &args) const;
    // "video", "audio", "image", "text", "subtitle", "shape", "adjustment", "vector", "model3d".
    QString clipKind(const ClipRef &ref) const;
    // type_mismatch unless the clip's kind is one of `kinds`; empty when it is.
    QJsonObject requireKind(const ClipRef &ref, const QStringList &kinds, const char *what) const;
    // bad_args when an animation slot patch changes a control its preset locks; empty when it does not.
    QJsonObject lockedTextAnimationError(const ClipRef &ref, const QString &which, const QVariantMap &patch) const;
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
    // applyOne's checks before an op runs: known op, args against its schema, clip required where
    // index means something else. Empty when the op may run.
    QJsonObject checkOp(const QString &tool, const QJsonObject &args) const;
    QJsonObject dryRunOp(const QString &tool, const QJsonObject &args) const;
    void moveClipToRequested(const ClipRef &ref, double at);

    QJsonObject opInspect(const InspectArgs &args);
    QJsonObject opApply(const ApplyArgs &args);
    QJsonObject opCapture(const CaptureArgs &args);
    QJsonObject opFrames(const FramesArgs &args);
    QJsonObject opActivity(const ActivityArgs &args);

    QJsonObject opImportMedia(const ImportMediaArgs &args);
    QJsonObject opListAssets(const ListAssetsArgs &args) const;
    QJsonObject opRemoveUnusedAssets(const RemoveUnusedAssetsArgs &args);
    QJsonObject opRenameAsset(const RenameAssetArgs &args);
    QJsonObject opAddTrack(const AddTrackArgs &args);
    QJsonObject opMakeTransformLayer(const MakeTransformLayerArgs &args);
    QJsonObject opAddCamera(const AddCameraArgs &args);
    QJsonObject opSetTransformSpan(const SetTransformSpanArgs &args);
    // {end, covers} for the transform layer at `track`.
    QJsonObject transformSpanJson(int track) const;
    // The transform layers moving the clip's track, outermost first.
    QJsonArray transformedBy(int track) const;
    QJsonObject opRemoveTrack(const RemoveTrackArgs &args);
    QJsonObject opSetTrack(const SetTrackArgs &args);
    QJsonObject opPlaceClip(const PlaceClipArgs &args);
    QJsonObject opInsertClip(const InsertClipArgs &args);
    QJsonObject opMoveClip(const MoveClipArgs &args);
    QJsonObject opSwapClips(const SwapClipsArgs &args);
    QJsonObject opReplaceClip(const ReplaceClipArgs &args);
    QJsonObject opSetSequence(const SetSequenceArgs &args);
    QJsonObject opSetDuration(const SetDurationArgs &args);
    QJsonObject opSetTrim(const SetTrimArgs &args);
    QJsonObject opSlipClip(const SlipClipArgs &args);
    QJsonObject opMoveToTrack(const MoveToTrackArgs &args);
    QJsonObject opSplitClip(const SplitClipArgs &args);
    QJsonObject opDeleteClip(const DeleteClipArgs &args);
    QJsonObject opDeleteClips(const DeleteClipsArgs &args);
    QJsonObject opDuplicateClip(const DuplicateClipArgs &args);
    QJsonObject opUndo(const TimelineNoArgs &);
    QJsonObject opRedo(const TimelineNoArgs &);
    QJsonObject opSetOverlap(const SetOverlapArgs &args);
    QJsonObject opSetTransform(const SetTransformArgs &args);
    QJsonObject opResetTransform(const ResetTransformArgs &args);
    QJsonObject opFitClipToFrame(const FitClipToFrameArgs &args);
    QJsonObject opSeek(const SeekArgs &args);
    QJsonObject opPlay(const PlaybackNoArgs &args);
    QJsonObject opPause(const PlaybackNoArgs &args);
    QJsonObject opSetWorkArea(const SetWorkAreaArgs &args);
    QJsonObject opClearWorkArea(const PlaybackNoArgs &args);
    QJsonObject opAddText(const AddTextArgs &args);
    QJsonObject opSetText(const SetTextArgs &args);
    // An error reply when a layer patch's paint.texture.asset names no video or image in the bin, else empty.
    QJsonObject textureAssetError(const QVariantMap &layerPatch) const;
    QJsonObject opListEffects(const ListEffectsArgs &args) const;
    QJsonObject opListAudioEffects(const ListAudioEffectsArgs &args) const;
    QJsonObject opListTransitions(const ListTransitionsArgs &args) const;
    QJsonObject opListAnimations(const ListAnimationsArgs &args) const;
    QJsonObject opAddEffect(const AddEffectArgs &args);
    QJsonObject opAddAdjustmentLayer(const AddAdjustmentLayerArgs &args);
    QJsonObject opRemoveEffect(const RemoveEffectArgs &args);
    QJsonObject opCopyEffects(const CopyEffectsArgs &args);
    QJsonObject opRemoveAllEffects(const RemoveAllEffectsArgs &args);
    QJsonObject opSetEffectParam(const SetEffectParamArgs &args);
    QJsonObject opAddAudioEffect(const AddAudioEffectArgs &args);
    QJsonObject opRemoveAudioEffect(const RemoveAudioEffectArgs &args);
    QJsonObject opSetAudioEffectParam(const SetAudioEffectParamArgs &args);
    QJsonObject opApplyAudioEffectPreset(const ApplyAudioEffectPresetArgs &args);
    QJsonObject opAssistEqualizer(const AssistEqualizerArgs &args);
    QJsonObject opSyncAudioEffectTempo(const SyncAudioEffectTempoArgs &args);
    QJsonObject opSetAudioChain(const SetAudioChainArgs &args);
    QJsonObject opSaveAudioChain(const SaveAudioChainArgs &args);
    QJsonObject opApplyAudioChain(const ApplyAudioChainArgs &args);
    QJsonObject opAddTransition(const AddTransitionArgs &args);
    QJsonObject opRemoveTransition(const RemoveTransitionArgs &args);
    QJsonObject opSetProjectSetup(const SetProjectSetupArgs &args);
    QJsonObject opSetBackground(const SetBackgroundArgs &args);
    QJsonObject opSetMetadata(const SetMetadataArgs &args);
    QJsonObject opSaveProject(const SaveProjectArgs &args);
    QJsonObject opSaveProjectAsFolder(const SaveProjectAsFolderArgs &args);
    QJsonObject opListProjectBackups(const ProjectNoArgs &args);
    QJsonObject opRestoreProjectBackup(const RestoreProjectBackupArgs &args);
    QJsonObject opQuitInstance(const QuitInstanceArgs &args);
    QJsonObject opListExportOptions(const ProjectNoArgs &) const;
    QJsonObject opExportVideo(const ExportVideoArgs &args);
    QJsonObject opQueueChapterExports(const QueueChapterExportsArgs &args);
    QJsonObject opExportStatus(const ProjectNoArgs &) const;
    QJsonObject opWaitIdle(const WaitIdleArgs &args);
    QJsonObject opListAnimatedProperties(const ListAnimatedPropertiesArgs &args) const;
    QJsonObject opListKeyframes(const ListKeyframesArgs &args) const;
    QJsonObject keyframesAt(const KeyframesAtArgs &args, bool insert);
    QJsonObject opInsertKeyframes(const KeyframesAtArgs &args);
    QJsonObject opDeleteKeyframes(const KeyframesAtArgs &args);
    QJsonObject opOffsetKeyframes(const OffsetKeyframesArgs &args);
    QJsonObject opSeekKeyframe(const SeekKeyframeArgs &args);
    QJsonObject opSetKeyframe(const SetKeyframeArgs &args);
    QJsonObject opSetKeyframes(const SetKeyframesArgs &args);
    QJsonObject opRemoveKeyframe(const RemoveKeyframeArgs &args);
    QJsonObject opSetKeyframeInterpolation(const SetKeyframeInterpolationArgs &args);
    QJsonObject opSetKeyframeTangents(const SetKeyframeTangentsArgs &args);
    QJsonObject opSetKeyframeHold(const SetKeyframeHoldArgs &args);
    QJsonObject opSetKeyframeEasing(const SetKeyframeEasingArgs &args);
    QJsonObject opListEasingPresets(const KeyframesNoArgs &args) const;
    QJsonObject opSetPropertyKeyframesEnabled(const SetPropertyKeyframesEnabledArgs &args);
    QJsonObject opListSpeedCurve(const ListSpeedCurveArgs &args);
    QJsonObject opSetSpeedCurve(const SetSpeedCurveArgs &args);
    QJsonObject opClearSpeedCurve(const ClearSpeedCurveArgs &args);
    QJsonObject opSplitOnBeats(const SplitOnBeatsArgs &args);
    QJsonObject opSnapClipsToBeats(const SnapClipsToBeatsArgs &args);
    QJsonObject opGetCameraState(const GetCameraStateArgs &args);
    QJsonObject opResetCamera(const ResetCameraArgs &args);
    QJsonObject opSetCameraLens(const SetCameraLensArgs &args);
    QJsonObject opCameraLookAt(const CameraLookAtArgs &args);
    QJsonObject opCameraMove(const CameraMoveArgs &args);
    QJsonObject opAddLight(const AddLightArgs &args);
    QJsonObject opSetLight(const SetLightArgs &args);
    QJsonObject opLightLookAt(const LightLookAtArgs &args);
    QJsonObject opAddEnvironment(const AddEnvironmentArgs &args);
    QJsonObject opSetEnvironment(const SetEnvironmentArgs &args);
    QJsonObject opGetSceneLights(const GetSceneLightsArgs &args) const;
    // The light clip a light tool acts on, or an error object in `error`.
    ClipRef resolveLight(const ClipRefArgs &clipArgs, QJsonObject *error) const;
    // A light's `target` argument as a point in the light's own space. Returns an error object, or {}.
    QJsonObject lightTarget(const CameraTarget &target, const ClipRef &light, double at, QVector3D *point) const;
    // Writes the light fields add_light and set_light share. Returns an error object, or {}.
    template <typename Args>
    QJsonObject writeLight(const ClipRef &light, const Args &args, double at, const QString &undoText);
    // The same for add_environment and set_environment.
    template <typename Args>
    QJsonObject writeEnvironment(const ClipRef &environment, const Args &args, double at, const QString &undoText);
    // export_video / export_with_preset: {bakes: mode, bakes_reused: {n, stale, stale_skipped}}.
    QJsonObject bakeReuseReply(const QString &mode, const drift::ExportOptions &options) const;
    // The camera clip a camera tool acts on: the named one, else the one covering `at`. Fills
    // `state` (cameraStateAt) and returns an error object, or {} on success.
    QJsonObject resolveCamera(const ClipRefArgs &clipArgs, double at, CameraState *state);
    QJsonObject opSplitOnScenes(const SplitOnScenesArgs &args);
    QJsonObject opGetUiPreferences(const UiNoArgs &args) const;
    QJsonObject opSetTheme(const SetThemeArgs &args);
    QJsonObject opListShortcuts(const ListShortcutsArgs &args) const;
    QJsonObject opSetShortcut(const SetShortcutArgs &args);
    QJsonObject opResetShortcuts(const ResetShortcutsArgs &args);

    static QJsonArray speedPointsToJson(const QList<drift::SpeedPoint> &points);
    static QList<drift::SpeedPoint> speedPointsFromArgs(const QList<SpeedPointArgs> &points);

    // Typed op handlers, one section per toolbox.

    // media
    QJsonObject opListMissingMedia(const MediaNoArgs &args);
    QJsonObject opRelinkMedia(const RelinkMediaArgs &args);
    QJsonObject opCreateProxies(const CreateProxiesArgs &args);
    QJsonObject opProxyStatus(const ProxyStatusArgs &args);
    QJsonObject opRemoveProxies(const RemoveProxiesArgs &args);
    QJsonObject opCancelProxies(const MediaNoArgs &args);
    // The assets the proxy ops' assets / clips / all keys name. Returns an error object, or {}
    // with `pick` filled.
    QJsonObject pickProxyAssets(const std::optional<QList<MediaAssetRef>> &assets,
                                const std::optional<std::vector<QString>> &clips, bool all, bool requirePick,
                                ProxyPick *pick) const;
    // `out` with the proxy queue and the preview settings appended, as an ok reply.
    QJsonObject proxyReply(QJsonObject out) const;
    QJsonObject opListFolders(const MediaNoArgs &args);
    QJsonObject opCreateFolder(const CreateFolderArgs &args);
    QJsonObject opMoveAssetToFolder(const MoveAssetToFolderArgs &args);
    QJsonObject opRenameFolder(const RenameFolderArgs &args);
    QJsonObject opDeleteFolder(const DeleteFolderArgs &args);
    QJsonObject opRemoveAsset(const RemoveAssetArgs &args);
    QJsonObject opSourceLabImportChapters(const SourceLabImportChaptersArgs &args);
    QJsonObject opReplaceAsset(const ReplaceAssetArgs &args);
    QJsonObject opRefreshAsset(const RefreshAssetArgs &args);
    QJsonObject opExportAssetImage(const ExportAssetImageArgs &args);
    QJsonObject opImportMediaBytes(const ImportMediaBytesArgs &args);
    QJsonObject opListFiles(const ListFilesArgs &args);
    QJsonObject opImportUrl(const ImportUrlArgs &args);
    QJsonObject opInspectPdf(const InspectPdfArgs &args);
    QJsonObject opSetPdfOptions(const SetPdfOptionsArgs &args);
    QJsonObject opListCaptureDevices(const MediaNoArgs &args);
    QJsonObject opRecordScreen(const RecordScreenArgs &args);
    QJsonObject opRecordCamera(const RecordCameraArgs &args);
    QJsonObject opCaptureStatus(const MediaNoArgs &args);
    QJsonObject opStopRecording(const MediaNoArgs &args);
    QJsonObject opCancelRecording(const MediaNoArgs &args);
    QJsonObject opSetAssetRotation(const SetAssetRotationArgs &args);
    QJsonObject opRepairHealth(const RepairHealthArgs &args);
    QJsonObject opRepairList(const MediaNoArgs &args);
    QJsonObject opRepairAddFile(const RepairAddFileArgs &args);
    QJsonObject opRepairRemoveFile(const RepairFileArgs &args);
    QJsonObject opRepairSetReference(const RepairSetReferenceArgs &args);
    QJsonObject opRepairScan(const RepairScanArgs &args);
    QJsonObject opRepairReport(const RepairReportArgs &args);
    QJsonObject opRepairExportFrames(const RepairExportFramesArgs &args);
    QJsonObject opRepairRebuild(const RepairRebuildArgs &args);
    QJsonObject opRepairTrim(const RepairTrimArgs &args);

    // timeline

    // timeline (McpDispatcherExtended)
    QJsonObject opListHistory(const ListHistoryArgs &args);
    QJsonObject opUndoTo(const UndoToArgs &args);
    QJsonObject opTakeSnapshot(const TakeSnapshotArgs &args);
    QJsonObject opClearHistory(const ClearHistoryArgs &args);
    QJsonObject opSetHistoryLimit(const SetHistoryLimitArgs &args);
    QJsonObject opHistoryStats(const HistoryStatsArgs &args);
    QJsonObject opListSnapshots(const TimelineNoArgs &args);
    QJsonObject opRestoreSnapshot(const RestoreSnapshotArgs &args);
    QJsonObject opChanges(const ChangesArgs &args);
    QJsonObject opDiff(const DiffArgs &args);
    QJsonObject opMoveTrack(const MoveTrackArgs &args);
    QJsonObject opSetTrackWaveform(const SetTrackWaveformArgs &args);
    QJsonObject opSetTrackHeight(const SetTrackHeightArgs &args);
    QJsonObject opSelectClip(const SelectClipArgs &args);
    QJsonObject opClearSelection(const TimelineNoArgs &args);
    QJsonObject opSelectAllClips(const TimelineNoArgs &args);
    QJsonObject opCopySelection(const TimelineNoArgs &args);
    QJsonObject opCutSelection(const TimelineNoArgs &args);
    QJsonObject opPasteAtPlayhead(const TimelineNoArgs &args);
    QJsonObject opSeparateAudio(const TimelineNoArgs &args);
    QJsonObject opUnlinkAudio(const TimelineNoArgs &args);
    QJsonObject opLinkClips(const TimelineNoArgs &args);
    QJsonObject opMakeComposite(const MakeCompositeArgs &args);
    QJsonObject opDissolveComposite(const TimelineNoArgs &args);
    QJsonObject opOpenComposite(const OpenCompositeArgs &args);
    QJsonObject opListComposites(const TimelineNoArgs &args);
    QJsonObject opNewTimeline(const NewTimelineArgs &args);
    QJsonObject opCloseTimeline(const CloseTimelineArgs &args);
    QJsonObject opFlattenComposite(const FlattenCompositeArgs &args);
    QJsonObject opMergeClips(const MergeClipsArgs &args);
    QJsonObject opAlignClipLeft(const TimelineNoArgs &args);
    QJsonObject opAlignClipRight(const TimelineNoArgs &args);
    QJsonObject opSetClipName(const SetClipNameArgs &args);
    QJsonObject opSetClipLabel(const SetClipLabelArgs &args);
    QJsonObject opFindClips(const FindClipsArgs &args);
    QJsonObject opAddBookmark(const AddBookmarkArgs &args);
    QJsonObject opRemoveBookmark(const RemoveBookmarkArgs &args);
    QJsonObject opUpdateBookmark(const UpdateBookmarkArgs &args);
    QJsonObject opGoToBookmark(const GoToBookmarkArgs &args);
    QJsonObject opBookmarkChapters(const BookmarkChaptersArgs &args);
    QJsonObject opFreezeFrame(const TimelineNoArgs &args);
    QJsonObject opSetRipple(const SetRippleArgs &args);
    QJsonObject opCloseGap(const CloseGapArgs &args);
    QJsonObject opCloseGaps(const CloseGapsArgs &args);
    QJsonObject opSetSnap(const SetSnapArgs &args);
    QJsonObject opSelectClips(const SelectClipsArgs &args);

    // canvas
    QJsonObject opSetFlip(const SetFlipArgs &args);
    QJsonObject opGetClipCrop(const GetClipCropArgs &args);
    QJsonObject opSetClipCrop(const SetClipCropArgs &args);
    QJsonObject opSetBlendMode(const SetBlendModeArgs &args);
    QJsonObject opSetMask(const SetMaskArgs &args);
    QJsonObject opUseAsMask(const UseAsMaskArgs &args);
    QJsonObject opConvertClipToMask(const ConvertClipToMaskArgs &args);
    QJsonObject opSetFade(const SetFadeArgs &args);
    QJsonObject opSetFadeCurve(const SetFadeCurveArgs &args);
    QJsonObject opSetClipSpeed(const SetClipSpeedArgs &args);
    QJsonObject opSetClipPreservePitch(const SetClipPreservePitchArgs &args);
    QJsonObject opSetClipReverse(const SetClipReverseArgs &args);
    QJsonObject opSetClipLoop(const SetClipLoopArgs &args);
    QJsonObject opSetClipEnabled(const SetClipEnabledArgs &args);
    QJsonObject opCancelReverseRender(const CancelReverseRenderArgs &args);
    QJsonObject opSetAnimation(const SetAnimationArgs &args);
    QJsonObject opSetShapeStyle(const SetShapeStyleArgs &args);
    QJsonObject opAddShapeLayer(const AddShapeLayerArgs &args);
    QJsonObject opSetShapeLayer(const SetShapeLayerArgs &args);
    QJsonObject opRemoveShapeLayer(const RemoveShapeLayerArgs &args);
    QJsonObject opMoveShapeLayer(const MoveShapeLayerArgs &args);
    QJsonObject opDuplicateShapeLayer(const DuplicateShapeLayerArgs &args);
    QJsonObject opSetClipOrientation(const SetClipOrientationArgs &args);
    QJsonObject opStabilizeClip(const StabilizeClipArgs &args);
    QJsonObject opCancelStabilize(const CancelStabilizeArgs &args);
    QJsonObject opRemoveStabilize(const RemoveStabilizeArgs &args);
    QJsonObject opAutoReframe(const AutoReframeArgs &args);

    // playback
    QJsonObject opListBakes(const PlaybackNoArgs &args);
    QJsonObject opBakeRange(const BakeRangeArgs &args);
    QJsonObject opRebake(const RebakeArgs &args);
    QJsonObject opDeleteBake(const DeleteBakeArgs &args);
    QJsonObject opCancelBake(const PlaybackNoArgs &args);
    QJsonObject opSetLoopWorkArea(const SetLoopWorkAreaArgs &args);

    // text
    QJsonObject opListTitleTemplates(const ListTitleTemplatesArgs &args);
    QJsonObject opInsertTitleTemplate(const InsertTitleTemplateArgs &args);
    QJsonObject opSaveTitleTemplate(const SaveTitleTemplateArgs &args);
    QJsonObject opListTextPresets(const ListTextPresetsArgs &args);
    QJsonObject opListFonts(const ListFontsArgs &args);
    QJsonObject opAddTextLayer(const AddTextLayerArgs &args);
    QJsonObject opSetTextLayer(const SetTextLayerArgs &args);
    QJsonObject opRemoveTextLayer(const RemoveTextLayerArgs &args);
    QJsonObject opMoveTextLayer(const MoveTextLayerArgs &args);
    QJsonObject opDuplicateTextLayer(const DuplicateTextLayerArgs &args);
    QJsonObject opListTextLooks(const ListTextLooksArgs &args);
    QJsonObject opApplyTextLook(const ApplyTextLookArgs &args);
    QJsonObject opListTextAnimations(const ListTextAnimationsArgs &args);
    QJsonObject opSetTextAnimation(const SetTextAnimationArgs &args);
    QJsonObject opClearTextAnimation(const ClearTextAnimationArgs &args);
    QJsonObject opImportTextAnimation(const ImportTextAnimationArgs &args);
    QJsonObject opApplyTextStyleToAll(const ApplyTextStyleToAllArgs &args);
    QJsonObject opListTextScripts(const ListTextScriptsArgs &args);
    QJsonObject opSetTextScript(const SetTextScriptArgs &args);
    QJsonObject opApplyTextPreset(const ApplyTextPresetArgs &args);
    QJsonObject opApplyUserTextPreset(const ApplyUserTextPresetArgs &args);
    QJsonObject opListUserTextPresets(const ListUserTextPresetsArgs &args);
    QJsonObject opUpdateTextPreset(const UpdateTextPresetArgs &args);
    QJsonObject opApplySavedTextPreset(const ApplySavedTextPresetArgs &args);
    QJsonObject opRefreshTextStyle(const RefreshTextStyleArgs &args);
    QJsonObject opSaveTextPreset(const SaveTextPresetArgs &args);
    QJsonObject opRenameUserTextPreset(const RenameUserTextPresetArgs &args);
    QJsonObject opDeleteUserTextPreset(const DeleteUserTextPresetArgs &args);
    QJsonObject opExportUserTextPreset(const ExportUserTextPresetArgs &args);
    QJsonObject opImportUserTextPreset(const ImportUserTextPresetArgs &args);
    QJsonObject opRenameTextAnimationPreset(const RenameTextAnimationPresetArgs &args);
    QJsonObject opDeleteTextAnimationPreset(const DeleteTextAnimationPresetArgs &args);
    QJsonObject opExportTextAnimationPreset(const ExportTextAnimationPresetArgs &args);
    QJsonObject opListGradientPresets(const ListGradientPresetsArgs &args);
    QJsonObject opListTextEffects(const ListTextEffectsArgs &args);

    // effects
    QJsonObject opSetEffectEnabled(const SetEffectEnabledArgs &args);
    QJsonObject opMoveEffect(const MoveEffectArgs &args);
    QJsonObject opSetEffectColorParam(const SetEffectColorParamArgs &args);
    QJsonObject opSetAudioEffectEnabled(const SetAudioEffectEnabledArgs &args);
    QJsonObject opMoveAudioEffect(const MoveAudioEffectArgs &args);
    QJsonObject opListEffectTemplates(const EffectsNoArgs &);
    QJsonObject opApplyEffectTemplate(const ApplyEffectTemplateArgs &args);
    QJsonObject opSetTransitionKind(const SetTransitionKindArgs &args);
    QJsonObject opSetTransitionDuration(const SetTransitionDurationArgs &args);
    QJsonObject opSetTransitionParam(const SetTransitionParamArgs &args);
    QJsonObject opCopyClipEffects(const CopyClipEffectsArgs &args);
    QJsonObject opPasteClipEffects(const PasteClipEffectsArgs &args);
    QJsonObject opSetEffectStringParam(const SetEffectStringParamArgs &args);
    QJsonObject opListUserEffectPresets(const EffectsNoArgs &);
    QJsonObject opApplyEffectPreset(const ApplyEffectPresetArgs &args);
    QJsonObject opSaveEffectPreset(const SaveEffectPresetArgs &args);
    QJsonObject opRenameEffectPreset(const RenameEffectPresetArgs &args);
    QJsonObject opDeleteEffectPreset(const DeleteEffectPresetArgs &args);
    QJsonObject opExportEffectPreset(const ExportEffectPresetArgs &args);
    QJsonObject opImportEffectPreset(const ImportEffectPresetArgs &args);
    QJsonObject opEffectAuthoringGuide(const EffectAuthoringGuideArgs &args);
    QJsonObject opCreateEffect(const CreateEffectArgs &args);
    QJsonObject opUpdateEffect(const UpdateEffectArgs &args);
    QJsonObject opGetEffectSource(const GetEffectSourceArgs &args);
    QJsonObject opImportEffect(const ImportEffectArgs &args);
    QJsonObject opDeleteEffect(const DeleteEffectArgs &args);
    QJsonObject opExportEffect(const ExportEffectArgs &args);

    // project
    QJsonObject opExportChapters(const ExportChaptersArgs &args);
    QJsonObject opGetPerformance(const ProjectNoArgs &);
    QJsonObject opSetPerformance(const SetPerformanceArgs &args);
    QJsonObject opMemoryStats(const ProjectNoArgs &);
    QJsonObject opClearCache(const ProjectNoArgs &);
    QJsonObject opStorageUsage(const ProjectNoArgs &);
    QJsonObject opClearStorage(const ClearStorageArgs &args);
    QJsonObject opValidateProject(const ValidateProjectArgs &args);
    QJsonObject opProjectLint(const ProjectLintArgs &args);
    QJsonObject opProjectFolderGuide(const ProjectNoArgs &);
    QJsonObject opTemplateRender(const TemplateRenderArgs &args);
    QJsonObject opLoadProject(const LoadProjectArgs &args);
    // Runs `open`, which starts a project load, waits for it and adds what it reported to `reply`.
    QJsonObject awaitProjectLoad(const std::function<void()> &open, const QJsonObject &reply);
    QJsonObject opNewProject(const NewProjectArgs &args);
    QJsonObject opCloseProject(const ProjectNoArgs &);
    QJsonObject opPackageProject(const PackageProjectArgs &args);
    QJsonObject opCancelPackage(const ProjectNoArgs &);
    QJsonObject opCancelExport(const ProjectNoArgs &);
    QJsonObject opApplyCanvasCrop(const ApplyCanvasCropArgs &args);
    QJsonObject opListExportPresets(const ProjectNoArgs &);
    QJsonObject opExportWithPreset(const ExportWithPresetArgs &args);

    // keyframes
    QJsonObject opMoveKeyframe(const MoveKeyframeArgs &args);

    // speed
    QJsonObject opListFadeCurve(const ListFadeCurveArgs &args);

    // ui
    QJsonObject opSetUiPreferences(const SetUiPreferencesArgs &args);
    QJsonObject opSetPreviewView(const SetPreviewViewArgs &args);
    QJsonObject opListThemes(const UiNoArgs &args);
    QJsonObject opExportTheme(const ExportThemeArgs &args);
    QJsonObject opImportTheme(const ImportThemeArgs &args);
    QJsonObject opSelectTheme(const SelectThemeArgs &args);

    // shapes
    QJsonObject opListShapes(const ListShapesArgs &args);
    QJsonObject opListStickers(const ListStickersArgs &args);
    QJsonObject opListEmoji(const ListEmojiArgs &args);
    QJsonObject opAddShape(const AddShapeArgs &args);
    QJsonObject opAddSticker(const AddStickerArgs &args);
    QJsonObject opAddEmoji(const AddEmojiArgs &args);

    // motion
    QJsonObject opAddLottie(const AddLottieArgs &args);
    QJsonObject opAddSvg(const AddSvgArgs &args);
    QJsonObject opInspectLottie(const InspectLottieArgs &args);
    QJsonObject opSetLottieSource(const SetLottieSourceArgs &args);
    QJsonObject opSetLottieOptions(const SetLottieOptionsArgs &args);
    QJsonObject opSetLottieSlot(const SetLottieSlotArgs &args);
    QJsonObject opListLottieSlots(const ListLottieSlotsArgs &args);
    QJsonObject opGetLottieSource(const GetLottieSourceArgs &args);

    // model3d
    QJsonObject opAddModel3d(const AddModel3dArgs &args);
    QJsonObject opInspectModel3d(const InspectModel3dArgs &args);
    QJsonObject opSetModel3dSource(const SetModel3dSourceArgs &args);
    QJsonObject opSetModel3dOptions(const SetModel3dOptionsArgs &args);

    // subtitles
    QJsonObject opAddSubtitleClip(const AddSubtitleClipArgs &args);
    QJsonObject opImportSubtitleFile(const ImportSubtitleFileArgs &args);
    QJsonObject opImportSubtitleIntoClip(const ImportSubtitleIntoClipArgs &args);
    QJsonObject opExportSubtitleFile(const ExportSubtitleFileArgs &args);
    QJsonObject opSetSubtitleCues(const SetSubtitleCuesArgs &args);
    QJsonObject opUpsertSubtitleCue(const UpsertSubtitleCueArgs &args);
    QJsonObject opSetSubtitleWord(const SetSubtitleWordArgs &args);
    QJsonObject opSplitSubtitleCue(const SplitSubtitleCueArgs &args);
    QJsonObject opMergeSubtitleCues(const MergeSubtitleCuesArgs &args);
    QJsonObject opListWhisperLanguages(const ListWhisperLanguagesArgs &args);
    QJsonObject opGenerateSubtitles(const GenerateSubtitlesArgs &args);
    QJsonObject opCancelSubtitleGeneration(const CancelSubtitleGenerationArgs &args);
    QJsonObject opListCaptionStyles(const ListCaptionStylesArgs &args);
    QJsonObject opRunCaptionEmphasis(const RunCaptionEmphasisArgs &args);
    QJsonObject opApplyCaptionStyle(const ApplyCaptionStyleArgs &args);

    // segmentation
    QJsonObject opSegmentationStatus(const SegmentationStatusArgs &args);
    QJsonObject opBeginSegmentationSession(const BeginSegmentationSessionArgs &args);
    QJsonObject opEndSegmentationSession(const EndSegmentationSessionArgs &args);
    QJsonObject opSetSegmentationFrame(const SetSegmentationFrameArgs &args);
    QJsonObject opAddSegmentationPoint(const AddSegmentationPointArgs &args);
    QJsonObject opRemoveSegmentationPoint(const RemoveSegmentationPointArgs &args);
    QJsonObject opClearSegmentationPoints(const ClearSegmentationPointsArgs &args);
    QJsonObject opRunSegmentation(const RunSegmentationArgs &args);
    QJsonObject opSegmentClip(const SegmentClipArgs &args);
    QJsonObject opCancelSegmentation(const CancelSegmentationArgs &args);

    // ai
    QJsonObject opDenoiseStatus(const DenoiseStatusArgs &);
    QJsonObject opApplyDenoise(const ApplyDenoiseArgs &args);
    QJsonObject opCancelDenoise(const CancelDenoiseArgs &);
    QJsonObject opVoiceIsolationStatus(const VoiceIsolationStatusArgs &);
    QJsonObject opIsolateVoice(const IsolateVoiceArgs &args);
    QJsonObject opCancelVoiceIsolation(const CancelVoiceIsolationArgs &);
    QJsonObject opAiCapabilities(const AiCapabilitiesArgs &);
    QJsonObject opFaceDetectionStatus(const FaceDetectionStatusArgs &);
    QJsonObject opDetectFaces(const DetectFacesArgs &args);
    QJsonObject opCancelFaceDetection(const CancelFaceDetectionArgs &);
    QJsonObject opClearFaceTrack(const ClearFaceTrackArgs &args);
    QJsonObject opMaskFaces(const MaskFacesArgs &args);
    QJsonObject opEstimateDepth(const EstimateDepthArgs &args);
    QJsonObject opClearDepth(const ClearDepthArgs &args);
    QJsonObject opSampleDepth(const SampleDepthArgs &args);
    QJsonObject opListAddons(const ListAddonsArgs &);
    QJsonObject opInstallAddon(const InstallAddonArgs &args);
    QJsonObject opInstallAddons(const InstallAddonsArgs &args);
    QJsonObject opAddonDetails(const AddonDetailsArgs &args);
    QJsonObject opCancelAddonInstall(const CancelAddonInstallArgs &args);
    QJsonObject opSetAcceleration(const SetAccelerationArgs &args);
    QJsonObject opListFaceTrack(const ListFaceTrackArgs &args);
    QJsonObject opGetJob(const GetJobArgs &args);
    QJsonObject opCancelJob(const CancelJobArgs &args);

    // audio
    QJsonObject opAudioSummary(const AudioSummaryArgs &args);
    QJsonObject opGetWaveform(const GetWaveformArgs &args);
    QJsonObject opDetectBeats(const DetectBeatsArgs &args);
    QJsonObject opAnalyzeRhythm(const AnalyzeRhythmArgs &args);
    QJsonObject opCorrectBeats(const CorrectBeatsArgs &args);
    QJsonObject opSetBeatSource(const SetBeatSourceArgs &args);
    QJsonObject opSetBeatLayers(const SetBeatLayersArgs &args);
    QJsonObject opBookmarkBeats(const BookmarkBeatsArgs &args);
    QJsonObject opAddBeatMarkers(const AddBeatMarkersArgs &args);
    QJsonObject opAutoCutToBeat(const AutoCutToBeatArgs &args);
    QJsonObject opSetVolume(const SetVolumeArgs &args);
    QJsonObject opAdjustVolume(const AdjustVolumeArgs &args);
    QJsonObject opSetClipSpatial(const SetClipSpatialArgs &args);
    QJsonObject opSetSpatialAudio(const SetSpatialAudioArgs &args);
    QJsonObject opManageEars(const ManageEarsArgs &args);
    QJsonObject opClearBeatAnalysis(const ClearBeatAnalysisArgs &args);
    QJsonObject opDetectSilence(const DetectSilenceArgs &args);
    QJsonObject opRemoveSilence(const RemoveSilenceArgs &args);
    QJsonObject opAnalyzeLoudness(const AnalyzeLoudnessArgs &args);
    QJsonObject opAudioMeasure(const AudioMeasureArgs &args);
    QJsonObject opAudioEvents(const AudioEventsArgs &args);
    QJsonObject opAudioSync(const AudioSyncArgs &args);
    QJsonObject opAudioTag(const AudioTagArgs &args);
    QJsonObject opAudioFind(const AudioFindArgs &args);
    QJsonObject opAudioRank(const AudioRankArgs &args);
    QJsonObject opAudioPresence(const AudioPresenceArgs &args);
    QJsonObject opAudioSheet(const AudioSheetArgs &args);
    QJsonObject opNormalizeVolume(const NormalizeVolumeArgs &args);
    QJsonObject opDuckUnder(const DuckUnderArgs &args);
    // Picks the clip / asset / timeline scope the audio analysis ops share (clip wins over asset),
    // filling mode, track, clip and assetId (McpController::AudioRequest). {} on success.
    QJsonObject audioScope(const ClipRefArgs &ref, const std::optional<AudioAssetRef> &asset, QString *mode,
                           int *track, int *clip, QString *assetId);

    // scene
    QJsonObject opDetectScenes(const DetectScenesArgs &args);
    QJsonObject opListScenes(const ListScenesArgs &args);
    QJsonObject opDescribeClip(const DescribeClipArgs &args);
    QJsonObject opFindScenes(const FindScenesArgs &args);
    QJsonObject opBookmarkScenes(const BookmarkScenesArgs &args);
    QJsonObject opSetSceneThreshold(const SetSceneThresholdArgs &args);
    QJsonObject opClearScenes(const ClearScenesArgs &);
    QJsonObject opCancelSceneDetection(const CancelSceneDetectionArgs &);

    // multicam
    QJsonObject opSetupMulticam(const SetupMulticamArgs &);
    QJsonObject opSwitchAngle(const SwitchAngleArgs &args);
    QJsonObject opEndMulticam(const EndMulticamArgs &);
    QJsonObject opSaveMulticamSeparate(const SaveMulticamSeparateArgs &);
    QJsonObject opSaveMulticamCombined(const SaveMulticamCombinedArgs &);

    // market
    QJsonObject opMarketStatus(const MarketStatusArgs &args);
    QJsonObject opMarketSearch(const MarketSearchArgs &args);
    QJsonObject opMarketItem(const MarketItemArgs &args);
    QJsonObject opMarketResolve(const MarketResolveArgs &args);
    QJsonObject opMarketPreview(const MarketPreviewArgs &args);
    QJsonObject opMarketInstall(const MarketInstallArgs &args);
    QJsonObject opMarketDownloads(const MarketDownloadsArgs &args);
    QJsonObject opMarketCancelDownload(const MarketCancelDownloadArgs &args);
    QJsonObject opMarketRetryDownload(const MarketRetryDownloadArgs &args);
    QJsonObject opMarketOpen(const MarketOpenArgs &args);

    // transcript
    QJsonObject opTranscribe(const TranscribeArgs &args);
    QJsonObject opGetTranscript(const GetTranscriptArgs &args);
    QJsonObject opCutWords(const CutWordsArgs &args);
    QJsonObject opKeepRanges(const KeepRangesArgs &args);
    QJsonObject opAssemble(const AssembleArgs &args);
    QJsonObject opDiarize(const DiarizeArgs &args);

    // voice
    QJsonObject opTtsGenerate(const TtsGenerateArgs &args);
    QJsonObject opSfxGenerate(const SfxGenerateArgs &args);
    QJsonObject opListVoices(const ListVoicesArgs &args);
    QJsonObject opCloudProviderStatus(const CloudProviderStatusArgs &args);
    QJsonObject opLocalTtsStatus(const LocalTtsStatusArgs &args);
    QJsonObject opListLocalVoices(const ListLocalVoicesArgs &args);
    QJsonObject opAddVoice(const AddVoiceArgs &args);
    QJsonObject opRenameVoice(const RenameVoiceArgs &args);
    QJsonObject opRemoveVoice(const RemoveVoiceArgs &args);
    QJsonObject opVoiceoverFromSubtitles(const VoiceoverFromSubtitlesArgs &args);
    QJsonObject opGetTeleprompter(const GetTeleprompterArgs &args);
    QJsonObject opSetTeleprompter(const SetTeleprompterArgs &args);

    // procedural
    QJsonObject opProceduralAuthoringGuide(const ProceduralAuthoringGuideArgs &args);
    QJsonObject opListProcedurals(const ListProceduralsArgs &args);
    QJsonObject opListMaterialPresets(const ListMaterialPresetsArgs &args);
    QJsonObject opCreateProcedural(const CreateProceduralArgs &args);
    QJsonObject opUpdateProcedural(const UpdateProceduralArgs &args);
    QJsonObject opGetProceduralSource(const GetProceduralSourceArgs &args);
    QJsonObject opDeleteProcedural(const DeleteProceduralArgs &args);
    QJsonObject opSaveProceduralToLibrary(const SaveProceduralToLibraryArgs &args);
    QJsonObject opAcceptSceneCode(const AcceptSceneCodeArgs &args);
    QJsonObject opAddProcedural(const AddProceduralArgs &args);
    QJsonObject opListSceneTemplates(const ListSceneTemplatesArgs &args);
    QJsonObject opAddSceneTemplate(const AddSceneTemplateArgs &args);
    QJsonObject opReplaceSceneTemplate(const ReplaceSceneTemplateArgs &args);
    QJsonObject opEvaluateProcedural(const EvaluateProceduralArgs &args);
    QJsonObject opListSceneNodes(const ListSceneNodesArgs &args);
    QJsonObject opSceneGraphGet(const SceneGraphGetArgs &args);
    QJsonObject opSceneGraphUpdate(const SceneGraphUpdateArgs &args);
    QJsonObject opSceneToScript(const SceneToScriptArgs &args);

    // generators
    QJsonObject opListGenerators(const ListGeneratorsArgs &);
    QJsonObject opAddGenerator(const AddGeneratorArgs &args);
    QJsonObject opSetGenerator(const SetGeneratorArgs &args);

    AppController *m_controller = nullptr;
};

} // namespace drift::mcp
