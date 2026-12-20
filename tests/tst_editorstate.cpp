#include <algorithm>
#include "app/bin/AssetPreviewController.h"
#include "app/color/ColorController.h"
#include "app/jobs/audio/DenoiseController.h"
#include "app/jobs/render/BakeController.h"
#include "app/jobs/render/BakeFingerprint.h"
#include "core/base/CacheRoot.h"
#include "engine/encode/MediaEditor.h"
#include "engine/encode/bake/BakeFile.h"
#include "app/jobs/audio/AudioAlignController.h"
#include "app/jobs/vision/DepthController.h"
#include "app/jobs/vision/FaceTrackingController.h"
#include "app/mcp/McpController.h"
#include "app/jobs/vision/RestoreController.h"
#include "app/jobs/vision/SceneDetectController.h"
#include "app/jobs/vision/SegmentationController.h"
#include "app/jobs/vision/TrackingController.h"
#include "app/jobs/audio/TtsController.h"
#include "app/jobs/audio/VoiceLibrary.h"
#include "app/editor/keymap/Keymap.h"
#include "app/editor/keymap/KeymapCatalog.h"
#include "engine/packages/animations/AnimationCatalog.h"
#include "app/editor/keymap/KeymapPresets.h"
#include "app/editor/sessions/CurveEditorController.h"
#include "app/editor/sessions/SubtitleController.h"
#include "app/jobs/vision/StabilizeController.h"
#include "app/bin/MediaBinController.h"
#include "app/editor/InterchangeController.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/sessions/SpeedCurveController.h"
#include "ui/preview/PreviewController.h"
#include "ui/imageproviders/slipframe/SlipFrameUrl.h"
#include "ui/preview/Outliner3dModel.h"
#include <QKeyEvent>
#include <QtTest>

#include "core/project/media/SourceFrameFit.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include "core/shapes/ShapePath.h"
#include "core/text/TextPresetStore.h"
#include "engine/render2d/shapes/UserShapeStore.h"
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QUrl>
#include <QUuid>
#include <QByteArray>
#include <QCryptographicHash>
#include <QBuffer>

#include <QScopeGuard>
#include <QClipboard>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QAbstractItemModel>
#include <zlib.h>

#include <filesystem>

#include "TestClipLayout.h"
#include "playback/preview/CompositorService.h"
#include "app/jobs/vision/SegmentationPlan.h"
#include "engine/decode/hw/HwAccel.h"
#include "engine/encode/MediaEditor.h"
#include "engine/decode/probe/MediaProbe.h"
#include "engine/encode/proxies/ProxyNaming.h"
#include "engine/encode/proxies/ReverseProxyCache.h"
#include "app/editor/PreferencesController.h"
#include "app/editor/sessions/KeyframeController.h"
#include "app/editor/sessions/KeyframeCurvesModel.h"
#include "app/editor/sessions/KeyframeInteraction.h"
#include "app/editor/sessions/KeyframeRowsModel.h"
#include "app/editor/sessions/KeyframeSelection.h"
#include "app/editor/sessions/KeyframeTimeView.h"
#include "app/editor/sessions/MaskStackModel.h"
#include "app/jobs/vision/TrackerListModel.h"
#include "engine/compositor/FrameCompositor.h"
#include "engine/compositor/GpuCompositor.h"
#include "engine/tracking/MotionTracking.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "app/editor/AppController.h"
#include "app/mcp/ViewJson.h"
#include "app/editor/AppControllerDetail.h"
#include "app/editor/appcontroller/AppControllerInternal.h"
#include "app/mcp/McpDetail.h"
#include "app/editor/TimelineClipsModel.h"
#include "app/editor/sessions/SubtitleCueFilterModel.h"
#include "ui/timeline/TimelineLayout.h"
#include "ui/timeline/TimelineTrackItem.h"
#include "ui/timeline/TimelineViewState.h"
#include "app/bin/AssetLibrary.h"
#include "app/bin/SourceLabController.h"
#include "app/jobs/JobRegistry.h"
#include "app/online/assets/DriftAssetStore.h"
#include "ui/imageproviders/multicam/MulticamImageProvider.h"
#include "ui/imageproviders/multicam/MulticamImageStore.h"

#include "core/edit/MaskSpace.h"
#include "core/base/CameraEuler.h"
#include "engine/render3d/scene/SceneCamera3d.h"
#include "engine/tracking/MotionTracking.h"
#include "core/project/clip/Clip.h"
#include "core/animation/EasingPresetStore.h"
#include "core/effects/EffectStackStore.h"
#include "core/interchange/premiere/MogrtReader.h"
#include "core/interchange/KdenliveReader.h"
#include "core/interchange/ResolveReader.h"
#include "core/interchange/EdlReader.h"
#include "core/interchange/OtioReader.h"
#include "core/project/Project.h"
#include "core/edit/TimelineOps.h"
#include "engine/encode/export/Exporter.h"
#include "engine/encode/writers/MatteWriter.h"
#include "app/editor/ProjectFileController.h"
#include <QPainter>
#include "core/effects/Mask.h"
#include "app/editor/sessions/MaskEditSession.h"
#include "app/editor/sessions/MaskingController.h"
#include "app/editor/sessions/PathEditSession.h"
#include "core/project/Track.h"

namespace {

// notifyTracksChanged() is protected — every public edit path calls it, but a test that seeds a
// project by mutating drift::Project directly has to announce the result itself.
class TestController : public AppController
{
public:
    using AppController::AppController;
    using AppController::notifyTracksChanged;
    using AppController::m_filmstripTiles;
    using AppController::m_waveformBlocks;
};

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
} // namespace

class EditorStateTest : public QObject
{
    Q_OBJECT

private slots:
    void bakeFingerprintTracksTransitionPartner();
    void bakeFingerprintTracksTransitionsByWindow();
    void unsafeProjectIdStaysInItsFolders();
    void bakeFingerprintTracksRangeEdits();
    void bakeFingerprintIgnoresMixAndExportFlags();
    void bakeStaysFreshAfterMuteSoloAndExclude();
    void bakeFingerprintTracksTransformSpanEndMoves();
    void snapTimeEnabled();
    void addingAPositionKeyframeKeepsTheClipWhereItIs();
    void compositeFromSelectionUndoRedo();
    void compositeUsesGivenNameOrDefault();
    void compositeClipGetsAPreviewBox();
    void cameraMovesThePreviewOverlayWithThePicture();
    void cameraGizmoMovesAndTurnsTheEye();
    void flyMovesTheCameraWhenLookingThrough();
    void outlinerListsCamerasAndFollowsSelection();
    void undoRestoresEditsMadeThroughEarlierPointers();
    void compositeClipSpeedRetimesToFit();
    void importedMediaIsCentredAndResetsToItsFit();
    void fitClipToFrameFitsAndFills();
    void autoSizedTextHugsItsText();
    void transformTogetherWrapsTheSelection();
    void previewBoxFollowsIgnoreCameraAndTiltedParents();
    void transformLayerParentsPreviewBoxes();
    void transformSpanOptionsAndValidation();
    void transformLayerEntryPoints();
    void linkedVideoMovesWithItsAudioAndAdjustments();
    void pasteSelectsWhatItPastedWhenATrackIsAdded();
    void compositeTabEditUndoesFromMain();
    void removeEmptyTracksKeepsPopulatedAndUndoes();
    void compositeSeparateAudioAndRemoval();
    void newTimelineCreatesEmptyComposite();
    void createTimelineKeepsActiveTimeline();
    void newTimelineKeepsPreviousTimeline();
    void dissolveCompositeRoundTrip();
    void dissolveCompositeKeepsTrackNumbers();
    void replaceInterruptedByNewProjectClearsBusyRow();
    void retimeKeepsDisabledKeyframeTrackDisabled();
    void editRuleStaticWithRecordOffSetsStaticValue();
    void editRuleStaticWithRecordOnMakesFirstKey();
    void editRuleOnKeyUpdatesThatKey();
    void editRuleBetweenKeysAddsKey();
    void editRuleClampsKeyTimesToClip();
    void explicitKeyOnStaticPropertyKeysIt();
    void editRuleKeysOnlyChangedChannels();
    void editRuleAnchorDragKeysAnchorAndPosition();
    void typedValueFollowsEditRule();
    void effectStackCopyPasteAppendsAndRescales();
    void chromaKeyHueIsFlaggedForTheColourSwatch();
    void pastedEffectsKeepTheKeyframeGraphSelection();
    void copiedSingleEffectRoutesToTheRightList();
    void pastedAudioEffectsAreDroppedOnClipsWithNoAudio();
    void audioEffectParamsKeyframeThroughTheGenericApi();
    void pastedUnknownEffectIsKeptAndReported();
    void clipboardHasEffectsIgnoresOrdinaryText();
    void copyTextPutsTextOnClipboard();
    void savedEffectPresetAppliesToAnotherClip();
    void multiTrackAudioSelectionAndExtraction();
    void panAndChannelWaveformsPersistAndUndo();
    void undoRevertsClipPropertyEdits();
    void volumeIsAnAnimatedPropertyOnAudioClips();
    void channelCountIsKnownBeforeAnythingDecodes();
    void separateAudioCarriesAudioEffectsAndSpeedCurve();
    void addTextClip();
    void savedTextStyleRefreshesReferences();
    void inlineTextEditCommitsOneUndoStepAndCancelRestores();
    void audioAdjustmentTrackArrivesWithAClip();
    void dropShapeOnNewTrackIsOneUndo();
    void dropShapeOnTrackUsesThatTrack();
    void stickerLandsOnRequestedTrack();
    void dropEffectOnGapAddsAdjustmentLayer();
    void dropRejectsClipKindOverEmptyNonVideoTrack();
    void transitionJunctionFindsTheCut();
    void previewDropCentresOverlayInOneUndo();
    void previewClipAtCanvasPointPicksTopmost();
    void canvasSelectionCyclesVisibleUnlockedClips();
    void canvasDoubleTapEditsForegroundText();
    void compositorRequestDedupKeepsEveryOption();
    void addTextClipEmptyUsesPlaceholder();
    void addTextClipWithTextDoesNotRequestEdit();
    void addTextClipWithPresetAppliesStyle();
    void textStyleEffectsAreSwappedNotStacked();
    void solidTextTurnsFlatClipInOneUndoStep();
    void undoRedoClipAdd();
    void sourceFramingPreservesOriginalAndUndoes();
    void undoLibraryClipDropOntoExistingTrack();
    void undoTrackMute();
    void packagedProjectCarriesDerivedArtifacts();
    void undoBookmarkAdd();
    void recentFontsPersistNewestFirstAndCapped();
    void undoHistorySurvivesSaveAndLoad();
    void undoHistoryLimitDropsTheOldestSteps();
    void undoHistoryBudgetDropsStepsTheStepLimitWouldKeep();
    void undoHistoryOffKeepsNoSteps();
    void sessionUndoHistoryIsNotSaved();
    void undoHistoryLimitAppliesToALoadedHistory();
    void sessionUndoHistoryComesBackFromRecovery();
    void recoverySnapshotSkipsAnUnchangedProject();
    void savedBundleKeepsHistoryAndShrinksIt();
    void editDuringSaveKeepsProjectModified();
    void overlappingSavesRunInOrder();
    void recoveryFileIsCompressedAndRestores();
    void legacyPlainRecoveryFileStillRestores();
    void bookmarkCreationRequestsInlineName();
    void bookmarkNavigationAndToggle();
    void editPointNavigationWalksEveryClipEdge();
    void arrowKeysJogAndJumpThePlayhead();
    void storedArrowShortcutsMigrateOntoTheNewJogLayout();
    void keymapSupportsSeveralBindingsPerAction();
    void keymapRefusesAChordTakenInTheSameScope();
    void keymapClearedShortcutSurvivesARestart();
    void keymapMigratesTheLegacyShortcutsGroup();
    void keymapCapturesPunctuationKeypadAndFunctionKeys();
    void keymapDisplayTextParsesPlusAsAKey();
    void keymapTranslatesMetaOffMacAndFallsBackToDrift();
    void keymapPresetSwitchKeepsOrDiscardsOverrides();
    void keymapPresetSwitchResolvesConflictsInFavourOfOverrides();
    void keymapScopesShareChordsButNotWithinOneScope();
    void keymapCatalogIsConsistent();
    void keymapEveryPresetIsConsistent();
    void keymapCarriesBindingsOfSplitActionIds();
    void splitLeftRightUndoRestoresTheDiscardedHalf();
    void splitLeftKeepsLinkedAudioInSync();
    void splitRightKeepsLinkedAudioInSync();
    void edgeTrimRipplesFollowers();
    void edgeTrimSnapCanBeSuspended();
    void rippleDeleteMovesLinkedFollowersOnce();
    void rippleDeleteClosesOverlappingRangesByTheirUnion();
    void rippleDeleteMovesTracksJoinedThroughAThirdTrack();
    void rippleDeleteKeepsTheGapWhenAClipIsInTheWay();
    void rippleDeleteKeepsTheGapWhenALinkedTrackIsLocked();
    void rippleDeleteOfACrossfadedClipClosesOnlyItsOwnPart();
    void rippleDeleteTrimsAtSharedEdges();
    void rippleDeleteOfACrossfadedLinkedPairClosesTheFreePart();
    void rippleDeleteClosesEachGroupOnItsOwn();
    void rippleDeleteTrimsPastSeveralKeptClips();
    void rippleDeleteClosesALaterGroupAfterARefusal();
    void snapRadiusFollowsZoom();
    void splitLeftRightKeepOuterFades();
    void audioTrackTakesTransitions();
    void videoTransitionMirrorsToLinkedAudio();
    void colorGradeCreatedOnFirstDragIsOneUndoStep();
    void colorApplyToAllReplacesExistingGrade();
    void colorBypassLeavesUndoAndDirtyUntouched();
    void setEffectTextParamRejectsNonTextParams();
    void deleteLeftRightActionsCutAtThePlayhead();
    void playbackRateStepsThroughTheOfferedRates();
    void previewQualityEighthRendersAtOneEighth();
    void playbackSuspendsThumbnailAndWaveformDecoding();
    void displayRefreshRateIgnoresDriverPlaceholders();
    void workAreaMarkClearAndUndo();
    void setWorkAreaIsOneUndoStep();
    void playheadSnapsToWorkAreaWithoutSnappingToItself();
    void bookmarkSnapTarget();
    void renameClipAndAsset();
    void createRenameAndDeleteBinFolder();
    void undoingBinFolderRenameEmitsDataChanged();
    void importIntoDeletedFolderFallsBackToRoot();
    void importUnreadableUrlReportsFailed();
    void importImageSequenceAsVideoAsset();
    void importFolderMirrorsDirectoryTree();
    void importFolderMovesAlreadyImportedMediaIntoMirroredFolder();
    void importFolderSkipsSymlinkCycles();
    void importFolderStopsAtFileLimit();
    void moveAssetToFolderAndUndo();
    void moveBinFolderReparentsAndUndo();
    void moveBinFolderRefusesCycle();
    void moveBinFolderRefusesNonexistentParent();
    void deleteBinFolderMovesChildrenAndUndo();
    void removeAssetsIsOneUndoStep();
    void removeAssetsRefusesBatchWithInUseAsset();
    void removeAssetsAndClipsRemovesReferencesAndUndoesAtomically();
    void moveAssetsToFolderIsOneUndoStep();
    void addClipsFromAssetsPlacesThemSequentially();
    void moveTrackReordersAndRemapsSelection();
    void addTrackInsertsEmptyTrackByType();
    void renameTrackAndUndo();
    void projectPersistenceRoundTrip();
    void saveProjectAsDuplicatesProject();
    void projectJsonExportImportRoundTrip();
    void guidesTravelWithProject();
    void guideLibraryEditing();
    void projectJsonImportRejectsGarbageAndLeavesTimeline();
    void legacyStabilizedRenderBecomesBinAsset();
    void stabilizeRendersRangeIntoBinAndSwapsClip();
    void sourceLabRangeCrudUndoRedo();
    void sourceLabMakeSubclipsIsOneUndoStep();
    void sourceLabRecipePureTrimCrop();
    void sourceLabPureTrimCropReplaceIsOneUndoStep();
    void sourceLabPureTrimCropCopyKeepsCrop();
    void sourceLabReplaceWithSpeedRebasesEverything();
    void loadRelinksVerifiedProResTranscodes();
    void sourceLabStreamCopyPlanReportsSnappedIn();
    void mogrtImportIntoExistingProject();
    void newProjectClearsEverything();
    void interchangeEntryPointsAndImport();
    void projectSetupOnPristineProjectStaysClean();
    void projectFpsCanChangeAfterSetup();
    void projectSetupAnnouncesEveryChange();
    void darkModePreferencePersistsAcrossSessions();
    void uiScalePersistsAcrossSessions();
    void uiLanguagePersistsAcrossSessions();
    void invertTimelineScrollPersistsAcrossSessions();
    void decodeModePickerListsOnlyWorkingBackends();
    void decodeModePickerMarksOffGpuBackends();
    void exportFrameRatePersistsAcrossSessions();
    void exportCurrentFrameWritesProjectResolutionPng();
    void fitSourceFrameToStraightenInvokable();
    void exportAudioOnlyIsExposedWhileExporting();
    void completedExportTracksOnlyTheCurrentFile();
    void lastExportSettingsNormalisesStringTypedValues();
    void textStyleBlendModeKeyframesAndEffects();
    void textRoleEditRoundTrip();
    void previewSetTextRectResizesTheFrame();
    void previewDragUndoEdges();
    void fontCatalogIsExposedToQml();
    void effectBrowserCategoriesAndApply();
    void multiSelectClipboardGuidesAndShortcuts();
    void addTransitionBetweenAdjacentClips();
    void addTransitionBetweenAdjacentTextClips();
    void clipAnimationUndoRestoresKind();
    void applyClipAnimationPresetCases();
    void applyClipAnimationPresetAudioOnlyFades();
    void fadeCurvesAreIndependentPerEdge();
    void setTransitionKindAndDurationPersist();
    void replaceTransitionOnDrop();
    void overlapDoesNotAutoApplyCrossfade();
    void trimmingOverlapClampsStaleTransitionDuration();
    void trimPushesOneUndoStepAndMarksDirty();
    void commitTrimSendsOneTimelineNotification();
    void commitTrimWithoutMovementLeavesNoUndoStep();
    void trimmingCarriesTheLinkedAudioPartner();
    void previewTrimMatchesTheCommittedTrim();
    void previewSlipMatchesCommit();
    void slipDeltaForDragFollowsThePointer();
    void previewSlipRefusesWhatSlipRefuses();
    void previewSlipFrameUrls();
    void slipFrameIdRoundTrips();
    void slipToolShortcut();
    void compositorStreamsTakeTurns();
    void movedClipDoesNotSnapToItsOwnEdges();
    void snapTargetsStillIncludeOtherClips();
    void trimClickWithoutMovementLeavesNoUndoStep();
    void trimClipRightRejectsANoOpMove();
    void tracksCacheIsInvalidatedByEveryMutation();
    void removeTransitionDoesNotMoveOverlappingClips();
    void editsCannotOverlapAClipCompletely();
    void separateAudioFromCombinedClip();
    void mergeSelectedSubtitleClips();
    void mergeAllSubtitlesOnTrackIgnoresSelection();
    void mergeTwoMediaClipsUnchanged();
    void exportSubtitleFileTimelineTimes();
    void subtitleApplyTextIsOneUndoStep();
    void subtitleWordEditsAreUndoableAndLock();
    void subtitleApplyTextKeepsSourceWhenStartMatches();
    void subtitleApplyTextExtendsClipDuration();
    void subtitleToolsScopePreviewAndUndo();
    void subtitleSelectionModes();
    void subtitleActiveCueFollowsPlayhead();
    void subtitleCueModelNotifications();
    void subtitleCueFilterModel();
    void subtitleFileRoundTripVtt();
    void generateSubtitlesRefusesOverlappingSources();
    void separatedAudioTracksMirrorVideoHierarchy();
    void linkedAudioUnlinkAndMove();
    void linkUnrelatedClipsMoveTogetherKeepTiming();
    void pastedAndDuplicatedClipsAreNotLinkedToTheOriginal();
    void copiedExtractedAudioPointsAtTheCopiedVideo();
    void deleteLinkedPairTogetherAndUnlinkedClipAlone();
    void linkedFadeCurveSyncsPartner();
    void customFadeCurveSessionApplyAndCancel();
    void animationCurveSessionIsSeparateFromFade();
    void clipAnimationKindsListsBuiltins();
    void textSlotsOfferShaderAnimations();
    void bezierFadeCurveSessionKeepsItsMode();
    void transitionCurveSessionApplyAndCancel();
    void keyframeGraphPropertySelection();
    void keyframesCanBeDisabledPerProperty();
    void linkedScaleKeyframesUndoTogether();
    void linkedPositionKeyframesAndTangents();
    void movingAKeyframeKeepsItsShapeAndRefusesCollisions();
    void segmentEasingAppliesAndUndoes();
    void segmentEasingFunctionRoundTrip();
    void segmentEasingMirrorsLinkedPosition();
    void easingPresetStoreSaveRenameDelete();
    void effectParamKeyframes();
    void keyframeRowsListEffectParamsAndChannels();
    void keyframeStaticChannelsReadTheStoredValue();
    void keyframeBatchOpsAreOneUndoStep();
    void keyframeAddMirrorsPositionAndKeysScaleAlone();
    void keyframeClearRestoresStaticHome();
    void keyframeMoveKeepsTangentsAndHold();
    void keyframePreviewMoveRoundTripKeepsKeys();
    void keyframePreviewMoveIsOneUndoStep();
    void keyframePreviewStretchScalesOffsetAndTangent();
    void keyframeCopyPasteRemapsEffectsAndSkipsOutOfRange();
    void keyframeRowsModelDiffsRebuildsAndNavigates();
    void keyframeMoveReportsCollisions();
    void keyframeNudgesFoldIntoOneUndoStep();
    void keyframeScaleMoveLeavesPositionKeysAlone();
    void keyframeCurvesModelHitTestsMarqueesAndFits();
    void keyframeScaleMathMatchesTheCanvasBox();
    void depthEffectEditorStateResolvesHandles();
    void behindSubjectTargetsAChosenClip();
    void effectRemovalRemapsGraphSelection();
    void denoiseAddsCleanedClipOnTrackAbove();
    void audioRecordingVoiceoverWorkflow();
    void lockedTrackRejectsEdits();
    void splitShortcutFollowsSelection();
    void quickActionsRunThroughTriggerAction();
    void lockedTimelineRemovalRefusedWhicheverTimelineIsOpen();
    void removeAssetsRefusesLockedTimeline();
    void dissolveLastInstanceOfLockedTimelineRefused();
    void dissolveWithOtherInstancesLeftIgnoresLockedInnerTrack();
    void lockInOtherTimelineLeavesUnrelatedEditsAlone();
    void audioMixerTrackControlsAndMetering();
    void activeAudioClipFollowsSolo();
    void beatGridStaleOnSolo();
    void speedCurveOnAudioClipRetimesAndReplaces();
    void waveformPeaksForSourceRangeSlicesToTheTrimmedWindow();
    void speedCurveSessionExposesTrimmedSourceWindow();
    void shapeStylePartialUpdateAndUndo();
    void shapeLayersAndKeyframes();
    void shapeConvertToPathKeepsOutlineAndUndoes();
    void shapeContoursRefitKeepsVerticesOnScreen();
    void shapePathKeysInterpolateThroughTheApi();
    void shapeUserLibraryRoundTrip();
    void replaceSourceRebindsClipsAndClampsTrim();
    void linkProxyValidatesAndCountsMatches();
    void proxyGenerationWritesBesideSource();
    void proxyGenerationWritesToChosenFolder();
    void chosenFolderProxyIsFoundAfterReload();
    void proxiesInPreviousFolderAreNotFoundUntilChosenAgain();
    void besideProxyIsStillFoundAfterSwitchingToFolder();
    void missingProxyFolderFallsBackToCache();
    void removingProxiesDeletesFolderAndBesideCopies();
    void reverseRenderFallsBackToCacheWhenFolderIsMissing();
    void reverseRenderWritesToChosenFolder();
    void proxyGenerationFallsBackToCacheWhenFolderIsReadOnly();
    void reverseRenderWritesBesideSource();
    void reverseRenderFallsBackToCacheWhenFolderIsReadOnly();
    void replaceSourceRefusesADifferentKind();
    void exportImageWritesPngAndJpeg();
    void startupProjectUrlFromArguments();
    void multicamSessionDoesNotMutateTheProject();
    void multicamRecutSplitsAnInterval();
    void multicamCancelIsIdentity();
    void multicamSaveSeparateWritesGappedClips();
    void multicamSaveCombinedFlattensOntoTopmost();
    void multicamSlicesOfOneAngleGetDistinctNames();
    void multicamSessionEndsWithTheProject();
    void multicamSessionPublishesADecodedTilePerAngle();
    void multicamProviderServesTilesByAngleIdWithRevisionQuery();
    void multicamSetUpBuildsAWorkingRigFromTheBin();
    void adjustmentLayerCreationAndCompositing();
    void clipEffectsLiveOnALinkedAdjustmentLane();
    void addedEffectsGetALaneAndTheClipStaysSelected();
    void splittingAGradedClipKeepsEffectsOnBothHalves();
    void agentCallNotificationsFollowThePreference();
    void settingsExportImportKeepsTheFileShape();
    void deletingWithEffectsAlsoHandlesASelectedAdjustment();
    void deletingWithEffectsDoesNotRippleTheLane();
    void deletingAGradedClipWithEffectsRemovesThem();
    void deleteWithEffectsIsOfferedForWhatItWouldRemove();
    void removeAllEffectsStripsTheClipAndKeepsMasks();
    void removeAllEffectsKeepsTheSelectionOnItsClips();
    void splitPiecesGetDistinctNames();
    void redoDoesNotLeaveTheSelectionOnANeighbour();
    void undoRedoKeepsASelectedTransition();
    void redoKeepsPinnedAdjustmentsOnTheirClips();
    void redoAfterASpeedDragKeepsTheGradeOnTheClip();
    void transitionPartnerIsTheNearestClipNotTheEarliest();
    void linkedAdjustmentFollowsItsClip();
    void deletingAClipUnlinksRatherThanStrandsItsAdjustment();
    void cutoutLandsAsAMaskLayerOnTheClipsOwnLane();
    void objectMaskPlanSpansTheWholeClip();
    void objectMaskReverseDecodeOrder();
    void refiningAnObjectMaskSwapsItsMatteInOneUndoStep();
    void maskRoundTripsThroughTheInspectorMap();
    void resetMaskRestoresDefaultsInOneUndoStep();
    void resetMediaMaskKeepsItsMatte();
    void maskScalarsKeyframeThroughTheGenericApi();
    void maskEditsKeepTheirKeyframes();
    void replacingMaskGeometryDropsItsAnimation();
    void adjustmentMatteContinuesAfterSplit();
    void freeformMaskPointsAreEditable();
    void maskEditorStateResolvesTheHostFrame();
    void maskingFrameFollowsTheSelectedClip();
    void selectingAMaskClipTurnsOnThePreviewHandles();
    void droppingAMaskOnAClipStacksAndSelectsIt();
    void droppingAMaskOnEmptyTrackSpaceMakesALaneClip();
    void droppingAMaskAssetOnAClipPinsAMatte();
    void convertClipToMaskMakesALaneMatteBelow();
    void useTextClipAsSequenceMask();
    void assetMaskRoleRoundTripsThroughUndo();
    void addingAnEffectSelectsTheAdjustmentCarryingIt();
    void effectAdjustmentReportsItsSourceClipsFaceState();
    void standaloneMaskAdjustmentGetsAnEditorFrame();
    void maskingTargetFollowsSelection();
    void maskingStackListsPinnedMasks();
    void maskingStandaloneAdjustmentHasOneMask();
    void maskingPolygonMaskIsCreated();
    void clipShapeReplacesItsMaskAndOriginalRemovesOnlyIt();
    void clipReframeKeepsTheBoxAndOneUndoStep();
    void maskingPathKeysAnimateShape();
    void maskingInsertPointUpdatesPathKeys();
    void maskEditSessionMovesVertexOnStaticMask();
    void maskEditSessionMovesVertexOnPathKeyedMask();
    void maskEditSessionMovesKeyframedRect();
    void pathEditSessionEditsPathKeyedMaskOutline();
    void pathEditSessionEditsShapePathAndCancels();
    void maskEditSessionResizeRotateAndSnap();
    void maskEditSessionResizeFromCenter();
    void maskLockAspectPersistsAndGatesCornerResize();
    void maskEditSessionNudgeAndBars();
    void trackingTranslationDrivesMaskKeys();
    void trackingPlanarConvertsRectangleToFreeform();
    void trackingFollowClipOffsetsTransformKeys();
    void trackingStabilizeClipHoldsTheAnchor();
    void trackingStabilizeClipFollowsRotationAndZoom();
    void trackingStabilizeFillZoomCoversTheCanvas();
    void trackingStabilizeIsOnePerClipAndSurvivesJson();
    void trackingStabilizeCameraHoldsAPointTrack();
    void trackingStabilizeCameraSolvesAPlanarTrack();
    void trackingStabilizeCameraFillZoomCoversTheCanvas();
    void trackingClearSamplesKeepsUserKeysAndEarlierSamples();
    void trackingSurvivesProjectRoundTrip();
    void trackingFollowsMovingSquareBothWays();
    void trackingSingleFrameStepKeepsLaterSamples();
    void trackingUndoRevertsOnlyTheTracker();
    void trackingCorrectPlanarCornersAwayFromReference();
    void trackingDrivesStandaloneAdjustmentMaskInCanvasSpace();
    void trackingCorrectionDropsStaleSamplesAndReappliesTargets();
    void trackingFrameKeepsAGhostMarkerOffTheTrackedSpan();
    void maskStackModelListsRolesAndShapeKeys();
    void trackerShortcutsAreRegistered();
    void everyListedActionCanBeBound();
    void trackingClipIdOverloadsMatchTheIndexCalls();
    void maskStackModelCarriesTrackerRoles();
    void maskingBlurAreaMovesMaskToEffectLayerInOneUndoStep();
    void maskingBlurAreaRefusesCutouts();
    void trackingEnsureMaskTrackerReusesAndIsOneUndoStep();
    void trackingDraggingATrackedMaskWritesAUserKey();
    void trackingFollowFromTheFollowersSide();
    void maskingBrushFixesACutoutFrameAsAPatch();
    void maskingCutoutPatchSurvivesInspectorEdits();
    void trackerListModelKeepsSelectionAndFiltersCandidates();
    void segmentationNearestPointPicksTheClosestWithinTolerance();
    void maskingBrushOpacityCapsASingleStroke();
    void maskingClearWithoutBrushMaskCreatesNothing();
    void maskingUndoWaitsForBrushSave();
    void maskingSweepDropsUnreferencedBrushMattes();
    void maskingBrushPaintsAndErases();
    void maskingBrushPressureScalesTheRadiusPerPoint();
    void maskingStrokeBeginAddEndCommitsByClipId();
    void maskingStrokeIgnoresNonMediaAndCancels();
    void maskingBrushStrokeCreatesAndUpdatesAMatte();
    void maskingBrushStrokesChainBeforeSaving();
    void freeformPointsCrossToQmlAsNamedFields();
    void trackMovesAndDeletesCarryTheirAdjustmentLanes();
    void projectV3MigratesEffectsOntoAdjustmentLanes();
    void adjustmentMovesBetweenStandaloneAndNested();
    void trackRowHeightsForAdjustmentsAndLanes();
    void collapsedLanesAndEmptyLaneCleanup();
    void emptyLaneRemovedWithLastClip();
    void overlappingAdjustmentsGetASecondLane();
    void multiClipMoveLeftPreservesSelectionAndRelativeSpacing();
    void multiClipMoveCrossTracks();
    void multiClipMoveCrossTracksWithLinkedPartners();
    void moveClipToNewTrackIsOneUndoStep();
    void moveClipToNewTrackRefusedByLockedPartnerReportsIt();
    void pasteAttributesToMultipleClips();
    void clipsModelFeedsDelegateRequiredProperties();
    void clipsModelNotifiesOnlyTheClipThatChanged();
    void clipsModelInsertsAndRemovesWithoutReset();
    void clipsModelDerivesGapsAndOverlaps();
    void closeGapBeforeFirstClipMovesTrackToStart();
    void closeGapOnAllTracksKeepsUnlinkedAudioInSync();
    void closeGapOnAllTracksReportsBlockedAndLockedTracks();
    void closeGapOnAllTracksActsOnOpenTimelineOnly();
    void closeGapOnAllTracksFindsAClipEndingOnTheGapStart();
    void closeGapOnAllTracksRefusesWithNamesAndChangesNothing();
    void timelineLayoutCullsTilesAndHits();
    void trackItemOverlaysFollowSelection();
    void trackItemExposesDrawnClipsToAccessibility();
    void tracksCarriesLayoutOnlyWhileClipAtStaysFull();
    void trackFitAnswersForAKindMatchTheAssetForms();
    void provisionalKindReadsTheExtensionAlone();
    void importFileNameStaysStorable();
    void splatInputsAreModelPaths();
    void convertToProResTranscodesAndRelinks();
    void convertToProResNeverTouchesExistingFiles();
    void loadVegasProjectViaInterchange();
};

// A file dragged in from the file manager has no bin row yet, so the timeline's drop preview
// has to ask about a bare media kind. Those answers must agree with the asset-index forms,
// because one drop uses the kind form to promise a landing spot and the asset form to place
// the clip once the import has actually produced a row.
void EditorStateTest::trackFitAnswersForAKindMatchTheAssetForms()
{
    AssetLibrary library;
    AppController state(&library);

    QCOMPARE(state.trackTypeForKind(QStringLiteral("video")), QStringLiteral("video"));
    QCOMPARE(state.trackTypeForKind(QStringLiteral("audio")), QStringLiteral("audio"));
    // Stills are not video: they live on a shape track, same as vectors and models.
    QCOMPARE(state.trackTypeForKind(QStringLiteral("image")), QStringLiteral("shape"));
    QCOMPARE(state.trackTypeForKind(QStringLiteral("vector")), QStringLiteral("shape"));
    // An unknown spelling falls back to video rather than to nothing, so a drag of something
    // the probe has not classified yet still gets offered a track.
    QCOMPARE(state.trackTypeForKind(QStringLiteral("mystery")), QStringLiteral("video"));

    // Out of range answers false rather than reaching into the track list.
    QVERIFY(!state.trackAcceptsKind(-1, QStringLiteral("video")));
    QVERIFY(!state.trackAcceptsKind(9999, QStringLiteral("video")));

    const QList<TrackView> tracks = state.tracks();
    QVERIFY(!tracks.isEmpty());
    for (int i = 0; i < tracks.size(); ++i) {
        const QString type = tracks.at(i).type;
        QCOMPARE(state.trackAcceptsKind(i, QStringLiteral("video")),
                 type == QStringLiteral("video"));
        QCOMPARE(state.trackAcceptsKind(i, QStringLiteral("audio")),
                 type == QStringLiteral("audio"));
        QCOMPARE(state.trackAcceptsKind(i, QStringLiteral("image")),
                 type == QStringLiteral("shape"));
    }
}

// The guess the drag preview runs on: extension only, on files that need not exist and are
// certainly not open yet. Anything that is not media at all answers empty, so a dragged
// document promises no landing spot rather than a wrong one.
void EditorStateTest::provisionalKindReadsTheExtensionAlone()
{
    AssetLibrary library;
    QCOMPARE(library.provisionalKindForUrl(QUrl::fromLocalFile(QStringLiteral("/nowhere/a.mp4"))),
             QStringLiteral("video"));
    QCOMPARE(library.provisionalKindForUrl(QUrl::fromLocalFile(QStringLiteral("/nowhere/a.WAV"))),
             QStringLiteral("audio"));
    QCOMPARE(library.provisionalKindForUrl(QUrl::fromLocalFile(QStringLiteral("/nowhere/a.png"))),
             QStringLiteral("image"));
    QVERIFY(library.provisionalKindForUrl(QUrl::fromLocalFile(QStringLiteral("/nowhere/n.txt")))
                .isEmpty());
    QVERIFY(library.provisionalKindForUrl(QUrl()).isEmpty());
}

// The name an Android import copy is written under comes from the document provider, not from a
// filesystem, so it has to be made storable before anything opens a file with it. What survives
// matters as much as what does not: the extension is what every kind guess downstream reads.
void EditorStateTest::importFileNameStaysStorable()
{
    // Ordinary names, punctuation included, are left exactly as they are.
    QCOMPARE(AssetLibrary::sanitizedImportFileName(QStringLiteral("test(1).mp3")),
             QStringLiteral("test(1).mp3"));
    QCOMPARE(AssetLibrary::sanitizedImportFileName(QStringLiteral("a b & c [take 2]#1.mp4")),
             QStringLiteral("a b & c [take 2]#1.mp4"));

    // Separators would write the copy outside its own import directory.
    QCOMPARE(AssetLibrary::sanitizedImportFileName(QStringLiteral("../../etc/passwd.mp4")),
             QStringLiteral(".._.._etc_passwd.mp4"));

    // Reserved on the volumes app data can land on, and rejected there rather than stored.
    QCOMPARE(AssetLibrary::sanitizedImportFileName(QStringLiteral("12:30 <clip>?*|\"x\".mov")),
             QStringLiteral("12_30 _clip_____x_.mov"));
    QCOMPARE(AssetLibrary::sanitizedImportFileName(QStringLiteral("bell\a\ttab.wav")),
             QStringLiteral("bell__tab.wav"));

    // Trailing dots and spaces are dropped by those volumes rather than stored, so the name that
    // comes back would not be the name the copy was written under.
    QCOMPARE(AssetLibrary::sanitizedImportFileName(QStringLiteral("clip.mp4.  ")),
             QStringLiteral("clip.mp4"));

    // Nothing usable left at all still has to name a file.
    QCOMPARE(AssetLibrary::sanitizedImportFileName(QStringLiteral("   ")),
             QStringLiteral("import.bin"));
    QCOMPARE(AssetLibrary::sanitizedImportFileName(QStringLiteral("..")),
             QStringLiteral("import.bin"));
    QCOMPARE(AssetLibrary::sanitizedImportFileName(QString()), QStringLiteral("import.bin"));

    // Long names are cut to fit an encrypted volume's real budget, and the extension survives —
    // with room to spare for the ".part" the copy is staged under.
    const QString longName = QString(400, QLatin1Char('x')) + QStringLiteral(".mp4");
    const QString cut = AssetLibrary::sanitizedImportFileName(longName);
    QVERIFY(cut.toUtf8().size() <= 120);
    QVERIFY(cut.endsWith(QStringLiteral(".mp4")));
    QVERIFY(cut.size() > 4);

    // Multi-byte characters are counted as bytes, and a cut never strands half a surrogate pair.
    const QString emoji = QStringLiteral("🎬").repeated(200) + QStringLiteral(".mov");
    const QString cutEmoji = AssetLibrary::sanitizedImportFileName(emoji);
    QVERIFY(cutEmoji.toUtf8().size() <= 120);
    QVERIFY(cutEmoji.endsWith(QStringLiteral(".mov")));
    QCOMPARE(cutEmoji, QString::fromUtf8(cutEmoji.toUtf8()));
}

void EditorStateTest::addingAPositionKeyframeKeepsTheClipWhereItIs()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-0");
    clip.type = drift::ClipType::Video;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcOut = clip.timelineDuration;
    clip.positionX.setKeyframe(0, 700.0);
    state.project()->tracks()[0].clips.append(clip);
    state.project()->ensureTrackIds();

    const QSizeF canvas(state.project()->width(), state.project()->height());
    const drift::TimeUs at = drift::secondsToUs(1.0);
    const auto layout = [&] { return drift::clipLayoutAt(state.project()->tracks()[0].clips[0], at, canvas); };
    const drift::ClipLayout before = layout();
    QCOMPARE(before.posX, 700.0);
    QCOMPARE(before.posY, canvas.height() / 2.0);

    for (const bool linked : {true, false}) {
        state.setPositionLinked(linked);
        state.project()->tracks()[0].clips[0].positionY = {};
        QVERIFY(state.setClipKeyframe(0, 0, QStringLiteral("positionX"), 1.0, before.posX));
        QCOMPARE(layout().posX, before.posX);
        QCOMPARE(layout().posY, before.posY);
        QVERIFY(state.setClipKeyframe(0, 0, QStringLiteral("positionY"), 1.0, before.posY));
        QCOMPARE(layout().posX, before.posX);
        QCOMPARE(layout().posY, before.posY);
    }
}

void EditorStateTest::snapTimeEnabled()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(true);
    QCOMPARE(state.snapTime(0.0), 0.0);
    QVERIFY(state.snapTime(1.234) >= 0.0);
}

void EditorStateTest::audioAdjustmentTrackArrivesWithAClip()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    state.setPlayheadSeconds(2.0);
    state.addAdjustmentTrack(QStringLiteral("audioEffects"));

    const drift::Track &track = state.project()->tracks().at(state.selectedTrack());
    QVERIFY(track.isAdjustment());
    const drift::Clip &clip = track.clips.at(state.selectedClip());
    QCOMPARE(clip.type, drift::ClipType::Adjustment);
    QCOMPARE(clip.adjustmentKind, drift::AdjustmentKind::AudioEffects);
    QCOMPARE(clip.timelineStart, drift::secondsToUs(2.0));

    state.undo();
    for (const drift::Track &t : state.project()->tracks())
        QVERIFY(!t.isAdjustment());
}

void EditorStateTest::savedTextStyleRefreshesReferences()
{
    QStandardPaths::setTestModeEnabled(true);
    auto &store = drift::TextPresetStore::instance();
    store.reload();
    const auto restore = qScopeGuard([&] {
        QStandardPaths::setTestModeEnabled(false);
        store.reload();
    });

    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Source"), 0.0);
    const int track = state.selectedTrack();
    const int source = state.selectedClip();
    const QString id = state.saveTextStyleAsPreset(track, source, QStringLiteral("Saved style regression"));
    QVERIFY(drift::isUserTextPresetId(id));
    const auto removePreset = qScopeGuard([&] { store.remove(id); });

    state.addTextClip(QStringLiteral("Older look A"), 6.0, id, track);
    const int older = state.selectedClip();
    state.addTextClip(QStringLiteral("Older look B"), 12.0, id, track);
    const int gallery = state.selectedClip();
    state.addTextClip(QStringLiteral("Locally edited"), 18.0, id, track);
    const int local = state.selectedClip();
    state.addTextClip(QStringLiteral("Unrelated"), 24.0, {}, track);
    const int unrelated = state.selectedClip();

    auto style = [&](int index) { return state.clipAt(track, index).textStyle; };
    auto setSize = [&](int index, int size) {
        auto next = style(index);
        next.pixelSize = size;
        state.setTextStyle(track, index, next);
    };
    const int originalSize = style(source).pixelSize;
    setSize(local, 121);
    setSize(source, 91);
    const QVariantMap saved = state.updateTextStylePreset(track, source, QStringLiteral("preset"));
    QVERIFY(saved.value(QStringLiteral("ok")).toBool());
    QCOMPARE(saved.value(QStringLiteral("updatedCount")).toInt(), 0);
    state.project()->tracks()[track].clips[gallery].textStyle.keyframes[QStringLiteral("pixelSize")]
        .setKeyframe(0, 75.0);
    QCOMPARE(style(gallery).pixelSize, originalSize);
    QCOMPARE(style(local).packId, id);

    const auto reopened = drift::Project::fromJson(state.project()->toJson());
    QVERIFY(reopened);
    const auto &olderStyle = reopened->tracks().at(track).clips.at(older).textStyle;
    QVERIFY(!olderStyle.presetStyleFingerprint.isEmpty());
    QCOMPARE(olderStyle.presetStyleFingerprint,
             state.project()->tracks().at(track).clips.at(older).textStyle.presetStyleFingerprint);

    // Elements authored before revision tracking only have the preset id and original look.
    state.project()->tracks()[track].clips[gallery].textStyle.presetStyleFingerprint.clear();
    store.reload();
    QVERIFY(state.textPresetStatus(track, gallery).value(QStringLiteral("outdated")).toBool());
    QVERIFY(state.textPresetStatus(track, local).value(QStringLiteral("modified")).toBool());
    const QVariantMap targets = state.textPresetTargets(id, -1, -1);
    QCOMPARE(targets.value(QStringLiteral("matchingCount")).toInt(), 2);
    QCOMPARE(targets.value(QStringLiteral("modifiedCount")).toInt(), 1);

    QVERIFY(state.refreshTextStyle(track, older, false));
    QCOMPARE(style(older).pixelSize, 91);
    QVERIFY(!state.refreshTextStyle(track, local, false));
    const QVariantMap applied = state.applySavedTextPreset(id, true);
    QVERIFY(applied.value(QStringLiteral("ok")).toBool());
    QCOMPARE(applied.value(QStringLiteral("updatedCount")).toInt(), 1);
    QCOMPARE(applied.value(QStringLiteral("preservedCount")).toInt(), 1);
    QCOMPARE(style(gallery).pixelSize, 91);
    QCOMPARE(style(local).pixelSize, 121);
    QCOMPARE(style(unrelated).pixelSize, originalSize);

    QVERIFY(state.refreshTextStyle(track, local, true));
    QCOMPARE(style(local).pixelSize, 91);
    QVERIFY(!state.textPresetStatus(track, local).value(QStringLiteral("modified")).toBool());
    QCOMPARE(state.project()->tracks().at(track).clips.at(local).textContent,
             QStringLiteral("Locally edited"));

    setSize(local, 131);
    setSize(source, 98);
    QCOMPARE(state.updateTextStylePreset(track, source, QStringLiteral("matching"))
                 .value(QStringLiteral("updatedCount")).toInt(), 2);
    QCOMPARE(style(local).pixelSize, 131);
    const QVariantMap overwrite = state.applySavedTextPreset(id, false);
    QCOMPARE(overwrite.value(QStringLiteral("updatedCount")).toInt(), 1);
    QCOMPARE(style(local).pixelSize, 98);
    const auto &keys = state.project()->tracks().at(track).clips.at(gallery).textStyle.keyframes;
    QVERIFY(keys.contains(QStringLiteral("pixelSize")));
    QCOMPARE(keys.value(QStringLiteral("pixelSize")).evaluateAt(0), 75.0);

    setSize(source, 104);
    const QString copy = state.saveTextStyleAsPreset(track, source, QStringLiteral("Saved style variant"));
    QVERIFY(drift::isUserTextPresetId(copy));
    QVERIFY(copy != id);
    const auto removeCopy = qScopeGuard([&] { store.remove(copy); });
    QCOMPARE(style(source).packId, copy);
    QCOMPARE(store.presetForId(copy)->style.pixelSize, 104);
    QCOMPARE(store.presetForId(id)->style.pixelSize, 98);
}

void EditorStateTest::addTextClip()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    QVERIFY(state.durationSeconds() > 0.0);
    QCOMPARE(state.selectedClip(), 0);
}

// The inline editor: live text with the preedit rendered but never stored, geometry in canvas
// px, one undo step on commit and none on cancel.
void EditorStateTest::inlineTextEditCommitsOneUndoStepAndCancelRestores()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const auto textOf = [&] { return state.clipAt(track, clip).textContent; };
    QSignalSpy geometry(&state, &AppController::inlineEditGeometryChanged);

    QVERIFY(state.inlineCaretQuad().isEmpty());
    state.beginInlineTextEdit(track, clip);
    QVERIFY(state.inlineTextEditing());
    QVERIFY(state.previewDragActive());

    // Typing with a preedit: the clip renders it, the model text does not hold it.
    state.updateInlineTextEdit(track, clip, QStringLiteral("Hello w"), 7, -1, -1, QStringLiteral("or"));
    QCOMPARE(textOf(), QStringLiteral("Hello wor"));
    QVERIFY(geometry.count() >= 2);
    QCOMPARE(state.inlineCaretQuad().size(), 4);
    QVERIFY(state.inlineSelectionQuads().isEmpty());

    state.updateInlineTextEdit(track, clip, QStringLiteral("Hello world"), 11, 6, 11, QString());
    QCOMPARE(textOf(), QStringLiteral("Hello world"));
    QCOMPARE(state.inlineSelectionQuads().size(), 1);
    QCOMPARE(state.inlineSelectionQuads().first().size(), 4);

    // The caret's quad maps back to its own offset.
    const QList<QPointF> quad = state.inlineCaretQuad();
    const QPointF centre = (quad.at(0) + quad.at(2)) / 2.0;
    QCOMPARE(state.inlineHitTest(centre), 11);
    QCOMPARE(state.inlineLineEdge(3, false), 0);
    QCOMPARE(state.inlineLineEdge(3, true), 11);
    QCOMPARE(state.inlineWordAt(8).start, 6);

    state.endInlineTextEdit(true);
    QVERIFY(!state.inlineTextEditing());
    QVERIFY(!state.previewDragActive());
    QCOMPARE(textOf(), QStringLiteral("Hello world"));
    state.undo();
    QCOMPARE(textOf(), QStringLiteral("Hello"));

    // Cancelled, the original comes back and nothing is left to undo to.
    state.beginInlineTextEdit(track, clip);
    state.updateInlineTextEdit(track, clip, QStringLiteral("Gone"), 4, -1, -1, QString());
    QCOMPARE(textOf(), QStringLiteral("Gone"));
    state.endInlineTextEdit(false);
    QCOMPARE(textOf(), QStringLiteral("Hello"));
    state.undo();
    QVERIFY(state.clipAt(track, clip).kind.isEmpty());
}

// Adding with no text drops in a placeholder clip and asks the preview to open
// its inline editor, instead of the click doing nothing at all.
void EditorStateTest::addTextClipEmptyUsesPlaceholder()
{
    AssetLibrary library;
    AppController state(&library);
    QSignalSpy spy(&state, &AppController::inlineTextEditRequested);

    state.addTextClip(QString(), 0.0);

    QCOMPARE(spy.count(), 1);
    const int trackIndex = spy.at(0).at(0).toInt();
    const int clipIndex = spy.at(0).at(1).toInt();
    QCOMPARE(clipIndex, state.selectedClip());

    const ClipView clip = state.clipAt(trackIndex, clipIndex);
    QCOMPARE(clip.kind, QStringLiteral("text"));
    QVERIFY(!clip.textContent.isEmpty());

    // The playhead must sit inside the clip, or the preview cannot show it.
    const double start = clip.start;
    const double duration = clip.duration;
    QVERIFY(state.playheadSeconds() >= start);
    QVERIFY(state.playheadSeconds() < start + duration);
}

// Passing real text keeps the old behaviour: no placeholder, no editor request.
void EditorStateTest::addTextClipWithTextDoesNotRequestEdit()
{
    AssetLibrary library;
    AppController state(&library);
    QSignalSpy spy(&state, &AppController::inlineTextEditRequested);

    state.addTextClip(QStringLiteral("Hello"), 0.0);

    QCOMPARE(spy.count(), 0);
    QCOMPARE(state.clipAt(state.selectedTrack(), state.selectedClip()).textContent, QStringLiteral("Hello"));
}

void EditorStateTest::addTextClipWithPresetAppliesStyle()
{
    AssetLibrary library;
    AppController state(&library);
    QSignalSpy spy(&state, &AppController::inlineTextEditRequested);

    state.addTextClip(QString(), 0.0, QStringLiteral("neon"));

    QCOMPARE(spy.count(), 1);
    const ClipView clip = state.clipAt(state.selectedTrack(), state.selectedClip());
    QCOMPARE(clip.textStyle.packId, QStringLiteral("neon"));
    QCOMPARE(clip.textStyle.fontFamily, QStringLiteral("Bebas Neue"));
}

void EditorStateTest::textStyleEffectsAreSwappedNotStacked()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] {
        QFile::remove(drift::TextPresetStore::storePath());
        drift::TextPresetStore::instance().reload();
        QStandardPaths::setTestModeEnabled(false);
    });
    QFile::remove(drift::TextPresetStore::storePath());
    drift::TextPresetStore &store = drift::TextPresetStore::instance();
    store.reload();
    const QString splitId = store.add(QStringLiteral("Split"), drift::TextStyle{}, QStringLiteral("x"),
                                      {{QStringLiteral("text.rgb_split"), {{QStringLiteral("amount"), 9.0}}}});
    const QString ghostId = store.add(QStringLiteral("Ghost"), drift::TextStyle{}, QStringLiteral("x"),
                                      {{QStringLiteral("no.such_effect"), {}}});
    const QString plainId = store.add(QStringLiteral("Plain"), drift::TextStyle{}, QStringLiteral("x"));

    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Styled"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString clipId = state.m_project.tracks().at(track).clips.at(clip).id;
    state.addEffect(track, clip, QStringLiteral("adjust.contrast"));

    const auto stack = [&] {
        int t = -1;
        int c = -1;
        drift::mcpdetail::findClipById(state.m_project, clipId, &t, &c);
        const drift::Clip *host = state.effectHostClip(t, c, drift::AdjustmentKind::VideoEffects);
        return host ? host->effects : QList<drift::Effect>{};
    };
    const auto find = [&] {
        int t = -1;
        int c = -1;
        drift::mcpdetail::findClipById(state.m_project, clipId, &t, &c);
        return qMakePair(t, c);
    };

    QCOMPARE(stack().size(), 1);
    QVERIFY(!stack().first().fromStyle);

    state.applyTextPreset(find().first, find().second, splitId);
    QCOMPARE(stack().size(), 2);
    QCOMPARE(stack().at(0).catalogId, QStringLiteral("adjust.contrast"));
    QVERIFY(!stack().at(0).fromStyle);
    QCOMPARE(stack().at(1).catalogId, QStringLiteral("text.rgb_split"));
    QVERIFY(stack().at(1).fromStyle);
    QCOMPARE(stack().at(1).parameters.value(QStringLiteral("amount")).toDouble(), 9.0);

    // Re-applying the same pack replaces its effects instead of stacking a second copy.
    state.applyTextPreset(find().first, find().second, splitId);
    QCOMPARE(stack().size(), 2);

    // Saving the style captures what the style added and none of the user's own effects.
    const QString savedId = state.saveTextStyleAsPreset(find().first, find().second, QStringLiteral("Mine"));
    const std::optional<drift::TextPreset> saved = drift::textPresetForId(savedId);
    QVERIFY(saved.has_value());
    QCOMPARE(saved->effects.size(), 1);
    QCOMPARE(saved->effects.first().id, QStringLiteral("text.rgb_split"));

    // A pack with no effects removes the previous pack's effects and keeps the user's.
    state.applyTextPreset(find().first, find().second, plainId);
    QCOMPARE(stack().size(), 1);
    QCOMPARE(stack().first().catalogId, QStringLiteral("adjust.contrast"));

    // One undo step takes back the style and the effects together.
    state.applyTextPreset(find().first, find().second, splitId);
    QCOMPARE(stack().size(), 2);
    state.undo();
    QCOMPARE(stack().size(), 1);
    QCOMPARE(state.m_project.tracks().at(find().first).clips.at(find().second).textStyle.packId, plainId);
    state.redo();
    QCOMPARE(stack().size(), 2);
    QCOMPARE(state.m_project.tracks().at(find().first).clips.at(find().second).textStyle.packId, splitId);

    // An effect that is not installed stays on the stack and is reported.
    state.applyTextPreset(find().first, find().second, ghostId);
    QCOMPARE(stack().size(), 2);
    QCOMPARE(stack().at(1).catalogId, QStringLiteral("no.such_effect"));
    QVERIFY(stack().at(1).fromStyle);
    QVERIFY2(state.lastMessage().contains(QStringLiteral("no.such_effect")), qPrintable(state.lastMessage()));
}

// Turning extruded text on makes a flat clip a slightly tilted 3D layer in the same undo step, by
// style edit or by pack; a clip that is already 3D keeps its pose, and later edits do not retilt.
void EditorStateTest::solidTextTurnsFlatClipInOneUndoStep()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] {
        QFile::remove(drift::TextPresetStore::storePath());
        drift::TextPresetStore::instance().reload();
        QStandardPaths::setTestModeEnabled(false);
    });
    QFile::remove(drift::TextPresetStore::storePath());
    drift::TextPresetStore &store = drift::TextPresetStore::instance();
    store.reload();
    drift::TextStyle solidStyle;
    solidStyle.solid3d.enabled = true;
    const QString packId = store.add(QStringLiteral("Solid"), solidStyle, QStringLiteral("x"));

    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Solid"), 0.0);
    const int track = state.selectedTrack();
    const int index = state.selectedClip();
    const auto clip = [&]() -> const drift::Clip & { return state.m_project.tracks().at(track).clips.at(index); };
    QVERIFY(!clip().layer3d);

    const QVariantMap on{{QStringLiteral("solid3d"), QVariantMap{{QStringLiteral("enabled"), true}}}};
    state.patchTextStyle(track, index, on);
    QVERIFY(clip().textStyle.solid3d.enabled);
    QVERIFY(clip().layer3d);
    QCOMPARE(clip().rotationY.evaluateAt(0), -20.0);
    QCOMPARE(clip().rotationX.evaluateAt(0), 10.0);
    state.undo();
    QVERIFY(!clip().textStyle.solid3d.enabled);
    QVERIFY(!clip().layer3d);
    QVERIFY(clip().rotationX.isEmpty() && clip().rotationY.isEmpty());
    state.redo();
    QVERIFY(clip().textStyle.solid3d.enabled && clip().layer3d);

    // The user's own tilt stays, and further solid edits never retilt.
    state.setClipLayer3d(track, index, true);
    state.patchTextStyle(track, index, {{QStringLiteral("solid3d"), QVariantMap{{QStringLiteral("depth"), 0.5}}}});
    QCOMPARE(clip().textStyle.solid3d.depth, 0.5);
    QVERIFY(clip().textStyle.solid3d.enabled);
    QCOMPARE(clip().rotationY.evaluateAt(0), -20.0);
    state.patchTextStyle(track, index, {{QStringLiteral("solid3d"), QVariantMap{{QStringLiteral("enabled"), false}}}});
    state.setClipLayer3d(track, index, false);
    QVERIFY(!clip().layer3d);
    state.patchTextStyle(track, index, {{QStringLiteral("fontWeight"), 500}});
    QVERIFY(!clip().layer3d);

    // A pack with solid text does the same on a flat clip.
    state.applyTextPreset(track, index, packId);
    QVERIFY(clip().textStyle.solid3d.enabled);
    QVERIFY(clip().layer3d);
    QCOMPARE(clip().rotationY.evaluateAt(0), -20.0);
    state.undo();
    QVERIFY(!clip().textStyle.solid3d.enabled);
    QVERIFY(!clip().layer3d);
    QVERIFY(clip().rotationY.isEmpty());
}

void EditorStateTest::undoRedoClipAdd()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Undo me"), 0.0);
    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(state.durationSeconds(), 0.0);
    QVERIFY(state.redoAvailable());
    state.redo();
    QVERIFY(state.durationSeconds() > 0.0);
}

// Library drop onto an existing track uses addClipFromAssetAt. Taking a Track&
// before the undo snapshot used to share the track list with `before`, so the
// append mutated both sides and Ctrl+Z left the clip in place.
namespace {

// Two 5 s clips of one video asset on the first track, at 1 s and 10 s, both selected.
void setUpTwoClipSelection(AssetLibrary &library, AppController &state)
{
    drift::MediaAsset asset;
    asset.name = QStringLiteral("clip.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/nonexistent/clip.mp4");
    asset.durationUs = drift::secondsToUs(5.0);
    state.project()->addAsset(asset);
    library.syncToProject();
    state.setSnapEnabled(false);
    state.addClipFromAssetAt(0, 0, 1.0);
    state.addClipFromAssetAt(0, 0, 10.0);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    state.setSelection({ClipRefView{0, 0},
                        ClipRefView{0, 1}});
}

// A timeline T with one locked track holding a text clip, its bin item unused, main open.
// Returns T's asset id; *sequenceId gets its sequence.
QString setUpLockedTimeline(AppController &state, QString *sequenceId)
{
    state.newTimeline();   // opens T
    *sequenceId = state.activeSequenceId();
    state.addTextClip(QStringLiteral("Inside"), 0.0);
    state.setTrackLocked(0, true);
    state.openSequence(QString());   // back to main
    for (const drift::MediaAsset &asset : state.project()->assets()) {
        if (asset.kind == drift::MediaKind::Composite && asset.sequenceId == *sequenceId)
            return asset.id;
    }
    return {};
}

const QString kLockRefusal = QStringLiteral("A locked track would be changed or deleted. Unlock it first");

} // namespace

void EditorStateTest::compositeFromSelectionUndoRedo()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTwoClipSelection(library, state);

    QVERIFY(state.canMakeCompositeFromSelection());
    state.makeCompositeFromSelection();

    const drift::Project &project = *state.project();
    QCOMPARE(project.tracks().at(0).clips.size(), 1);
    const drift::Clip composite = project.tracks().at(0).clips.at(0);
    QCOMPARE(composite.type, drift::ClipType::Composite);
    QCOMPARE(composite.timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(composite.timelineDuration, drift::secondsToUs(14.0));
    QCOMPARE(library.count(), 2);
    const QList<drift::Track> &inner = project.sequenceTracks(composite.sequenceId);
    QCOMPARE(inner.size(), 1);
    QCOMPARE(inner.at(0).clips.size(), 2);
    QCOMPARE(inner.at(0).clips.at(0).timelineStart, 0);
    QCOMPARE(inner.at(0).clips.at(1).timelineStart, drift::secondsToUs(9.0));
    // No nesting: a composite cannot go into another one.
    state.selectClip(0, 0);
    QVERIFY(!state.canMakeCompositeFromSelection());

    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    QCOMPARE(library.count(), 1);
    QVERIFY(state.project()->sequenceIds().isEmpty());

    state.redo();
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).type, drift::ClipType::Composite);
    QCOMPARE(library.count(), 2);
}

void EditorStateTest::compositeUsesGivenNameOrDefault()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTwoClipSelection(library, state);

    const QString defaultName = state.nextCompositeName();
    QSignalSpy requested(&state, &AppController::compositeNameRequested);
    state.requestMakeComposite();
    QCOMPARE(requested.count(), 1);

    state.makeCompositeFromSelection(QStringLiteral("  Intro  "));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).name, QStringLiteral("Intro"));

    state.undo();
    state.setSelection({ClipRefView{0, 0}, ClipRefView{0, 1}});
    QVERIFY(state.canMakeCompositeFromSelection());
    state.makeCompositeFromSelection(QStringLiteral("   "));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).name, defaultName);
}

// The bug this guards: the overlay used to place a clip's outline and grips with the eye fixed at
// the canvas centre, so turning the camera left the handles sitting away from the picture. The box
// the overlay reports has to agree with where the compositor actually draws the pixels.
void EditorStateTest::cameraMovesThePreviewOverlayWithThePicture()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QImage white(40, 40, QImage::Format_RGBA8888);
    white.fill(Qt::white);
    const QString path = dir.filePath(QStringLiteral("white.png"));
    QVERIFY(white.save(path));

    AssetLibrary library;
    AppController state(&library);
    state.project()->setResolution(400, 400);

    drift::MediaAsset asset;
    asset.name = QStringLiteral("white.png");
    asset.kind = drift::MediaKind::Image;
    asset.path = path;
    asset.durationUs = drift::secondsToUs(5.0);
    asset.width = white.width();
    asset.height = white.height();
    state.project()->addAsset(asset);
    library.syncToProject();
    state.setSnapEnabled(false);
    // An image belongs on a graphic track, so let the controller make the right one.
    state.addClipFromAsset(0);
    // Where it landed, since the kind decides the track.
    int imageTrack = -1;
    for (int t = 0; t < state.project()->tracks().size() && imageTrack < 0; ++t) {
        for (const drift::Clip &clip : state.project()->tracks().at(t).clips) {
            if (clip.type == drift::ClipType::Image)
                imageTrack = t;
        }
    }
    QVERIFY(imageTrack >= 0);

    // A small card dead centre, with room to move before it reaches an edge.
    state.previewSetClipPlacement(imageTrack, 0, 200, 200, 0.1, 0.1);
    state.setPlayheadSeconds(0.0);

    // The white pixels' centre of mass in a composited frame.
    FrameCompositor compositor;
    compositor.setProject(state.project());
    const auto renderedCentre = [&]() {
        const QImage out = compositor.compositeAt(state.playheadUs())
                                   .convertToFormat(QImage::Format_RGBA8888);
        double sx = 0.0, sy = 0.0;
        int n = 0;
        for (int y = 0; y < out.height(); ++y) {
            for (int x = 0; x < out.width(); ++x) {
                if (out.pixelColor(x, y).red() > 128) {
                    sx += x;
                    sy += y;
                    ++n;
                }
            }
        }
        return n > 0 ? QPointF(sx / n, sy / n) : QPointF(-1, -1);
    };
    // The centre of the quad the overlay reports for the clip.
    const auto overlayBox = [&]() {
        for (const drift::PreviewBox &box : state.preview()->clipsAtPlayhead()) {
            if (box.kind == QStringLiteral("image"))
                return box;
        }
        return drift::PreviewBox{};
    };
    const auto overlayCentre = [](const drift::PreviewBox &box) {
        if (box.quad.size() != 4)
            return QPointF(-1, -1);
        QPointF sum;
        for (const QPointF &corner : box.quad)
            sum += corner;
        return sum / 4.0;
    };

    // Before any camera exists the two already agree, which is the baseline.
    drift::PreviewBox box = overlayBox();
    QVERIFY(box.track >= 0);
    QVERIFY(!box.cameraActive);
    const QPointF restRendered = renderedCentre();
    QVERIFY(restRendered.x() > 0.0);
    QVERIFY2((overlayCentre(box) - restRendered).manhattanLength() < 2.0,
             qPrintable(QStringLiteral("overlay %1,%2 vs rendered %3,%4")
                                .arg(overlayCentre(box).x()).arg(overlayCentre(box).y())
                                .arg(restRendered.x()).arg(restRendered.y())));

    // Add a camera and pan it, which moves every track index down by one.
    state.addCameraTrack();
    QVERIFY(state.hasCameraTrack());
    const int cameraTrack = 0;
    QVERIFY(state.project()->tracks().at(cameraTrack).isCameraLayer());
    QCOMPARE(state.project()->tracks().at(cameraTrack).clips.size(), 1);
    QVERIFY(state.preview()->cameraActive());

    // Pan the camera 60 px right; the picture must go left, and the overlay with it.
    state.previewSetClipPosition(cameraTrack, 0, state.project()->width() / 2.0 + 60, state.project()->height() / 2.0);
    state.setPlayheadSeconds(0.0);

    const QPointF movedRendered = renderedCentre();
    QVERIFY2(movedRendered.x() < restRendered.x() - 20.0,
             qPrintable(QStringLiteral("rendered moved to %1 from %2")
                                .arg(movedRendered.x()).arg(restRendered.x())));

    // The clip is now on track 1, below the camera.
    drift::PreviewBox moved;
    for (const drift::PreviewBox &candidate : state.preview()->clipsAtPlayhead()) {
        if (candidate.kind == QStringLiteral("image"))
            moved = candidate;
    }
    QVERIFY(moved.track >= 0);
    QVERIFY(moved.cameraActive);

    // The whole point: the overlay follows the picture through the camera.
    QVERIFY2((overlayCentre(moved) - movedRendered).manhattanLength() < 2.0,
             qPrintable(QStringLiteral("overlay %1,%2 vs rendered %3,%4")
                                .arg(overlayCentre(moved).x()).arg(overlayCentre(moved).y())
                                .arg(movedRendered.x()).arg(movedRendered.y())));

    // Picking by canvas point has to follow it too, or clicking the clip would miss.
    const drift::PreviewBox hit = state.preview()->clipAtCanvasPoint(movedRendered.x(), movedRendered.y());
    QVERIFY(hit.track >= 0);
    QCOMPARE(hit.kind, QStringLiteral("image"));
    // And where it used to be is now empty canvas.
    QCOMPARE(state.preview()->clipAtCanvasPoint(restRendered.x(), restRendered.y()).track, -1);
}

void EditorStateTest::outlinerListsCamerasAndFollowsSelection()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->setResolution(1000, 1000);
    Outliner3dModel *outliner = state.preview()->outliner();
    QCOMPARE(outliner->rowCount(), 0);

    state.addCameraTrack();
    state.setPlayheadSeconds(0.0);
    QCOMPARE(outliner->rowCount(), 1);
    const QModelIndex row = outliner->index(0);
    QCOMPARE(outliner->data(row, Outliner3dModel::GroupRole).toInt(), int(Outliner3dModel::Cameras));
    QVERIFY(outliner->data(row, Outliner3dModel::SelectedRole).toBool());
    QVERIFY(!outliner->data(row, Outliner3dModel::HiddenRole).toBool());

    const int track = outliner->data(row, Outliner3dModel::TrackRole).toInt();
    state.setTrackHidden(track, true);
    QVERIFY(outliner->data(outliner->index(0), Outliner3dModel::HiddenRole).toBool());
    QCOMPARE(state.preview()->sceneCameras().size(), 1);
}

void EditorStateTest::flyMovesTheCameraWhenLookingThrough()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->setResolution(1000, 1000);
    state.addCameraTrack();
    state.setPlayheadSeconds(0.0);
    state.preview()->setViewport3dOpen(true);
    const drift::PreviewBox rest = state.preview()->cameraBox(1);
    const int track = rest.track;
    const int clip = rest.clip;
    const auto eyeOf = [&] {
        return drift::sceneCameraEye(drift::sceneCameraFromClip(
            state.project()->tracks().at(track).clips.at(clip), 0, 1.0, QSizeF(1000, 1000)));
    };
    const double zoom = drift::defaultClipPerspective(1000.0);

    // From the free view, flying moves the view and leaves the camera alone.
    state.preview()->setFlying(true);
    QVERIFY(state.preview()->flying());
    const QVector3D viewEye = drift::editorViewEye(state.preview()->currentView());
    state.preview()->fly(0.0, 0.0, 0.1, 0.0, 0.0);
    QVERIFY((drift::editorViewEye(state.preview()->currentView()) - viewEye).length() > 1.f);
    QVERIFY((eyeOf() - QVector3D(500, 500, float(-zoom))).length() < 0.01f);
    state.preview()->setFlying(false);

    // Through the camera, the camera flies: W moves the eye along its view, by lens multiples.
    state.preview()->toggleLookThrough();
    state.preview()->setFlying(true);
    state.preview()->fly(0.0, 0.0, 0.1, 0.0, 0.0);
    QVERIFY(state.preview()->lookThrough());
    const QVector3D flown(500, 500, float(-zoom * 0.9));
    QVERIFY2((eyeOf() - flown).length() < 0.5f, qPrintable(QString::number(eyeOf().z())));
    // Turning keeps the eye in place and yaws the camera.
    state.preview()->fly(30.0, 0.0, 0.0, 0.0, 0.0);
    QVERIFY((eyeOf() - flown).length() < 0.5f);
    QVERIFY(std::abs(state.project()->tracks().at(track).clips.at(clip).rotationY.evaluateAt(0)) > 1.0);
    // Landing makes the whole flight one undo step.
    state.preview()->setFlying(false);
    state.undo();
    QVERIFY((eyeOf() - QVector3D(500, 500, float(-zoom))).length() < 0.5f);
}

void EditorStateTest::cameraGizmoMovesAndTurnsTheEye()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->setResolution(1000, 1000);

    // No camera, or the 2D view: nothing to put a gizmo on.
    QVERIFY(!state.cameraStateAtPlayhead().active);
    state.addCameraTrack();
    state.setPlayheadSeconds(0.0);
    QVERIFY(state.preview()->cameraBox(0).kind.isEmpty());

    state.preview()->setViewport3dOpen(true);
    QVERIFY(state.preview()->viewport3dOpen());
    const drift::PreviewBox start = state.preview()->cameraBox(1);
    QCOMPARE(start.kind, QStringLiteral("camera"));
    // The box stands at the eye: a default zoom in front of the canvas centre (z is away from the viewer).
    const double zoom = drift::defaultClipPerspective(1000.0);
    QCOMPARE(start.x + 0.5, 500.0);
    QVERIFY(std::abs(start.z + zoom) < 1e-3);
    const int track = start.track;
    const int clip = start.clip;

    // A click on the drawn body picks the camera; one far away does not.
    QVERIFY(!state.preview()->pickCamera(-5000.0, -5000.0, 10.0));
    const QList<drift::PreviewViewAxis> axes = state.preview()->axes();
    QCOMPARE(axes.size(), 3);
    state.preview()->toggleLookThrough();
    QVERIFY(state.preview()->lookThrough());
    state.preview()->toggleLookThrough();

    // Move along X through the 3D view: the eye goes right, and the camera's position is the eye.
    QMatrix4x4 view = drift::editorViewProjection(drift::EditorView3d::overview(QSizeF(1000, 1000)),
                                                  QSizeF(1000, 1000), drift::defaultSceneCamera(QSizeF(1000, 1000)));
    const auto onOverlay = [&view](const QVector3D &p) {
        const QVector4D h = view.map(QVector4D(p, 1.f));
        return QPointF(h.x() / h.w(), h.y() / h.w());
    };
    const QVector3D eye(500, 500, float(-zoom));
    state.preview()->setGizmoTool(QStringLiteral("move"));
    state.preview()->setGizmoOrientation(QStringLiteral("global"));
    state.beginPreviewDrag();
    const QPointF press = onOverlay(eye);
    const QPointF now = onOverlay(eye + QVector3D(150, 0, 0));
    const drift::PreviewBox moved = state.preview()->applyGizmoDrag(start, QStringLiteral("x"), press.x(), press.y(),
                                                                    now.x(), now.y(), {}, 1.0, 1);
    state.commitPreviewDrag();
    const drift::Clip &camera = state.project()->tracks().at(track).clips.at(clip);
    QVERIFY2(std::abs(camera.positionX.evaluateAt(0) - 650.0) < 0.5,
             qPrintable(QString::number(camera.positionX.evaluateAt(0))));
    QVERIFY(std::abs((camera.positionZ.isEmpty() ? -zoom : camera.positionZ.evaluateAt(0)) + zoom) < 0.5);
    QVERIFY(std::abs(moved.x + 0.5 - 650.0) < 0.5);

    // Turning keeps the eye where it is: a yaw about the eye leaves the position alone.
    const drift::PreviewBox before = state.preview()->cameraBox(1);
    state.preview()->setGizmoTool(QStringLiteral("rotate"));
    const QVector3D eyeNow(650, 500, float(-zoom));
    state.beginPreviewDrag();
    const QPointF a = onOverlay(eyeNow + QVector3D(60, 0, 0));
    const QPointF b = onOverlay(eyeNow + QVector3D(0, 0, 60));
    state.preview()->applyGizmoDrag(before, QStringLiteral("y"), a.x(), a.y(), b.x(), b.y(), {}, 1.0, 1);
    state.commitPreviewDrag();
    const drift::PreviewBox after = state.preview()->cameraBox(1);
    QVERIFY(std::abs(after.rotationY) > 1.0);
    QVERIFY(std::abs(after.x - before.x) < 0.5);
    QVERIFY(std::abs(after.z - before.z) < 0.5);

    // A camera has nothing to scale.
    state.preview()->setGizmoTool(QStringLiteral("scale"));
    QVERIFY(!state.preview()->gizmoGeometry(after, 1.0, 1.0, 1).valid);

    // Reset puts it back at rest, zoom included, in one undo step.
    state.project()->tracks()[track].clips[clip].perspective.setKeyframe(0, 1500.0);
    QVERIFY(state.preview()->resetSceneCamera());
    const drift::PreviewBox rest = state.preview()->cameraBox(1);
    QCOMPARE(rest.x + 0.5, 500.0);
    QVERIFY(std::abs(rest.z + zoom) < 1e-3);
    QCOMPARE(rest.rotationY, 0.0);
    state.undo();
    QVERIFY(std::abs(state.preview()->cameraBox(1).rotationY) > 1.0);
    QVERIFY(!state.preview()->resetSceneCamera(0, 99));

    // Adding a camera again makes a new shot on the same lane, never one on top of another.
    state.addCameraTrack();
    state.setPlayheadSeconds(20.0);
    state.addCameraClip();
    const QList<drift::Clip> &shots = state.project()->tracks().at(track).clips;
    QCOMPARE(shots.size(), 3);
    for (int i = 0; i < shots.size(); ++i) {
        for (int j = i + 1; j < shots.size(); ++j) {
            const drift::Clip &first = shots.at(i);
            const drift::Clip &second = shots.at(j);
            QVERIFY(first.timelineStart + first.timelineDuration <= second.timelineStart
                    || second.timelineStart + second.timelineDuration <= first.timelineStart);
        }
    }
    state.setPlayheadSeconds(0.0);

    QVERIFY(state.preview()->cameraBox(0).kind.isEmpty());
}

void EditorStateTest::compositeClipGetsAPreviewBox()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTwoClipSelection(library, state);
    state.makeCompositeFromSelection();
    state.setPlayheadSeconds(2.0);

    bool found = false;
    for (const drift::PreviewBox &box : state.preview()->clipsAtPlayhead()) {
        if (box.kind == QStringLiteral("composite"))
            found = true;
    }
    QVERIFY(found);
}

void EditorStateTest::undoRestoresEditsMadeThroughEarlierPointers()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hold me"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString prop = QStringLiteral("opacity");
    state.setClipKeyframe(track, clip, prop, 0.0, 0.0);
    state.setClipKeyframe(track, clip, prop, 2.0, 1.0);

    // setKeyframeHold resolves its key pointer before taking the undo snapshot. TrackList keeps
    // clip buffers private to each copy, but a clip's keyframe map is still shared between them.
    state.setKeyframeHold(track, clip, prop, 0.0, true);
    QVERIFY(state.clipKeyframes(track, clip, prop).first().hold);
    state.undo();
    QVERIFY(!state.clipKeyframes(track, clip, prop).first().hold);

    // Bookmarks are a plain QList, so they have the same hazard one level higher.
    state.addBookmark(1.0, QStringLiteral("A"));
    state.updateBookmark(0, 2.0, QStringLiteral("B"));
    QCOMPARE(state.project()->bookmarks().at(0).label, QStringLiteral("B"));
    state.undo();
    QCOMPARE(state.project()->bookmarks().at(0).label, QStringLiteral("A"));
}

void EditorStateTest::compositeClipSpeedRetimesToFit()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTwoClipSelection(library, state);
    state.makeCompositeFromSelection();

    QVERIFY(state.setClipSpeed(0, 0, 2.0));
    const drift::Clip composite = state.project()->tracks().at(0).clips.at(0);
    QCOMPARE(composite.speed, 2.0);
    QCOMPARE(composite.srcOut - composite.srcIn, drift::secondsToUs(14.0));
    QCOMPARE(composite.timelineDuration, drift::secondsToUs(7.0));

    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineDuration, drift::secondsToUs(14.0));

    state.speedCurve()->begin(0, 0);
    QVERIFY(!state.speedCurve()->active());
    state.speedCurve()->begin(0, 0, true);
    QVERIFY(state.speedCurve()->active());
    state.speedCurve()->end();
}

void EditorStateTest::autoSizedTextHugsItsText()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->setResolution(1920, 1080);
    state.addTextClip(QStringLiteral("Several words that wrap onto more than one line"), 0.0);
    const int t = state.selectedTrack(), c = state.selectedClip();
    const auto clip = [&]() -> drift::Clip & { return state.project()->tracks()[t].clips[c]; };
    const auto geometry = [&] { return state.textGeometryAtPlayhead(clip()); };
    const auto lines = [&] { return geometry().set->paragraph->lineStart.size(); };
    if (!geometry().set || !geometry().set->paragraph)
        QSKIP("No text layout");
    clip().frameW = 500.0;

    for (const drift::TextAlign align : {drift::TextAlign::Left, drift::TextAlign::Center, drift::TextAlign::Right}) {
        clip().textStyle.align = align;
        // The edge the text is aligned to, where it lands on the canvas.
        const auto edge = [&] {
            const QRectF box = geometry().boundsRect;
            const double x = align == drift::TextAlign::Left    ? box.left()
                             : align == drift::TextAlign::Right ? box.right()
                                                                : box.center().x();
            QTransform turn;
            turn.translate(box.center().x(), box.center().y());
            turn.rotate(geometry().rotation);
            turn.translate(-box.center().x(), -box.center().y());
            return turn.map(QPointF(x, box.center().y()));
        };
        for (const double rotation : {0.0, 90.0}) {
            clip().rotation = {};
            if (rotation != 0.0)
                clip().rotation.setKeyframe(0, rotation);
            state.setTextLayoutMode(t, c, QStringLiteral("autoHeight"));
            clip().frameW = 500.0;
            QVERIFY(lines() > 1);
            const QPointF wrapped = edge();
            state.setTextLayoutMode(t, c, QStringLiteral("autoSize"));
            QCOMPARE(lines(), 1);
            QVERIFY(clip().frameW > 500.0);
            QVERIFY(qAbs(clip().frameW - geometry().boundsRect.width()) < 0.01);
            // Across the lines it is the first baseline that holds; along them, the aligned edge.
            QVERIFY(rotation == 0.0 ? qAbs(edge().x() - wrapped.x()) < 0.5 : qAbs(edge().y() - wrapped.y()) < 0.5);

            // Longer and shorter text grow and shrink from that edge, and only its own breaks count.
            const QPointF before = edge();
            for (const QString &text : {QStringLiteral("Hi"), QStringLiteral("A much longer line than the one it replaces, all on one line")}) {
                state.setClipTextContent(t, c, text);
                QCOMPARE(lines(), 1);
                QVERIFY(QLineF(edge(), before).length() < 0.5);
                QVERIFY(qAbs(clip().frameW - geometry().boundsRect.width()) < 0.01);
            }
            state.setClipTextContent(t, c, QStringLiteral("One\nTwo"));
            QCOMPARE(lines(), 2);
            state.setClipTextContent(t, c, QStringLiteral("Several words that wrap onto more than one line"));
        }
    }

    // Leaving it keeps the box, and the line.
    const QRectF hugged = geometry().boundsRect;
    state.setTextLayoutMode(t, c, QStringLiteral("autoHeight"));
    QCOMPARE(lines(), 1);
    QVERIFY(qAbs(geometry().boundsRect.width() - hugged.width()) < 0.01);

    // Dragging a side gives the text a width to wrap at.
    state.setTextLayoutMode(t, c, QStringLiteral("autoSize"));
    state.previewSetTextRect(t, c, 960.0, 540.0, 300.0, 200.0);
    QCOMPARE(clip().textLayoutMode, drift::TextLayoutMode::AutoHeight);
    QCOMPARE(clip().frameW, 300.0);
    QVERIFY(lines() > 1);
    state.commitPreviewDrag();
    state.undo();
    QCOMPARE(clip().textLayoutMode, drift::TextLayoutMode::AutoSize);
}

void EditorStateTest::fitClipToFrameFitsAndFills()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->setResolution(1920, 1080);
    drift::MediaAsset asset;
    asset.name = QStringLiteral("portrait.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/nonexistent/portrait.mp4");
    asset.durationUs = drift::secondsToUs(5.0);
    asset.width = 1000;
    asset.height = 2000;
    state.project()->addAsset(asset);
    library.syncToProject();
    state.addClipFromAssetAt(0, 0, 0.0);

    const auto box = [&state]() {
        const drift::Clip &clip = state.project()->tracks().at(0).clips.at(0);
        return drift::clipLayoutAt(clip, 0, QSizeF(1920, 1080));
    };
    state.project()->tracks()[0].clips[0].positionX.setKeyframe(0, 100.0);

    QVERIFY(state.fitClipToFrame(0, 0, true));
    drift::ClipLayout layout = box();
    QCOMPARE(layout.frameW * layout.scaleX, 1920.0);
    QCOMPARE(layout.frameH * layout.scaleY, 3840.0);
    QCOMPARE(layout.posX, 960.0);
    QCOMPARE(layout.posY, 540.0);

    QVERIFY(state.fitClipToFrame(0, 0, false));
    layout = box();
    QCOMPARE(layout.frameH * layout.scaleY, 1080.0);
    QCOMPARE(layout.frameW * layout.scaleX, 540.0);
    QCOMPARE(layout.posX, 960.0);
}

void EditorStateTest::importedMediaIsCentredAndResetsToItsFit()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->setResolution(1920, 1080);
    drift::MediaAsset asset;
    asset.name = QStringLiteral("square.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/nonexistent/square.mp4");
    asset.durationUs = drift::secondsToUs(5.0);
    asset.width = 1000;
    asset.height = 1000;
    state.project()->addAsset(asset);
    library.syncToProject();
    state.addClipFromAssetAt(0, 0, 0.0);

    const auto check = [&state]() {
        const drift::Clip &clip = state.project()->tracks().at(0).clips.at(0);
        const QRectF box = drift::clipLayoutAt(clip, 0, QSizeF(1920, 1080)).box();
        QCOMPARE(box.x(), 420.0);
        QCOMPARE(box.y(), 0.0);
        QCOMPARE(box.width(), 1080.0);
        QCOMPARE(box.height(), 1080.0);
    };
    check();

    state.project()->tracks()[0].clips[0].positionX.setKeyframe(0, 5.0);
    state.project()->tracks()[0].clips[0].scaleX.setKeyframe(0, 0.3);
    state.resetClipTransform(0, 0);
    check();

    state.addTextClip(QStringLiteral("Hi"), 0.0);
    const int textTrack = state.selectedTrack();
    state.resetClipTransform(textTrack, 0);
    const drift::Clip &text = state.project()->tracks().at(textTrack).clips.at(0);
    const QRectF textBox = drift::clipLayoutAt(text, 0, QSizeF(1920, 1080)).box();
    QCOMPARE(textBox.x(), 0.0);
    QCOMPARE(textBox.width(), 1920.0);
}

namespace {

drift::Clip boxShape(const QString &id, const QRectF &rect)
{
    drift::Clip clip;
    clip.id = id;
    clip.name = id;
    clip.type = drift::ClipType::Shape;
    clip.timelineDuration = drift::secondsToUs(5.0);
    clip.srcOut = clip.timelineDuration;
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    setTestRect(clip, rect.x(), rect.y(), rect.width(), rect.height());
    return clip;
}

// Two graphic tracks and a video track under them, one box each.
void setUpTransformTracks(AppController &state)
{
    drift::Project &project = *state.project();
    project.setResolution(1920, 1080);
    project.tracks().clear();
    for (const QString &id : {QStringLiteral("s1"), QStringLiteral("s2"), QStringLiteral("s3")}) {
        drift::Track track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
        track.id = id;
        project.tracks().append(track);
    }
    project.tracks()[0].clips.append(boxShape(QStringLiteral("a"), QRectF(100, 100, 200, 100)));
    project.tracks()[1].clips.append(boxShape(QStringLiteral("b"), QRectF(500, 500, 100, 100)));
    project.tracks()[2].clips.append(boxShape(QStringLiteral("c"), QRectF(900, 100, 100, 100)));
    state.setPlayheadSeconds(1.0);
}

drift::PreviewBox previewBoxFor(AppController &state, const QString &name)
{
    for (const drift::PreviewBox &box : state.preview()->clipsAtPlayhead()) {
        if (box.name == name)
            return box;
    }
    return {};
}

} // namespace

void EditorStateTest::previewBoxFollowsIgnoreCameraAndTiltedParents()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTransformTracks(state);
    QList<drift::Track> &tracks = state.project()->tracks();
    const QList<QPointF> still = previewBoxFor(state, QStringLiteral("b")).quad;
    QCOMPARE(still.size(), 4);

    const int cameraTrack = drift::insertCameraTrack(tracks);
    state.project()->ensureTrackIds();
    drift::Clip camera = drift::makeCameraClip(0, drift::secondsToUs(4.0));
    camera.positionX.setKeyframe(0, state.project()->width() / 2.0 + 200.0);
    tracks[cameraTrack].clips.append(camera);
    drift::normalizeCameraLayers(tracks);
    const auto clipNamed = [&](const QString &name) -> drift::Clip & {
        for (drift::Track &track : tracks) {
            for (drift::Clip &clip : track.clips) {
                if (clip.name == name)
                    return clip;
            }
        }
        Q_UNREACHABLE();
    };
    QVERIFY(previewBoxFor(state, QStringLiteral("b")).cameraActive);
    QVERIFY(previewBoxFor(state, QStringLiteral("b")).quad != still);
    clipNamed(QStringLiteral("b")).ignoreCamera = true;
    QVERIFY(!previewBoxFor(state, QStringLiteral("b")).cameraActive);
    QCOMPARE(previewBoxFor(state, QStringLiteral("b")).quad, still);

    // Under a tilted layer a model's box, its pose matrix and its gizmo share one placement.
    drift::Clip &model = clipNamed(QStringLiteral("b"));
    model.type = drift::ClipType::Model3d;
    model.layer3d = true;
    model.positionZ.setKeyframe(0, 120.0);
    drift::insertTransformTrack(tracks, 0, QStringLiteral("s2"));
    drift::Clip tilt = drift::makeTransformClip(0, drift::secondsToUs(4.0));
    tilt.layer3d = true;
    tilt.rotationY.setKeyframe(0, 35.0);
    for (drift::Track &track : tracks) {
        if (track.isTransformLayer())
            track.clips.append(tilt);
    }
    const drift::PreviewBox box = previewBoxFor(state, QStringLiteral("b"));
    QVERIFY(box.parent3d);
    QCOMPARE(box.quad.size(), 4);
    const QVector4D corner = state.preview()
                                 ->clipPoseMatrix(box, box.x, box.y, box.width, box.height, box.rotation, 1.0, 1.0, 0)
                                 .map(QVector4D(0.f, 0.f, 0.f, 1.f));
    // The matrix is relative to the item, which sits at the rect's corner.
    QMatrix4x4 item;
    item.translate(float(box.x), float(box.y));
    const QVector4D placed = item * QVector4D(corner);
    QVERIFY(QLineF(QPointF(placed.x() / placed.w(), placed.y() / placed.w()), box.quad.first()).length() < 0.1);
    QVERIFY(state.preview()->gizmoGeometry(box, 1.0, 1.0, 0).valid);
}

void EditorStateTest::transformTogetherWrapsTheSelection()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTransformTracks(state);
    state.setSelection({ClipRefView{0, 0},
                        ClipRefView{1, 0}});
    QVERIFY(state.canTransformSelectionTogether());
    state.triggerAction(QStringLiteral("transformTogether"));

    const QList<drift::Track> &tracks = state.project()->tracks();
    QCOMPARE(tracks.size(), 4);
    QVERIFY(tracks.at(0).isTransformLayer());
    QCOMPARE(tracks.at(0).spanEndTrackId, QStringLiteral("s2"));
    QCOMPARE(drift::transformSpanTrackIndexes(tracks, 0), (QList<int>{1, 2}));
    QCOMPARE(tracks.at(0).clips.size(), 1);
    QCOMPARE(tracks.at(0).clips.at(0).timelineDuration, drift::secondsToUs(5.0));
    QCOMPARE(state.selectedTrack(), 0);
    QCOMPARE(state.selectedClip(), 0);

    // The child reports its layer, and Shift+G walks up to it.
    const QList<TransformParentRef> parents = state.clipAt(2, 0).transformParents;
    QCOMPARE(parents.size(), 1);
    QCOMPARE(parents.constFirst().track, 0);
    state.selectClip(2, 0);
    state.triggerAction(QStringLiteral("selectTransformLayer"));
    QCOMPARE(state.selectedTrack(), 0);
    state.selectTransformChildren(0, 0);
    QCOMPARE(state.selectedClipData().id, QStringLiteral("b"));

    state.undo();
    QCOMPARE(state.project()->tracks().size(), 3);
}

void EditorStateTest::transformLayerParentsPreviewBoxes()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTransformTracks(state);
    state.addTransformLayerAbove(0);
    drift::Clip &layer = state.project()->tracks()[0].clips[0];
    layer.positionX.setKeyframe(0, state.project()->width() / 2.0 + 50.0);
    layer.positionY.setKeyframe(0, state.project()->height() / 2.0 + 20.0);

    const drift::PreviewBox child = previewBoxFor(state, QStringLiteral("a"));
    QVERIFY(child.parentActive);
    QVERIFY(child.parentAffine);
    // The box stays in the child's own pixels; the parent carries the offset.
    QCOMPARE(child.x, 100.0);
    QCOMPARE(state.preview()->mapFromClipSpace(child, 100, 100), QPointF(150, 120));
    QCOMPARE(child.quad.size(), 4);
    QCOMPARE(child.quad.at(0), QPointF(150, 120));
    QVERIFY(!previewBoxFor(state, QStringLiteral("b")).parentActive);

    const drift::PreviewBox frame = previewBoxFor(state, QStringLiteral("Transform"));
    QCOMPARE(frame.kind, QStringLiteral("transform"));
    QCOMPARE(frame.childCount, 1);

    // Picking goes through the parent and never lands on the layer's own frame.
    QCOMPARE(state.preview()->clipAtCanvasPoint(160, 130).name, QStringLiteral("a"));
    QCOMPARE(state.preview()->clipAtCanvasPoint(110, 105).track, -1);
    // A canvas tap there still selects the layer: its frame is the only thing under the pointer.
    QCOMPARE(state.preview()->selectCanvasClip(QPointF(110, 105), 0, false, false).kind,
             QStringLiteral("transform"));
    QCOMPARE(state.selectedTrack(), 0);
    QCOMPARE(state.preview()->selectCanvasClip(QPointF(160, 130), 0, false, false).name, QStringLiteral("a"));
}

void EditorStateTest::transformSpanOptionsAndValidation()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTransformTracks(state);
    state.addTransformTrack();
    QCOMPARE(state.project()->tracks().at(0).spanEndTrackId, QStringLiteral("s3"));

    QList<TransformSpanOption> options = state.transformSpanOptions(0);
    QCOMPARE(options.size(), 3);
    QCOMPARE(options.at(0).kind, QStringLiteral("only"));
    QCOMPARE(options.at(1).kind, QStringLiteral("range"));
    QCOMPARE(options.at(2).kind, QStringLiteral("all"));
    QVERIFY(options.at(2).current);

    QVERIFY(state.setTransformSpan(0, QStringLiteral("s1")));
    QCOMPARE(state.transformLayerCoverage(0).count, 1);
    QVERIFY(!state.setTransformSpan(0, QStringLiteral("nope")));
    state.undo();
    QCOMPARE(state.project()->tracks().at(0).spanEndTrackId, QStringLiteral("s3"));

    // A nested layer over s2..s3 means the outer one cannot end at s2, cutting through it.
    state.addTransformLayerAbove(2);
    state.setTransformSpan(2, QStringLiteral("s3"));
    options = state.transformSpanOptions(0);
    QStringList ends;
    for (const TransformSpanOption &option : options)
        ends << option.endId;
    QCOMPARE(ends, (QStringList{QStringLiteral("s1"), QStringLiteral("s3")}));
    QStringList inner;
    for (const TransformSpanOption &option : state.transformSpanOptions(2))
        inner << option.endId;
    QCOMPARE(inner, (QStringList{QStringLiteral("s2"), QStringLiteral("s3")}));
}

void EditorStateTest::transformLayerEntryPoints()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTransformTracks(state);
    state.addAdjustmentTrack(QStringLiteral("transform"));
    QVERIFY(state.project()->tracks().at(0).isTransformLayer());
    const TrackView track = state.tracks().at(0);
    QCOMPARE(track.adjustmentKind, QStringLiteral("transform"));
    QCOMPARE(track.spanEndIndex, 3);
    QCOMPARE(state.tracks().at(2).transformCoveredBy, QList<int>{0});

    // With nothing selected the toolbar entry covers everything below from the playhead.
    state.clearSelection();
    state.addTransformLayerForSelection();
    QVERIFY(state.project()->tracks().at(0).isTransformLayer());
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(1.0));

    // Effects and masks are refused on a transform layer.
    QVERIFY(!state.planAssetDrop(QStringLiteral("effect"), QStringLiteral("adjust.brightness"), 0, 1.0, -1)
                 .accepted);

    // A transform clip moved onto a video row is refused, and so is a clip onto a layer.
    state.moveClipToTrack(0, 0, 3, 1.0);
    QVERIFY(state.project()->tracks().at(0).clips.size() == 1);
    state.moveClipToTrack(3, 0, 0, 1.0);
    QCOMPARE(state.project()->tracks().at(3).clips.size(), 1);
}

void EditorStateTest::linkedVideoMovesWithItsAudioAndAdjustments()
{
    AssetLibrary library;
    AppController state(&library);
    drift::Project &project = *state.project();
    project.tracks().clear();
    for (const auto &spec : {std::pair{QStringLiteral("v1"), drift::TrackType::Video},
                             std::pair{QStringLiteral("v2"), drift::TrackType::Video},
                             std::pair{QStringLiteral("a1"), drift::TrackType::Audio}}) {
        drift::Track track{.id = {}, .type = spec.second, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
        track.id = spec.first;
        project.tracks().append(track);
    }
    const auto makeClip = [](const QString &id, drift::ClipType type, drift::TimeUs start) {
        drift::Clip clip;
        clip.id = id;
        clip.type = type;
        clip.linkId = QStringLiteral("pair");
        clip.timelineStart = start;
        clip.timelineDuration = drift::secondsToUs(2.0);
        clip.srcOut = clip.timelineDuration;
        return clip;
    };
    project.tracks()[0].clips.append(makeClip(QStringLiteral("vid"), drift::ClipType::Video, 0));
    project.tracks()[2].clips.append(makeClip(QStringLiteral("aud"), drift::ClipType::Audio, 0));
    // A different clip already sitting where the audio is headed.
    drift::Clip blocker = makeClip(QStringLiteral("blocker"), drift::ClipType::Audio,
                                   drift::secondsToUs(3.0));
    blocker.linkId.clear();
    project.tracks()[2].clips.append(blocker);
    drift::Mask mask;
    mask.shape = drift::MaskShape::Ellipse;
    drift::addLinkedMask(project, 0, 0, mask);

    state.selectClip(0, 0);
    state.moveClipToTrack(0, 0, project.trackIndexById(QStringLiteral("v2")), 2.0);

    int videoTrack = -1;
    int videoClip = -1;
    int audioTrack = -1;
    int audioClip = -1;
    QVERIFY(drift::mcpdetail::findClipById(project, QStringLiteral("vid"), &videoTrack, &videoClip));
    QVERIFY(drift::mcpdetail::findClipById(project, QStringLiteral("aud"), &audioTrack, &audioClip));
    QCOMPARE(project.tracks().at(videoTrack).id, QStringLiteral("v2"));
    QCOMPARE(project.tracks().at(videoTrack).clips.at(videoClip).timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(project.tracks().at(videoTrack).clips.at(videoClip).linkId, QStringLiteral("pair"));
    QCOMPARE(project.tracks().at(audioTrack).clips.at(audioClip).timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(project.tracks().at(audioTrack).clips.at(audioClip).linkId, QStringLiteral("pair"));
    // 2s..4s overlaps the blocker at 3s..5s, so the audio gets a new audio track.
    QCOMPARE(project.tracks().at(audioTrack).type, drift::TrackType::Audio);
    QVERIFY(project.tracks().at(audioTrack).id != QStringLiteral("a1"));

    QCOMPARE(drift::linkedMaskAdjustments(project, videoTrack, videoClip).size(), 1);
    QVERIFY(drift::linkedMaskAdjustments(project, 0, 0).isEmpty());
    QCOMPARE(state.selectedTrack(), videoTrack);
    QCOMPARE(state.selectedClip(), videoClip);

    state.undo();
    QVERIFY(drift::mcpdetail::findClipById(project, QStringLiteral("vid"), &videoTrack, &videoClip));
    QVERIFY(drift::mcpdetail::findClipById(project, QStringLiteral("aud"), &audioTrack, &audioClip));
    QCOMPARE(project.tracks().at(videoTrack).id, QStringLiteral("v1"));
    QCOMPARE(project.tracks().at(audioTrack).id, QStringLiteral("a1"));
    QCOMPARE(project.tracks().at(audioTrack).clips.size(), 2);
    QCOMPARE(project.tracks().size(), 4);
    QCOMPARE(state.selectedTrack(), videoTrack);
    QCOMPARE(state.selectedClip(), videoClip);
}

// Pasting a clip whose kind has no track mints one at the top, pushing the tracks an earlier clip
// of the same paste went to down a row; the selection used to point at the old positions.
void EditorStateTest::pasteSelectsWhatItPastedWhenATrackIsAdded()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTransformTracks(state);
    drift::Track text{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Clip caption;
    caption.id = QStringLiteral("caption");
    caption.type = drift::ClipType::Text;
    caption.timelineDuration = drift::secondsToUs(2.0);
    caption.srcOut = caption.timelineDuration;
    text.clips.append(caption);
    state.project()->tracks().append(text);
    state.project()->ensureTrackIds();

    state.setSelection({ClipRefView{0, 0},
                        ClipRefView{3, 0}});
    state.copySelection();
    state.removeTrack(3);
    state.setPlayheadSeconds(3.0);
    state.pasteAtPlayhead();

    const QList<ClipRefView> selection = state.selection();
    QCOMPARE(selection.size(), 2);
    QSet<drift::ClipType> kinds;
    for (const ClipRefView &pair : selection) {
        const drift::Clip &clip = state.project()->tracks().at(pair.track).clips.at(pair.clip);
        QVERIFY(clip.id != QStringLiteral("a") && clip.id != QStringLiteral("caption"));
        kinds.insert(clip.type);
    }
    QCOMPARE(kinds, (QSet<drift::ClipType>{drift::ClipType::Shape, drift::ClipType::Text}));
}

void EditorStateTest::removeEmptyTracksKeepsPopulatedAndUndoes()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTwoClipSelection(library, state);
    drift::Track emptyAudio;
    emptyAudio.type = drift::TrackType::Audio;
    state.project()->tracks().append(emptyAudio);
    state.project()->ensureTrackIds();
    const int before = state.project()->tracks().size();
    QVERIFY(before >= 2);

    QVERIFY(state.hasEmptyTracks());
    const int removed = state.removeEmptyTracks();
    QVERIFY(removed >= 1);
    QCOMPARE(state.project()->tracks().size(), before - removed);
    int clipCount = 0;
    for (const drift::Track &track : state.project()->tracks())
        clipCount += track.clips.size();
    QCOMPARE(clipCount, 2);
    QVERIFY(!state.hasEmptyTracks());
    QCOMPARE(state.removeEmptyTracks(), 0);

    state.undo();
    QCOMPARE(state.project()->tracks().size(), before);
}

void EditorStateTest::compositeTabEditUndoesFromMain()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTwoClipSelection(library, state);
    state.makeCompositeFromSelection();
    const QString sequenceId = state.project()->tracks().at(0).clips.at(0).sequenceId;

    state.openCompositeClip(0, 0);
    QCOMPARE(state.activeSequenceId(), sequenceId);
    QCOMPARE(state.sequenceTabs().size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);

    // Content added past the composite's original end does not stretch the placed instance, but
    // it does raise how far that instance can be trimmed out.
    state.moveClip(0, 1, 20.0);
    const drift::Project &project = *state.project();
    QCOMPARE(project.sequenceDurationUs(sequenceId), drift::secondsToUs(25.0));
    const drift::Clip &instance = project.rootTracks().at(0).clips.at(0);
    QCOMPARE(instance.timelineDuration, drift::secondsToUs(14.0));
    QCOMPARE(drift::sourceDurationForClip(project, instance), drift::secondsToUs(25.0));
    QCOMPARE(project.asset(instance.assetId)->durationUs, drift::secondsToUs(25.0));

    // Undoing that edit from the main timeline takes you back into the tab it was made in.
    state.openSequence(QString());
    QVERIFY(state.activeSequenceId().isEmpty());
    state.undo();
    QCOMPARE(state.activeSequenceId(), sequenceId);
    QCOMPARE(state.project()->sequenceDurationUs(sequenceId), drift::secondsToUs(14.0));
    QCOMPARE(state.sequenceTabs().size(), 1);

    // Composites cannot be placed inside a composite.
    QVERIFY(!state.trackAcceptsKind(0, QStringLiteral("composite")));

    state.closeSequenceTab(sequenceId);
    QVERIFY(state.activeSequenceId().isEmpty());
    QVERIFY(state.sequenceTabs().isEmpty());
}

void EditorStateTest::newTimelineCreatesEmptyComposite()
{
    AssetLibrary library;
    AppController state(&library);
    const int assetsBefore = state.project()->assets().size();

    state.newTimeline();
    QCOMPARE(state.project()->assets().size(), assetsBefore + 1);
    const QString sequenceId = state.activeSequenceId();
    QVERIFY(!sequenceId.isEmpty());
    QCOMPARE(state.sequenceTabs().size(), 1);
    QVERIFY(!state.project()->tracks().isEmpty());
    const drift::MediaAsset *asset = nullptr;
    for (const drift::MediaAsset &candidate : state.project()->assets()) {
        if (candidate.sequenceId == sequenceId)
            asset = &candidate;
    }
    QVERIFY(asset);
    QCOMPARE(asset->name, QStringLiteral("Timeline 1"));
    QCOMPARE(asset->durationUs, drift::TimeUs(0));

    state.openSequence(QString());
    state.newTimeline();
    state.openSequence(QString());
    QVERIFY(state.project()->hasSequence(sequenceId));
    QCOMPARE(state.project()->sequenceIds().size(), 2);

    const drift::Project loaded = drift::Project::fromJson(state.project()->toJson()).value();
    QCOMPARE(loaded.sequenceIds().size(), 2);
    QVERIFY(loaded.hasSequence(sequenceId));
    QVERIFY(!loaded.sequenceTracks(sequenceId).isEmpty());

    state.undo();
    QCOMPARE(state.project()->sequenceIds().size(), 1);
}

void EditorStateTest::createTimelineKeepsActiveTimeline()
{
    AssetLibrary library;
    AppController state(&library);
    const QString assetId = state.createTimeline(QStringLiteral("Short"), QString());
    QVERIFY(!assetId.isEmpty());
    QVERIFY(state.activeSequenceId().isEmpty());
    QVERIFY(state.sequenceTabs().isEmpty());
    QCOMPARE(state.project()->asset(assetId)->name, QStringLiteral("Short"));
    state.undo();
    QVERIFY(!state.project()->asset(assetId));
}

void EditorStateTest::newTimelineKeepsPreviousTimeline()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTwoClipSelection(library, state);

    state.newTimeline();
    const QString sequenceId = state.activeSequenceId();
    QVERIFY(!sequenceId.isEmpty());
    QVERIFY(state.project()->tracks().at(0).clips.isEmpty());
    QCOMPARE(state.project()->rootTracks().at(0).clips.size(), 2);

    state.openSequence(QString());
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(10.0));
    state.openSequence(sequenceId);
    QVERIFY(state.project()->tracks().at(0).clips.isEmpty());
    state.addClipFromAssetAt(0, 0, 2.0);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    state.openSequence(QString());
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    state.undo();
    QCOMPARE(state.activeSequenceId(), sequenceId);
    QVERIFY(state.project()->tracks().at(0).clips.isEmpty());
    state.openSequence(QString());
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);

    const drift::Project loaded = drift::Project::fromJson(state.project()->toJson()).value();
    QCOMPARE(loaded.rootTracks().at(0).clips.size(), 2);
    QVERIFY(loaded.hasSequence(sequenceId));

    state.undo();
    QVERIFY(state.activeSequenceId().isEmpty());
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    QVERIFY(state.project()->sequenceIds().isEmpty());
}

void EditorStateTest::dissolveCompositeRoundTrip()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTwoClipSelection(library, state);
    drift::Track second;
    second.type = drift::TrackType::Video;
    drift::Clip moved = state.project()->tracks()[0].clips.takeLast();
    second.clips.append(moved);
    state.project()->tracks().append(second);
    state.project()->ensureTrackIds();
    QCOMPARE(state.project()->tracks().size(), 2);
    state.setSelection({ClipRefView{0, 0},
                        ClipRefView{1, 0}});
    state.makeCompositeFromSelection();
    QCOMPARE(state.project()->sequenceIds().size(), 1);
    QCOMPARE(library.count(), 2);

    int compositeTrack = -1;
    for (int t = 0; t < state.project()->tracks().size(); ++t) {
        for (const drift::Clip &clip : state.project()->tracks().at(t).clips) {
            if (clip.type == drift::ClipType::Composite)
                compositeTrack = t;
        }
    }
    QVERIFY(compositeTrack >= 0);
    QVERIFY(state.canDissolveComposite(compositeTrack, 0));
    state.dissolveComposite(compositeTrack, 0);

    const drift::Project &project = *state.project();
    QVERIFY(project.sequenceIds().isEmpty());
    QCOMPARE(library.count(), 1);
    QList<drift::TimeUs> starts;
    int clips = 0;
    int occupied = 0;
    for (const drift::Track &track : project.tracks()) {
        QCOMPARE(track.type, drift::TrackType::Video);
        if (!track.clips.isEmpty())
            ++occupied;
        for (const drift::Clip &clip : track.clips) {
            ++clips;
            QCOMPARE(clip.type, drift::ClipType::Video);
            QCOMPARE(clip.timelineDuration, drift::secondsToUs(5.0));
            starts.append(clip.timelineStart);
        }
    }
    std::sort(starts.begin(), starts.end());
    QCOMPARE(clips, 2);
    QCOMPARE(starts, (QList<drift::TimeUs>{drift::secondsToUs(1.0), drift::secondsToUs(10.0)}));
    QCOMPARE(state.selection().size(), 2);
    QVERIFY(occupied >= 1);

    state.undo();
    QCOMPARE(project.sequenceIds().size(), 1);
}

// #48: rows a dissolve adds take the next free numbers; tracks already there keep theirs.
void EditorStateTest::dissolveCompositeKeepsTrackNumbers()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTwoClipSelection(library, state);
    drift::Track second;
    second.type = drift::TrackType::Video;
    drift::Clip moved = state.project()->tracks()[0].clips.takeLast();
    second.clips.append(moved);
    state.project()->tracks().append(second);
    state.project()->ensureTrackIds();
    state.setSelection({ClipRefView{0, 0},
                        ClipRefView{1, 0}});
    state.makeCompositeFromSelection();
    // Inside the composite, its tracks are numbered on their own.
    const QString sequenceId = state.project()->sequenceIds().constFirst();
    QList<int> inner;
    for (const drift::Track &track : state.project()->sequenceTracks(sequenceId))
        inner.append(track.number);
    std::sort(inner.begin(), inner.end());
    QCOMPARE(inner, (QList<int>{1, 2}));

    // Busy tracks everywhere the composite plays, so the dissolve has to add rows.
    int compositeTrack = -1;
    drift::TimeUs end = 0;
    for (int t = 0; t < state.project()->tracks().size(); ++t)
        for (const drift::Clip &clip : state.project()->tracks().at(t).clips)
            if (clip.type == drift::ClipType::Composite) {
                compositeTrack = t;
                end = clip.timelineEnd();
            }
    QVERIFY(compositeTrack >= 0);
    for (int t = 0; t < state.project()->tracks().size(); ++t) {
        if (t == compositeTrack)
            continue;
        drift::Clip filler;
        filler.id = QStringLiteral("filler-%1").arg(t);
        filler.type = drift::ClipType::Text;
        filler.timelineStart = 0;
        filler.timelineDuration = end;
        state.project()->tracks()[t].clips = {filler};
    }
    drift::Track top{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Clip topFiller;
    topFiller.id = QStringLiteral("filler-top");
    topFiller.type = drift::ClipType::Text;
    topFiller.timelineDuration = end;
    top.clips = {topFiller};
    state.project()->tracks().prepend(top);
    state.project()->ensureTrackIds();
    compositeTrack += 1;
    QHash<QString, int> numbers;
    for (const drift::Track &track : state.project()->tracks())
        numbers.insert(track.id, track.number);

    state.dissolveComposite(compositeTrack, 0);
    QSet<QString> seen;
    for (const drift::Track &track : state.project()->tracks()) {
        if (numbers.contains(track.id))
            QCOMPARE(track.number, numbers.value(track.id));
        if (track.number == 0)
            continue;
        const QString key = drift::trackNumberKind(track) + QString::number(track.number);
        QVERIFY2(!seen.contains(key), qPrintable(key));
        seen.insert(key);
    }
}

// #74: a replace whose probe a new project drops left its bin row busy until restart.
void EditorStateTest::replaceInterruptedByNewProjectClearsBusyRow()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto writeImage = [&](const QString &name) {
        QImage image(32, 24, QImage::Format_RGB32);
        image.fill(Qt::darkMagenta);
        const QString path = dir.filePath(name);
        return image.save(path) ? path : QString();
    };
    const QString first = writeImage(QStringLiteral("first.png"));
    const QString second = writeImage(QStringLiteral("second.png"));
    QVERIFY(!first.isEmpty() && !second.isEmpty());

    AssetLibrary library;
    AppController state(&library);
    const QStringList ids = library.importLocalPaths({first});
    QVERIFY(!ids.isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(!library.isImportPending(ids.first()), 10000);

    QVERIFY(state.bin()->replaceSource(library.indexOfId(ids.first()), QUrl::fromLocalFile(second)));
    QCOMPARE(state.bin()->replacingAssetId(), ids.first());
    QSignalSpy busy(state.bin(), &MediaBinController::replacingAssetIdChanged);
    QSignalSpy finished(state.bin(), &MediaBinController::replaceFinishedFor);
    // Before the probe lands.
    state.projectFile()->newProject(/*silent=*/true);
    QVERIFY(state.bin()->replacingAssetId().isEmpty());
    QVERIFY(busy.count() >= 1);
    // Whoever waits on it (the replace dialog, the Source Lab) hears it failed.
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.first().at(0).toString(), ids.first());
    QCOMPARE(finished.first().at(1).toBool(), false);
    // And it stays clear once the dropped probe has landed: run it to completion, then deliver
    // whatever it posted back.
    QTRY_VERIFY_WITH_TIMEOUT(library.backgroundJobsIdle(), 30000);
    QCoreApplication::processEvents();
    QVERIFY(state.bin()->replacingAssetId().isEmpty());
}

void EditorStateTest::compositeSeparateAudioAndRemoval()
{
    AssetLibrary library;
    AppController state(&library);
    setUpTwoClipSelection(library, state);
    state.makeCompositeFromSelection();
    const drift::Clip composite = state.project()->tracks().at(0).clips.at(0);

    state.selectClip(0, 0);
    QVERIFY(state.canSeparateAudioSelection());
    state.separateAudioFromSelection();
    const drift::Project &project = *state.project();
    const drift::Clip *audio = nullptr;
    for (const drift::Track &track : project.tracks()) {
        for (const drift::Clip &clip : track.clips) {
            if (clip.type == drift::ClipType::Audio)
                audio = &clip;
        }
    }
    QVERIFY(audio);
    QCOMPARE(audio->sequenceId, composite.sequenceId);
    QVERIFY(!audio->linkId.isEmpty());
    QCOMPARE(audio->sourceVideoClipId, composite.id);

    // Removing the composite from the bin takes its instances, its sequence and its tab with it.
    state.openCompositeClip(0, 0);
    QCOMPARE(state.removeAssetsAndClips({composite.assetId}), 1);
    QVERIFY(state.activeSequenceId().isEmpty());
    QVERIFY(!state.project()->hasSequence(composite.sequenceId));
    QVERIFY(state.sequenceTabs().isEmpty());
}

void EditorStateTest::sourceFramingPreservesOriginalAndUndoes()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    AssetLibrary library;
    AppController state(&library);
    state.project()->setResolution(1920, 1080);
    drift::MediaAsset asset;
    asset.kind = drift::MediaKind::Video;
    asset.path = file.fileName();
    asset.width = 3840;
    asset.height = 2160;
    asset.durationUs = drift::secondsToUs(10);
    const QString id = state.project()->addAsset(asset);
    library.syncToProject();
    QVERIFY(state.bin()->saveEdit(0, 2, 8, 0.25, 0.25, 0.5, 0.5));
    QCOMPARE(state.project()->asset(id)->path, asset.path);
    QCOMPARE(state.project()->asset(id)->width, 3840);
    state.addClipFromAssetAt(0, 0, 0);
    const auto clip = state.project()->tracks().at(0).clips.at(0);
    QCOMPARE(clip.sourceFrame, QRectF(0.25, 0.25, 0.5, 0.5));
    QCOMPARE(clip.srcIn, drift::secondsToUs(2));
    QCOMPARE(clip.srcOut, drift::secondsToUs(8));
    QCOMPARE(clip.timelineDuration, drift::secondsToUs(6));
    QCOMPARE(state.clipAt(0, 0).sourceWidth, 3840);
    QVERIFY(state.setClipSourceFrame(clip.id, 0, 0, 1, 1));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).sourceFrame, QRectF(0, 0, 1, 1));
    QCOMPARE(state.project()->asset(id)->sourceFrame, clip.sourceFrame);
    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).sourceFrame, clip.sourceFrame);
    state.redo();
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).sourceFrame, QRectF(0, 0, 1, 1));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).path, asset.path);
    QVERIFY(!state.setClipSourceFrame(QStringLiteral("deleted"), 0, 0, 1, 1));

    auto &unlaid = state.project()->tracks()[0].clips[0];
    unlaid.scaleX = {};
    unlaid.scaleY = {};
    QVERIFY(state.setClipSourceFrame(clip.id, 0.25, 0.25, 0.5, 0.5));
    QVERIFY(state.project()->tracks().at(0).clips.at(0).scaleX.isEmpty());
    QVERIFY(state.project()->tracks().at(0).clips.at(0).scaleY.isEmpty());
}

void EditorStateTest::undoLibraryClipDropOntoExistingTrack()
{
    AssetLibrary library;
    AppController state(&library);

    drift::MediaAsset asset;
    asset.name = QStringLiteral("clip.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/nonexistent/clip.mp4");
    asset.durationUs = drift::secondsToUs(5.0);
    state.project()->addAsset(asset);
    library.syncToProject();
    QCOMPARE(library.count(), 1);

    QCOMPARE(state.tracks().size(), 1);
    QVERIFY(state.project()->tracks().at(0).clips.isEmpty());

    state.addClipFromAssetAt(0, 0, 1.0);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QVERIFY(state.undoAvailable());

    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 0);
    QVERIFY(state.redoAvailable());

    state.redo();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
}

void EditorStateTest::undoTrackMute()
{
    AssetLibrary library;
    AppController state(&library);
    QVERIFY(!state.trackMuted(0));
    state.setTrackMuted(0, true);
    QVERIFY(state.trackMuted(0));
    QVERIFY(state.undoAvailable());
    state.undo();
    QVERIFY(!state.trackMuted(0));
}

void EditorStateTest::undoBookmarkAdd()
{
    AssetLibrary library;
    AppController state(&library);
    QCOMPARE(state.bookmarks().size(), 0);
    state.addBookmark(1.5, QStringLiteral("Test"));
    QCOMPARE(state.bookmarks().size(), 1);
    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(state.bookmarks().size(), 0);
}

namespace {
// The history settings live in QSettings: isolated from the host's store, and removed again so a
// crash mid-test cannot leave a limit behind for the other history tests.
auto restoreUndoHistorySettings()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestUndoHistory"));
    const auto clear = [] {
        QSettings settings;
        settings.remove(QStringLiteral("editor/undoHistoryMode"));
        settings.remove(QStringLiteral("editor/undoHistoryLimit"));
    };
    clear();
    return qScopeGuard([org, app, clear] {
        clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });
}
} // namespace

void EditorStateTest::recentFontsPersistNewestFirstAndCapped()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestRecentFonts"));
    const auto clear = [] { QSettings().remove(QStringLiteral("text/recentFonts")); };
    clear();
    const auto restore = qScopeGuard([org, app, clear] {
        clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });

    {
        PreferencesController prefs;
        QVERIFY(prefs.recentFonts().isEmpty());
        for (int i = 0; i < 10; ++i)
            prefs.pushRecentFont(QStringLiteral("Font %1").arg(i));
        prefs.pushRecentFont(QStringLiteral("Font 5"));
        prefs.pushRecentFont(QString());
        QCOMPARE(prefs.recentFonts().size(), 8);
        QCOMPARE(prefs.recentFonts().first(), QStringLiteral("Font 5"));
        QCOMPARE(prefs.recentFonts().count(QStringLiteral("Font 5")), 1);
        QVERIFY(!prefs.recentFonts().contains(QStringLiteral("Font 0")));
    }
    PreferencesController reloaded;
    QCOMPARE(reloaded.recentFonts().size(), 8);
    QCOMPARE(reloaded.recentFonts().first(), QStringLiteral("Font 5"));
}

void EditorStateTest::undoHistorySurvivesSaveAndLoad()
{
    const auto restore = restoreUndoHistorySettings();
    AssetLibrary library;
    AppController state(&library);
    state.preferences()->setUndoHistoryMode(QStringLiteral("project"));
    for (int i = 0; i < 60; ++i)
        state.addBookmark(i + 1.0, QStringLiteral("B%1").arg(i));
    QCOMPARE(state.bookmarks().size(), 60);
    state.undo();
    state.undo();
    QCOMPARE(state.bookmarks().size(), 58);
    const QByteArray saved = state.serializeProjectJson();

    AppController reopened(&library);
    const auto reopenedApply = reopened.applyProjectJson(saved);
    QVERIFY2(reopenedApply, reopenedApply ? "" : qPrintable(reopenedApply.error()));
    QCOMPARE(reopened.bookmarks().size(), 58);
    QCOMPARE(reopened.m_undoStack.count(), 60);
    QCOMPARE(reopened.undoIndex(), 58);
    QVERIFY(reopened.undoAvailable());
    QVERIFY(reopened.redoAvailable());
    QVERIFY(!reopened.m_projectFile->hasUnsavedChanges());

    reopened.redo();
    reopened.redo();
    QCOMPARE(reopened.bookmarks().size(), 60);
    reopened.undo();
    reopened.undo();
    reopened.undo();
    QCOMPARE(reopened.bookmarks().size(), 57);

    reopened.addBookmark(100.0, QStringLiteral("New"));
    QVERIFY(!reopened.redoAvailable());
    QCOMPARE(reopened.m_undoStack.count(), 58);

    AppController legacy(&library);
    QJsonObject root = QJsonDocument::fromJson(saved).object();
    root.remove(QStringLiteral("undoHistory"));
    QVERIFY(legacy.applyProjectJson(QJsonDocument(root).toJson()));
    QCOMPARE(legacy.bookmarks().size(), 58);
    QVERIFY(!legacy.undoAvailable());
    QVERIFY(!legacy.redoAvailable());

    // States are plain JSON objects, one per distinct project content.
    const QJsonObject history = QJsonDocument::fromJson(saved).object().value(QStringLiteral("undoHistory")).toObject();
    QVERIFY(!history.contains(QStringLiteral("blobs")));
    QCOMPARE(history.value(QStringLiteral("states")).toArray().size(), 61);
    QVERIFY(history.value(QStringLiteral("states")).toArray().at(0).isObject());
    QCOMPARE(history.value(QStringLiteral("steps")).toArray().size(), 60);
}

void EditorStateTest::savedBundleKeepsHistoryAndShrinksIt()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    const auto restoreHistory = restoreUndoHistorySettings();
    AssetLibrary library;
    AppController state(&library);
    state.preferences()->setUndoHistoryMode(QStringLiteral("project"));
    for (int i = 0; i < 6; ++i)
        state.addTextClip(QStringLiteral("Title %1 with a reasonably long caption").arg(i), i * 2.0);
    for (int i = 0; i < 50; ++i)
        state.addBookmark(i + 1.0, QStringLiteral("Bookmark %1").arg(i));
    state.undo();
    state.undo();
    const int steps = state.m_undoStack.count();
    const int index = state.undoIndex();
    QVERIFY(steps >= 50);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("history.drift"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    QVERIFY(state.projectFile()->saveInFlight());
    state.projectFile()->waitForSave();
    QVERIFY(!state.projectFile()->saveInFlight());
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QCOMPARE(state.lastMessage(), QStringLiteral("Project saved"));

    // What the first design stored: every state compressed and base64-encoded on its own.
    qint64 perStateBytes = 0;
    {
        const QJsonObject history = QJsonDocument::fromJson(state.serializeProjectJson())
                                        .object().value(QStringLiteral("undoHistory")).toObject();
        for (const QJsonValue &value : history.value(QStringLiteral("states")).toArray()) {
            const QByteArray json = QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
            perStateBytes += qCompress(json, 6).toBase64().size();
        }
    }
    const qint64 bundleBytes = QFileInfo(path).size();
    qInfo() << "history steps" << steps << "per-state qCompress+base64 bytes" << perStateBytes
            << "bundle bytes" << bundleBytes;
    QVERIFY(bundleBytes < perStateBytes);

    AppController reopened(&library);
    reopened.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY(!reopened.projectFile()->projectLoadPending());
    QCOMPARE(reopened.m_undoStack.count(), steps);
    QCOMPARE(reopened.undoIndex(), index);
    QVERIFY(reopened.redoAvailable());
    reopened.redo();
    reopened.redo();
    QCOMPARE(reopened.bookmarks().size(), 50);
}

void EditorStateTest::undoHistoryLimitDropsTheOldestSteps()
{
    const auto restore = restoreUndoHistorySettings();
    AssetLibrary library;
    AppController state(&library);
    state.preferences()->setUndoHistoryMode(QStringLiteral("project"));
    state.preferences()->setUndoHistoryLimit(3);

    for (int i = 0; i < 5; ++i)
        state.addBookmark(i + 1.0, QStringLiteral("Bookmark %1").arg(i));
    QTRY_COMPARE(state.m_undoStack.count(), 3);
    QCOMPARE(state.undoIndex(), 3);
    QCOMPARE(state.undoHistory().size(), 3);

    // The newest three steps still undo and redo exactly; the two before them are gone.
    for (int i = 0; i < 3; ++i)
        state.undo();
    QCOMPARE(state.bookmarks().size(), 2);
    QVERIFY(!state.undoAvailable());
    for (int i = 0; i < 3; ++i)
        state.redo();
    QCOMPARE(state.bookmarks().size(), 5);

    // The limit counts steps that can be undone. Undone ones (redo) are kept: with one step
    // left to undo and two to redo, a limit of 1 drops nothing.
    state.undo();
    state.undo();
    state.preferences()->setUndoHistoryLimit(1);
    QCoreApplication::processEvents();
    QCOMPARE(state.m_undoStack.count(), 3);
    QCOMPARE(state.undoIndex(), 1);
    // Redoing them takes the stack past the limit again, so the oldest go once each redo lands.
    state.redo();
    state.redo();
    QCOMPARE(state.bookmarks().size(), 5);
    QTRY_COMPARE(state.m_undoStack.count(), 1);
    QCOMPARE(state.undoIndex(), 1);

    // No limit: steps accumulate again.
    state.preferences()->setUndoHistoryLimit(0);
    for (int i = 0; i < 4; ++i)
        state.addBookmark(10.0 + i, QStringLiteral("More %1").arg(i));
    QCoreApplication::processEvents();
    QCOMPARE(state.m_undoStack.count(), 5);
}

void EditorStateTest::undoHistoryBudgetDropsStepsTheStepLimitWouldKeep()
{
    const auto restore = restoreUndoHistorySettings();
    AssetLibrary library;
    AppController state(&library);
    state.preferences()->setUndoHistoryMode(QStringLiteral("project"));
    state.preferences()->setUndoHistoryLimit(100);

    // A step holds a snapshot of the whole project on each side, so what the history costs is
    // the project's size times the steps kept -- which is how a 14-minute project with captions
    // reached tens of gigabytes while the step limit reported nothing wrong. With room for about
    // four snapshots the stack has to stop at a step or two, whatever the limit of 100 says.
    const qint64 snapshot = state.project()->estimatedBytes();
    QVERIFY(snapshot > 0);
    const qint64 budget = AppController::s_undoHistoryBudgetBytes;
    AppController::s_undoHistoryBudgetBytes = snapshot * 4;
    const auto restoreBudget = qScopeGuard([budget] { AppController::s_undoHistoryBudgetBytes = budget; });

    for (int i = 0; i < 12; ++i)
        state.addBookmark(i + 1.0, QStringLiteral("Bookmark %1").arg(i));
    QCoreApplication::processEvents();
    QVERIFY2(state.m_undoStack.count() <= 2,
             qPrintable(QStringLiteral("kept %1 steps").arg(state.m_undoStack.count())));
    // One applied step always survives: a project too big for the budget on its own is not
    // something dropping history can fix, and leaving no undo at all would be worse.
    QCOMPARE(state.m_undoStack.count(), 1);
    QCOMPARE(state.undoIndex(), 1);

    // Every edit still landed, and the step that was kept is the newest one.
    QCOMPARE(state.bookmarks().size(), 12);
    state.undo();
    QCOMPARE(state.bookmarks().size(), 11);
    QVERIFY(!state.undoAvailable());

    // Back under the budget, steps accumulate again up to the step limit.
    AppController::s_undoHistoryBudgetBytes = budget;
    for (int i = 0; i < 5; ++i)
        state.addBookmark(100.0 + i, QStringLiteral("More %1").arg(i));
    QCoreApplication::processEvents();
    QCOMPARE(state.m_undoStack.count(), 5);
}

void EditorStateTest::undoHistoryOffKeepsNoSteps()
{
    const auto restore = restoreUndoHistorySettings();
    AssetLibrary library;
    AppController state(&library);
    state.addBookmark(1.0, QStringLiteral("Kept as a step"));
    QCoreApplication::processEvents();
    QCOMPARE(state.m_undoStack.count(), 1);

    // Even an undone step goes: off keeps nothing to redo either, and the project stays as is.
    state.undo();
    QVERIFY(state.redoAvailable());
    state.preferences()->setUndoHistoryMode(QStringLiteral("off"));
    QTRY_COMPARE(state.m_undoStack.count(), 0);
    QVERIFY(!state.redoAvailable());
    QCOMPARE(state.bookmarks().size(), 0);
    state.addBookmark(1.0, QStringLiteral("Again"));
    state.addBookmark(2.0, QStringLiteral("No step"));
    QTRY_VERIFY(!state.undoAvailable());
    QCOMPARE(state.m_undoStack.count(), 0);
    QCOMPARE(state.bookmarks().size(), 2);
}

void EditorStateTest::sessionUndoHistoryIsNotSaved()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto testMode = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    const auto restore = restoreUndoHistorySettings();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("session.drift"));

    AssetLibrary library;
    AppController state(&library);
    state.preferences()->setUndoHistoryMode(QStringLiteral("project"));
    for (int i = 0; i < 3; ++i)
        state.addBookmark(i + 1.0, QStringLiteral("Bookmark %1").arg(i));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();

    // Kept for this session: undo still works here, but neither a save nor the exported JSON
    // carries the history, and a history saved earlier is not loaded back.
    state.preferences()->setUndoHistoryMode(QStringLiteral("session"));
    QVERIFY(state.undoAvailable());
    QVERIFY(!QJsonDocument::fromJson(state.serializeProjectJson())
                 .object().contains(QStringLiteral("undoHistory")));

    AppController reopened(&library);
    reopened.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY(!reopened.projectFile()->projectLoadPending());
    QCOMPARE(reopened.bookmarks().size(), 3);
    QCOMPARE(reopened.m_undoStack.count(), 0);

    state.addBookmark(9.0, QStringLiteral("Session edit"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    state.preferences()->setUndoHistoryMode(QStringLiteral("project"));
    AppController again(&library);
    again.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY(!again.projectFile()->projectLoadPending());
    QCOMPARE(again.bookmarks().size(), 4);
    QCOMPARE(again.m_undoStack.count(), 0); // the file has none to load
}

void EditorStateTest::undoHistoryLimitAppliesToALoadedHistory()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto testMode = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    const auto restore = restoreUndoHistorySettings();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("long.drift"));

    AssetLibrary library;
    AppController state(&library);
    state.preferences()->setUndoHistoryMode(QStringLiteral("project"));
    state.preferences()->setUndoHistoryLimit(0);
    for (int i = 0; i < 6; ++i)
        state.addBookmark(i + 1.0, QStringLiteral("Bookmark %1").arg(i));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();

    state.preferences()->setUndoHistoryLimit(2);
    AppController reopened(&library);
    reopened.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY(!reopened.projectFile()->projectLoadPending());
    QTRY_COMPARE(reopened.m_undoStack.count(), 2);
    QCOMPARE(reopened.bookmarks().size(), 6);
}

void EditorStateTest::sessionUndoHistoryComesBackFromRecovery()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto testMode = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    const auto restore = restoreUndoHistorySettings();
    const QString recovery = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                           + QStringLiteral("/recovery/autosave.json");
    QFile::remove(recovery);
    const auto cleanup = qScopeGuard([recovery] { QFile::remove(recovery); });

    AssetLibrary library;
    {
        AppController state(&library);
        state.preferences()->setUndoHistoryMode(QStringLiteral("session"));
        state.preferences()->setUndoHistoryLimit(0);
        for (int i = 0; i < 4; ++i)
            state.addBookmark(i + 1.0, QStringLiteral("B%1").arg(i));
        state.projectFile()->flushRecoverySnapshot();
        QTRY_VERIFY(QFileInfo::exists(recovery));
    }
    // The crashed session's own history: kept by "session", unlike a saved project's.
    AppController reopened(&library);
    QVERIFY(reopened.projectFile()->recoveryAvailable());
    reopened.projectFile()->restoreAutosave();
    QTRY_VERIFY(!reopened.projectFile()->projectLoadPending());
    QCOMPARE(reopened.bookmarks().size(), 4);
    QCOMPARE(reopened.m_undoStack.count(), 4);
}

void EditorStateTest::editDuringSaveKeepsProjectModified()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    AssetLibrary library;
    AppController state(&library);
    state.addBookmark(1.0, QStringLiteral("Before"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("edited.drift"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    // The completion is queued behind this call, so this edit lands after the snapshot.
    state.addBookmark(2.0, QStringLiteral("During"));
    state.projectFile()->waitForSave();
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    QCOMPARE(state.projectFile()->currentProjectPath(), path);

    AppController reopened(&library);
    reopened.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY(!reopened.projectFile()->projectLoadPending());
    QCOMPARE(reopened.bookmarks().size(), 1);

    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
}

void EditorStateTest::overlappingSavesRunInOrder()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    AssetLibrary library;
    AppController state(&library);
    state.addBookmark(1.0, QStringLiteral("One"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString first = dir.filePath(QStringLiteral("first.drift"));
    const QString second = dir.filePath(QStringLiteral("second.drift"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(first));
    state.addBookmark(2.0, QStringLiteral("Two"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(second));
    state.projectFile()->waitForSave();

    QVERIFY(!state.projectFile()->saveInFlight());
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QCOMPARE(state.projectFile()->currentProjectPath(), second);

    AppController a(&library);
    a.projectFile()->loadProject(QUrl::fromLocalFile(first));
    QTRY_VERIFY(!a.projectFile()->projectLoadPending());
    QCOMPARE(a.bookmarks().size(), 1);
    AppController b(&library);
    b.projectFile()->loadProject(QUrl::fromLocalFile(second));
    QTRY_VERIFY(!b.projectFile()->projectLoadPending());
    QCOMPARE(b.bookmarks().size(), 2);
}

void EditorStateTest::recoveryFileIsCompressedAndRestores()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    const QString recovery = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                           + QStringLiteral("/recovery/autosave.json");
    QFile::remove(recovery);
    const auto cleanup = qScopeGuard([recovery] { QFile::remove(recovery); });

    AssetLibrary library;
    {
        AppController state(&library);
        for (int i = 0; i < 20; ++i)
            state.addBookmark(i + 1.0, QStringLiteral("B%1").arg(i));
        state.undo();
        QVERIFY(state.projectFile()->hasUnsavedChanges());
        state.projectFile()->flushRecoverySnapshot();
        QTRY_VERIFY(QFileInfo::exists(recovery));
    }
    QFile file(recovery);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.read(4), QByteArray("\x28\xb5\x2f\xfd", 4));
    file.close();

    AppController reopened(&library);
    QVERIFY(reopened.projectFile()->recoveryAvailable());
    reopened.projectFile()->restoreAutosave();
    QTRY_VERIFY(!reopened.projectFile()->projectLoadPending());
    QCOMPARE(reopened.bookmarks().size(), 19);
    QCOMPARE(reopened.m_undoStack.count(), 20);
    QCOMPARE(reopened.undoIndex(), 19);
    QVERIFY(reopened.redoAvailable());
}

// An idle session with unsaved work used to rewrite the whole project and every history state
// into the recovery file on every autosave tick, keeping a core busy with nothing changing.
void EditorStateTest::recoverySnapshotSkipsAnUnchangedProject()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    const QString recovery = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                           + QStringLiteral("/recovery/autosave.json");
    QFile::remove(recovery);
    const auto cleanup = qScopeGuard([recovery] { QFile::remove(recovery); });

    AssetLibrary library;
    AppController state(&library);
    state.addBookmark(1.0, QStringLiteral("Unsaved"));
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    state.projectFile()->flushRecoverySnapshot();
    QTRY_VERIFY(QFileInfo::exists(recovery));

    // Nothing changed since: no rewrite. (The file is removed behind its back to see that.)
    QVERIFY(QFile::remove(recovery));
    state.projectFile()->flushRecoverySnapshot();
    // A rewrite would be queued synchronously by the flush.
    QVERIFY(!state.projectFile()->m_recoveryPromotePending);
    QVERIFY(!state.projectFile()->m_recoveryWrite.isRunning());
    QVERIFY(!QFileInfo::exists(recovery));

    // An edit, or an undo, is a change again.
    state.addBookmark(2.0, QStringLiteral("Another"));
    state.projectFile()->flushRecoverySnapshot();
    QTRY_VERIFY(QFileInfo::exists(recovery));
    QVERIFY(QFile::remove(recovery));
    state.undo();
    state.projectFile()->flushRecoverySnapshot();
    QTRY_VERIFY(QFileInfo::exists(recovery));

    // A snapshot that did not reach the file is not taken as current: with a directory in the
    // way the promote fails, and once it is gone the same unchanged project is written.
    QVERIFY(QFile::remove(recovery));
    state.addBookmark(3.0, QStringLiteral("Blocked"));
    QVERIFY(QDir().mkpath(recovery));
    state.projectFile()->flushRecoverySnapshot();
    // Until the blocked attempt has run its promote: the directory goes only after it failed.
    QTRY_VERIFY(!state.projectFile()->m_recoveryPromotePending);
    QVERIFY(!QFileInfo::exists(recovery + QStringLiteral(".tmp")));
    QVERIFY(QFileInfo(recovery).isDir());
    QVERIFY(QDir(recovery).removeRecursively());
    state.projectFile()->flushRecoverySnapshot();
    QTRY_VERIFY(QFileInfo(recovery).isFile());
}

void EditorStateTest::legacyPlainRecoveryFileStillRestores()
{
    const auto restoreHistory = restoreUndoHistorySettings();
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    const QString recovery = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                           + QStringLiteral("/recovery/autosave.json");
    QDir().mkpath(QFileInfo(recovery).absolutePath());
    const auto cleanup = qScopeGuard([recovery] { QFile::remove(recovery); });

    AssetLibrary library;
    {
        AppController state(&library);
        state.preferences()->setUndoHistoryMode(QStringLiteral("project"));
        for (int i = 0; i < 5; ++i)
            state.addBookmark(i + 1.0, QStringLiteral("B%1").arg(i));
        QJsonObject root = QJsonDocument::fromJson(state.serializeProjectJson()).object();
        root.insert(QStringLiteral("__recovery"),
                    QJsonObject{{QStringLiteral("originalPath"), QString()},
                                {QStringLiteral("projectName"), QStringLiteral("Legacy")},
                                {QStringLiteral("savedAt"), QStringLiteral("2026-01-01T00:00:00")}});
        QFile::remove(recovery);
        QFile file(recovery);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    }

    AppController reopened(&library);
    QVERIFY(reopened.projectFile()->recoveryAvailable());
    QCOMPARE(reopened.projectFile()->recoveryInfo().projectName,
             QStringLiteral("Legacy"));
    reopened.projectFile()->restoreAutosave();
    QTRY_VERIFY(!reopened.projectFile()->projectLoadPending());
    QCOMPARE(reopened.bookmarks().size(), 5);
    QCOMPARE(reopened.m_undoStack.count(), 5);
}

void EditorStateTest::bookmarkCreationRequestsInlineName()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Pad"), 0.0);
    state.setClipDuration(0, 0, 10.0);
    QSignalSpy edits(&state, &AppController::bookmarkNameEditRequested);
    state.setPlayheadSeconds(2.0);
    state.toggleBookmarkAtPlayhead();
    QCOMPARE(edits.count(), 1);
    QCOMPARE(edits.at(0).at(0).toInt(), 0);
    QCOMPARE(state.project()->bookmarks().at(0).label, QStringLiteral("Bookmark 1"));
    state.updateBookmark(0, 2.0, QStringLiteral("intro"));
    const auto restored = drift::Project::fromJson(state.project()->toJson());
    QVERIFY2(restored.has_value(), restored ? "" : qPrintable(restored.error()));
    QCOMPARE(restored->bookmarks().at(0).label, QStringLiteral("intro"));
    QCOMPARE(restored->bookmarks().at(0).timeUs, drift::secondsToUs(2.0));
    state.setPlayheadSeconds(4.0);
    state.toggleBookmarkAtPlayhead();
    QCOMPARE(edits.count(), 2);
    QCOMPARE(edits.at(1).at(0).toInt(), 1);
    QCOMPARE(state.project()->bookmarks().at(1).label, QStringLiteral("Bookmark 2"));
    state.undo();
    QCOMPARE(state.project()->bookmarks().size(), 1);
    QCOMPARE(state.project()->bookmarks().at(0).label, QStringLiteral("intro"));
    state.redo();
    QCOMPARE(state.project()->bookmarks().size(), 2);
    state.updateBookmark(1, 4.0, QStringLiteral("Bookmark 3"));
    state.setPlayheadSeconds(6.0);
    state.toggleBookmarkAtPlayhead();
    QCOMPARE(state.project()->bookmarks().at(2).label, QStringLiteral("Bookmark 4"));
}

void EditorStateTest::bookmarkNavigationAndToggle()
{
    AssetLibrary library;
    AppController state(&library);
    // Project duration follows the longest clip; without one the playhead clamps to 0.
    state.addTextClip(QStringLiteral("Pad"), 0.0);
    state.setClipDuration(0, 0, 10.0);

    state.addBookmark(1.0, QStringLiteral("A"));
    state.addBookmark(3.0, QStringLiteral("B"));
    state.addBookmark(5.0, QStringLiteral("C"));
    QCOMPARE(state.bookmarks().size(), 3);

    state.setPlayheadSeconds(2.0);
    state.goToNextBookmark();
    QCOMPARE(state.playheadSeconds(), 3.0);

    state.goToNextBookmark();
    QCOMPARE(state.playheadSeconds(), 5.0);

    // Wrap to the earliest mark.
    state.goToNextBookmark();
    QCOMPARE(state.playheadSeconds(), 1.0);

    state.goToPreviousBookmark();
    QCOMPARE(state.playheadSeconds(), 5.0);

    state.updateBookmark(1, 3.0, QStringLiteral("Bridge"));
    QCOMPARE(state.bookmarks().at(1).label,
             QStringLiteral("Bridge"));

    // Toggle at an existing mark removes it; toggle elsewhere adds one.
    state.setPlayheadSeconds(3.0);
    state.toggleBookmarkAtPlayhead();
    QCOMPARE(state.bookmarks().size(), 2);

    state.setPlayheadSeconds(4.0);
    state.toggleBookmarkAtPlayhead();
    QCOMPARE(state.bookmarks().size(), 3);

    // A bookmark three frames after another is within the 150 ms snap radius,
    // but toggling it must add a second mark, not delete the nearby first one.
    state.setPlayheadSeconds(4.1);
    state.toggleBookmarkAtPlayhead();
    QCOMPARE(state.bookmarks().size(), 4);
    QCOMPARE(state.bookmarks().at(2).seconds(), 4.0);
    // Timeline storage uses integer microseconds, which can truncate a sub-microsecond
    // fraction when converting a decimal playhead position.
    QVERIFY(qAbs(state.bookmarks().at(3).seconds()
                 - 4.1) < 0.000002);

    // Toggling an existing mark still removes that exact frame's bookmark.
    state.setPlayheadSeconds(4.1);
    state.toggleBookmarkAtPlayhead();
    QCOMPARE(state.bookmarks().size(), 3);
}

void EditorStateTest::editPointNavigationWalksEveryClipEdge()
{
    AssetLibrary library;
    AppController state(&library);
    // Snapping would drag the clips below onto each other's edges as they are placed.
    state.setSnapEnabled(false);
    state.addAdjustmentClip(0.0, 4.0);   // edges at 0 and 4
    state.addAdjustmentClip(6.0, 3.0);   // edges at 6 and 9, with a gap from 4
    // On its own track: cut points are timeline-wide, not scoped to the selection.
    state.addTextClip(QStringLiteral("Title"), 12.0);   // edges at 12 and 17

    state.setPlayheadSeconds(0.0);
    for (double expected : {4.0, 6.0, 9.0, 12.0, 17.0}) {
        state.triggerAction(QStringLiteral("nextEdit"));
        QCOMPARE(state.playheadSeconds(), expected);
    }
    // Clamps at the last cut rather than wrapping the way the bookmark pair does.
    state.triggerAction(QStringLiteral("nextEdit"));
    QCOMPARE(state.playheadSeconds(), 17.0);

    for (double expected : {12.0, 9.0, 6.0, 4.0, 0.0}) {
        state.triggerAction(QStringLiteral("previousEdit"));
        QCOMPARE(state.playheadSeconds(), expected);
    }
    state.triggerAction(QStringLiteral("previousEdit"));
    QCOMPARE(state.playheadSeconds(), 0.0);

    state.setPlayheadSeconds(5.0);
    state.triggerAction(QStringLiteral("goToStart"));
    QCOMPARE(state.playheadSeconds(), 0.0);
}

void EditorStateTest::arrowKeysJogAndJumpThePlayhead()
{
    // Isolated from whatever the host has stored under shortcuts/.
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestArrowKeys"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("shortcuts"));
        QSettings().remove(QStringLiteral("keymap"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });
    QSettings().remove(QStringLiteral("shortcuts"));
    QSettings().remove(QStringLiteral("keymap"));

    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Pad"), 0.0);
    state.setClipDuration(0, 0, 30.0);

    QCOMPARE(state.shortcutFor(QStringLiteral("stepBack")), QStringLiteral("Left"));
    QCOMPARE(state.shortcutFor(QStringLiteral("stepForward")), QStringLiteral("Right"));
    QCOMPARE(state.shortcutFor(QStringLiteral("jumpBack")), QStringLiteral("Shift+Left"));
    QCOMPARE(state.shortcutFor(QStringLiteral("jumpForward")), QStringLiteral("Shift+Right"));
    QCOMPARE(state.shortcutFor(QStringLiteral("jumpBackFar")), QStringLiteral("Ctrl+Left"));
    QCOMPARE(state.shortcutFor(QStringLiteral("jumpForwardFar")), QStringLiteral("Ctrl+Right"));
    QCOMPARE(state.shortcutFor(QStringLiteral("search")), QStringLiteral("Ctrl+K"));
    const QList<drift::KeymapAction> actions = state.actions();
    QVERIFY(std::any_of(actions.cbegin(), actions.cend(), [](const drift::KeymapAction &action) {
        return action.id == QLatin1String("search");
    }));

    // What Main.qml's editor FocusScope does with an unaccepted arrow.
    const auto jog = [&state](int key, Qt::KeyboardModifiers mods) {
        const QString actionId = state.actionForArrowChord(key, mods);
        if (actionId.isEmpty())
            return false;
        state.triggerAction(actionId);
        return true;
    };

    state.setPlayheadSeconds(15.0);
    QVERIFY(jog(Qt::Key_Left, Qt::NoModifier));
    QVERIFY(state.playheadSeconds() < 15.0);
    state.setPlayheadSeconds(15.0);
    QVERIFY(jog(Qt::Key_Right, Qt::NoModifier));
    QVERIFY(state.playheadSeconds() > 15.0);

    state.setPlayheadSeconds(15.0);
    QVERIFY(jog(Qt::Key_Left, Qt::ShiftModifier));
    QCOMPARE(state.playheadSeconds(), 14.0);
    QVERIFY(jog(Qt::Key_Right, Qt::ShiftModifier));
    QCOMPARE(state.playheadSeconds(), 15.0);

    QVERIFY(jog(Qt::Key_Left, Qt::ControlModifier));
    QCOMPARE(state.playheadSeconds(), 5.0);
    QVERIFY(jog(Qt::Key_Right, Qt::ControlModifier));
    QCOMPARE(state.playheadSeconds(), 15.0);

    QVERIFY(!jog(Qt::Key_A, Qt::NoModifier));
    QCOMPARE(state.playheadSeconds(), 15.0);

    // Only the arrow chords are claimed here — everything else still belongs to the
    // ApplicationShortcut items, and answering for them would double-fire.
    QVERIFY(state.actionForArrowChord(Qt::Key_Home, Qt::NoModifier).isEmpty());
    QVERIFY(state.actionForArrowChord(Qt::Key_Up, Qt::AltModifier)
            == QStringLiteral("previousEdit"));
    QVERIFY(state.actionForArrowChord(Qt::Key_Left, Qt::AltModifier)
            == QStringLiteral("nudgeLeft"));
    // Nothing is bound to Meta+Left.
    QVERIFY(state.actionForArrowChord(Qt::Key_Left, Qt::MetaModifier).isEmpty());

    state.triggerAction(QStringLiteral("jumpBack"));
    QCOMPARE(state.playheadSeconds(), 14.0);
    state.triggerAction(QStringLiteral("jumpForwardFar"));
    QCOMPARE(state.playheadSeconds(), 24.0);
}

// The arrow-jog release moved stepBack/stepForward off Shift+Left/Right and handed
// those chords to the new jumpBack/jumpForward. "Reset shortcuts" writes every binding,
// so a great many installs carried the old pair in QSettings — which left two actions
// claiming Shift+Left, nothing on the bare arrows, and QHash order deciding which of the
// two answered.
void EditorStateTest::storedArrowShortcutsMigrateOntoTheNewJogLayout()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestShortcutMigration"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("shortcuts"));
        QSettings().remove(QStringLiteral("keymap"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });

    const auto seed = [](const QHash<QString, QString> &values) {
        QSettings settings;
        settings.remove(QStringLiteral("shortcuts"));
        settings.remove(QStringLiteral("keymap"));
        settings.beginGroup(QStringLiteral("shortcuts"));
        for (auto it = values.cbegin(); it != values.cend(); ++it)
            settings.setValue(it.key(), it.value());
        settings.endGroup();
        settings.sync();
    };

    AssetLibrary library;

    // What an install that had ever used "Reset shortcuts" looked like before the move.
    seed({{QStringLiteral("stepBack"), QStringLiteral("Shift+Left")},
          {QStringLiteral("stepForward"), QStringLiteral("Shift+Right")},
          {QStringLiteral("playPause"), QStringLiteral("Space")}});
    {
        AppController state(&library);
        QCOMPARE(state.shortcutFor(QStringLiteral("stepBack")), QStringLiteral("Left"));
        QCOMPARE(state.shortcutFor(QStringLiteral("stepForward")), QStringLiteral("Right"));
        QCOMPARE(state.shortcutFor(QStringLiteral("jumpBack")), QStringLiteral("Shift+Left"));
        QCOMPARE(state.shortcutFor(QStringLiteral("jumpForward")), QStringLiteral("Shift+Right"));
        QCOMPARE(state.actionForArrowChord(Qt::Key_Left, Qt::NoModifier),
                 QStringLiteral("stepBack"));
        QCOMPARE(state.actionForArrowChord(Qt::Key_Left, Qt::ShiftModifier),
                 QStringLiteral("jumpBack"));
        // Stamped, so the next launch leaves the (now deliberate) bindings alone, and the
        // legacy group is gone.
        QSettings settings;
        QCOMPARE(settings.value(QStringLiteral("keymap/schemaVersion")).toInt(), 1);
        QVERIFY(!settings.childGroups().contains(QStringLiteral("shortcuts")));
    }

    // A deliberate rebinding of the same action is not the superseded default, so it
    // survives untouched.
    seed({{QStringLiteral("stepBack"), QStringLiteral("Ctrl+Shift+Left")}});
    {
        AppController state(&library);
        QCOMPARE(state.shortcutFor(QStringLiteral("stepBack")),
                 QStringLiteral("Ctrl+Shift+Left"));
        QCOMPARE(state.actionForArrowChord(Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier),
                 QStringLiteral("stepBack"));
    }

    // A stored binding that now clashes with someone else's default keeps the chord;
    // the default that would have duplicated it is dropped rather than left to race it.
    seed({{QStringLiteral("nudgeLeft"), QStringLiteral("Left")}});
    {
        AppController state(&library);
        QCOMPARE(state.shortcutFor(QStringLiteral("nudgeLeft")), QStringLiteral("Left"));
        QCOMPARE(state.actionForArrowChord(Qt::Key_Left, Qt::NoModifier),
                 QStringLiteral("nudgeLeft"));
        QVERIFY(state.shortcutFor(QStringLiteral("stepBack")).isEmpty());
        // Nothing else was disturbed.
        QCOMPARE(state.shortcutFor(QStringLiteral("stepForward")), QStringLiteral("Right"));
    }
}

namespace {
// Controller defaults ride along in the same list; these tests are about the keyboard layout.
QStringList kb(const drift::Keymap &keymap, const QString &actionId)
{
    QStringList out;
    for (const QString &chord : keymap.bindings(actionId)) {
        if (!chord.startsWith(QLatin1String("Pad+")))
            out << chord;
    }
    return out;
}

struct KeymapSandbox {
    QString org = QCoreApplication::organizationName();
    QString app = QCoreApplication::applicationName();
    KeymapSandbox()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
        QCoreApplication::setApplicationName(QStringLiteral("DriftTestKeymap"));
        clear();
    }
    ~KeymapSandbox()
    {
        clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }
    static void clear()
    {
        QSettings settings;
        settings.remove(QStringLiteral("keymap"));
        settings.remove(QStringLiteral("shortcuts"));
        settings.sync();
    }
};
} // namespace

void EditorStateTest::keymapSupportsSeveralBindingsPerAction()
{
    KeymapSandbox sandbox;
    drift::Keymap keymap;
    QCOMPARE(kb(keymap, QStringLiteral("playPause")), QStringList{QStringLiteral("Space")});
    QVERIFY(!keymap.isModified(QStringLiteral("playPause")));

    QSignalSpy changed(&keymap, &drift::Keymap::changed);
    QVERIFY(keymap.addBinding(QStringLiteral("playPause"), QStringLiteral("F9")).isEmpty());
    QCOMPARE(changed.count(), 1);
    QCOMPARE(kb(keymap, QStringLiteral("playPause")), (QStringList{QStringLiteral("Space"), QStringLiteral("F9")}));
    QCOMPARE(keymap.actionFor(QStringLiteral("global"), QStringLiteral("F9")), QStringLiteral("playPause"));
    QVERIFY(keymap.isModified(QStringLiteral("playPause")));
    QVERIFY(keymap.chords().contains(QStringLiteral("F9")));
    QVERIFY(!keymap.chords().contains(QStringLiteral("Left")));
    QVERIFY(keymap.chords().contains(QStringLiteral("Ctrl+S")));

    // Adding what is already bound changes nothing.
    QVERIFY(keymap.addBinding(QStringLiteral("playPause"), QStringLiteral("F9")).isEmpty());
    QCOMPARE(changed.count(), 1);

    keymap.removeBinding(QStringLiteral("playPause"), QStringLiteral("Space"));
    QCOMPARE(kb(keymap, QStringLiteral("playPause")), QStringList{QStringLiteral("F9")});
    QVERIFY(keymap.actionFor(QStringLiteral("global"), QStringLiteral("Space")).isEmpty());

    keymap.resetAction(QStringLiteral("playPause"));
    QCOMPARE(kb(keymap, QStringLiteral("playPause")), QStringList{QStringLiteral("Space")});
    QVERIFY(!keymap.isModified(QStringLiteral("playPause")));

    AssetLibrary library;
    AppController state(&library);
    QVERIFY(state.keymap()->addBinding(QStringLiteral("playPause"), QStringLiteral("F9")).isEmpty());
    for (const drift::KeymapAction &action : state.actions()) {
        if (action.id != QLatin1String("playPause"))
            continue;
        QStringList shortcuts = action.shortcuts;
        shortcuts.removeIf([](const QString &chord) { return chord.startsWith(QLatin1String("Pad+")); });
        QCOMPARE(shortcuts, (QStringList{QStringLiteral("Space"), QStringLiteral("F9")}));
        QCOMPARE(action.shortcut, QStringLiteral("Space"));
        QCOMPARE(action.category, QStringLiteral("playback"));
        QCOMPARE(action.scope, QStringLiteral("global"));
        QVERIFY(action.modified);
    }
    QCOMPARE(state.shortcutFor(QStringLiteral("playPause")), QStringLiteral("Space"));
    state.resetShortcuts();
    QCOMPARE(kb(*state.keymap(), QStringLiteral("playPause")), QStringList{QStringLiteral("Space")});
}

void EditorStateTest::keymapRefusesAChordTakenInTheSameScope()
{
    KeymapSandbox sandbox;
    drift::Keymap keymap;
    QCOMPARE(keymap.addBinding(QStringLiteral("undo"), QStringLiteral("Ctrl+S")), QStringLiteral("Save project"));
    QCOMPARE(kb(keymap, QStringLiteral("undo")), QStringList{QStringLiteral("Ctrl+Z")});
    QCOMPARE(keymap.setBindings(QStringLiteral("undo"), {QStringLiteral("F9"), QStringLiteral("Ctrl+S")}),
             QStringLiteral("Save project"));
    QCOMPARE(kb(keymap, QStringLiteral("undo")), QStringList{QStringLiteral("Ctrl+Z")});
    QVERIFY(!keymap.isModified(QStringLiteral("undo")));

    // Taking it back from its owner first makes it free.
    keymap.removeBinding(QStringLiteral("save"), QStringLiteral("Ctrl+S"));
    QVERIFY(keymap.addBinding(QStringLiteral("undo"), QStringLiteral("Ctrl+S")).isEmpty());
    QCOMPARE(keymap.actionFor(QStringLiteral("global"), QStringLiteral("Ctrl+S")), QStringLiteral("undo"));

    // A chord is stored once, whatever spelling it arrived in.
    QVERIFY(keymap.addBinding(QStringLiteral("save"), QStringLiteral("ctrl+shift+f9")).isEmpty());
    QCOMPARE(kb(keymap, QStringLiteral("save")), QStringList{QStringLiteral("Ctrl+Shift+F9")});
    QCOMPARE(keymap.addBinding(QStringLiteral("undo"), QStringLiteral("ctrl+shift+f9")), QStringLiteral("Save project"));
}

void EditorStateTest::keymapClearedShortcutSurvivesARestart()
{
    KeymapSandbox sandbox;
    {
        drift::Keymap keymap;
        QVERIFY(keymap.setBindings(QStringLiteral("delete"), {}).isEmpty());
        QVERIFY(kb(keymap, QStringLiteral("delete")).isEmpty());
        QVERIFY(keymap.setBindings(QStringLiteral("selectAll"), {QStringLiteral("Ctrl+;"), QStringLiteral("Ctrl+|")}).isEmpty());
    }
    {
        drift::Keymap keymap;
        QVERIFY(kb(keymap, QStringLiteral("delete")).isEmpty());
        QVERIFY(keymap.isModified(QStringLiteral("delete")));
        QVERIFY(keymap.actionFor(QStringLiteral("global"), QStringLiteral("Delete")).isEmpty());
        QCOMPARE(kb(keymap, QStringLiteral("selectAll")),
                 (QStringList{QStringLiteral("Ctrl+;"), QStringLiteral("Ctrl+|")}));
        keymap.resetAction(QStringLiteral("delete"));
    }
    {
        drift::Keymap keymap;
        QCOMPARE(kb(keymap, QStringLiteral("delete")), QStringList{QStringLiteral("Delete")});
        keymap.resetAll();
    }
    {
        drift::Keymap keymap;
        QVERIFY(!keymap.hasOverrides());
        QCOMPARE(kb(keymap, QStringLiteral("selectAll")), QStringList{QStringLiteral("Ctrl+A")});
    }

    // Through AppController: setShortcut("") is the old "clear" call.
    {
        AssetLibrary library;
        AppController state(&library);
        QVERIFY(state.setShortcut(QStringLiteral("toggleGuides"), QString()).isEmpty());
    }
    {
        AssetLibrary library;
        AppController state(&library);
        QVERIFY(state.shortcutFor(QStringLiteral("toggleGuides")).isEmpty());
    }
}

void EditorStateTest::keymapMigratesTheLegacyShortcutsGroup()
{
    KeymapSandbox sandbox;
    {
        QSettings settings;
        settings.beginGroup(QStringLiteral("shortcuts"));
        settings.setValue(QStringLiteral("delete"), QStringLiteral("Ctrl+Backspace"));
        settings.setValue(QStringLiteral("playPause"), QStringLiteral("Space"));
        settings.setValue(QStringLiteral("stepBack"), QStringLiteral("Shift+Left"));
        settings.setValue(QStringLiteral("save"), QString());
        settings.setValue(QStringLiteral("nudgeLeft"), QStringLiteral("Left"));
        settings.setValue(QStringLiteral("noSuchAction"), QStringLiteral("F9"));
        settings.endGroup();
    }
    drift::Keymap keymap;
    QCOMPARE(kb(keymap, QStringLiteral("delete")), QStringList{QStringLiteral("Ctrl+Backspace")});
    QVERIFY(keymap.isModified(QStringLiteral("delete")));
    QVERIFY(!keymap.isModified(QStringLiteral("playPause")));
    // v0 default: not a choice, so the new layout arrives.
    QVERIFY(!keymap.isModified(QStringLiteral("stepBack")));
    QCOMPARE(kb(keymap, QStringLiteral("stepBack")), QStringList{});
    QCOMPARE(kb(keymap, QStringLiteral("jumpBack")), QStringList{QStringLiteral("Shift+Left")});
    // An empty stored value meant "default".
    QCOMPARE(kb(keymap, QStringLiteral("save")), QStringList{QStringLiteral("Ctrl+S")});
    // The stored binding keeps the chord; the default that would have duplicated it loses it.
    QCOMPARE(kb(keymap, QStringLiteral("nudgeLeft")), QStringList{QStringLiteral("Left")});

    QSettings settings;
    QVERIFY(!settings.childGroups().contains(QStringLiteral("shortcuts")));
    QCOMPARE(settings.value(QStringLiteral("keymap/schemaVersion")).toInt(), 1);
}

void EditorStateTest::keymapCapturesPunctuationKeypadAndFunctionKeys()
{
    using drift::Keymap;
    const auto chord = [](int key, Qt::KeyboardModifiers mods, const QString &text = QString()) {
        return Keymap::chordFromKey(key, int(mods), 0, text, false);
    };
    QCOMPARE(chord(Qt::Key_Comma, Qt::ControlModifier), QStringLiteral("Ctrl+,"));
    QCOMPARE(chord(Qt::Key_Period, Qt::NoModifier), QStringLiteral("."));
    QCOMPARE(chord(Qt::Key_BracketLeft, Qt::NoModifier), QStringLiteral("["));
    QCOMPARE(chord(Qt::Key_Backslash, Qt::ControlModifier), QStringLiteral("Ctrl+\\"));
    QCOMPARE(chord(Qt::Key_QuoteLeft, Qt::AltModifier), QStringLiteral("Alt+`"));
    QCOMPARE(chord(Qt::Key_Semicolon, Qt::NoModifier), QStringLiteral(";"));
    QCOMPARE(chord(Qt::Key_Apostrophe, Qt::NoModifier), QStringLiteral("'"));
    QCOMPARE(chord(Qt::Key_Slash, Qt::NoModifier), QStringLiteral("/"));
    // Shifted symbols are stored without Shift, as Qt matches them.
    QCOMPARE(chord(Qt::Key_Less, Qt::ShiftModifier), QStringLiteral("<"));
    QCOMPARE(chord(Qt::Key_Question, Qt::ShiftModifier), QStringLiteral("?"));
    QCOMPARE(chord(Qt::Key_BraceLeft, Qt::ControlModifier | Qt::ShiftModifier), QStringLiteral("Ctrl+{"));
    QCOMPARE(chord(Qt::Key_Plus, Qt::ControlModifier | Qt::ShiftModifier), QStringLiteral("Ctrl++"));
    QCOMPARE(chord(Qt::Key_Underscore, Qt::ShiftModifier), QStringLiteral("_"));
    QCOMPARE(chord(Qt::Key_S, Qt::ShiftModifier), QStringLiteral("Shift+S"));
    QCOMPARE(chord(Qt::Key_5, Qt::KeypadModifier), QStringLiteral("Num+5"));
    QCOMPARE(chord(Qt::Key_Plus, Qt::KeypadModifier), QStringLiteral("Num++"));
    QCOMPARE(chord(Qt::Key_Enter, Qt::KeypadModifier), QStringLiteral("Num+Enter"));
    QCOMPARE(chord(Qt::Key_F1, Qt::NoModifier), QStringLiteral("F1"));
    QCOMPARE(chord(Qt::Key_F13, Qt::ControlModifier | Qt::ShiftModifier), QStringLiteral("Ctrl+Shift+F13"));
    QCOMPARE(chord(Qt::Key_F24, Qt::NoModifier), QStringLiteral("F24"));
    QCOMPARE(chord(Qt::Key_Insert, Qt::NoModifier), QStringLiteral("Insert"));
    QCOMPARE(chord(Qt::Key_Left, Qt::ControlModifier | Qt::MetaModifier), QStringLiteral("Meta+Ctrl+Left"));
    QVERIFY(chord(Qt::Key_Shift, Qt::ShiftModifier).isEmpty());
    QVERIFY(chord(Qt::Key_Control, Qt::ControlModifier).isEmpty());
    QVERIFY(chord(Qt::Key_unknown, Qt::NoModifier).isEmpty());
    QCOMPARE(chord(Qt::Key_unknown, Qt::NoModifier, QStringLiteral("q")), QStringLiteral("Q"));

    {
        drift::Keymap recorder;
        QObject target;
        QKeyEvent press(QEvent::KeyPress, 0xdf, Qt::AltModifier, 1, 0, 0, QStringLiteral("ß"));
        QCoreApplication::sendEvent(&target, &press);
        QCOMPARE(recorder.nativeKeyFor(0xdf, 99), 0);
        QCOMPARE(recorder.nativeKeyFor(Qt::Key_A, 99), 99);
    }

    // macOS: Option composes characters, so the virtual key code names the key.
    QVERIFY(Keymap::chordFromKey(0xdf, int(Qt::AltModifier), 1, QStringLiteral("ß"), false).isEmpty());
    QCOMPARE(Keymap::chordFromKey(0xdf, int(Qt::AltModifier), 1, QStringLiteral("ß"), true), QStringLiteral("Alt+S"));
    QCOMPARE(Keymap::chordFromKey(0xdf, int(Qt::AltModifier | Qt::ShiftModifier), 0, QString(), true), QStringLiteral("Alt+Shift+A"));
    QCOMPARE(Keymap::chordFromKey(0xa1, int(Qt::AltModifier), 18, QStringLiteral("¡"), true), QStringLiteral("Alt+1"));
    QCOMPARE(Keymap::chordFromKey(0xdf, int(Qt::AltModifier), 27, QString(), true), QStringLiteral("Alt+-"));

    // Every chord that can be produced must read back unchanged, or the Shortcut item built
    // from it would not match the key it was captured from.
    const QList<Qt::KeyboardModifiers> modifierSets = {
        Qt::NoModifier, Qt::ControlModifier, Qt::AltModifier, Qt::ShiftModifier, Qt::MetaModifier,
        Qt::KeypadModifier, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier,
        Qt::ControlModifier | Qt::MetaModifier | Qt::KeypadModifier, Qt::AltModifier | Qt::ShiftModifier | Qt::KeypadModifier,
    };
    QList<int> keys;
    for (int key = Qt::Key_Space; key <= 0x7e; ++key)
        keys << key;
    for (int key = Qt::Key_F1; key <= Qt::Key_F35; ++key)
        keys << key;
    keys << Qt::Key_Escape << Qt::Key_Tab << Qt::Key_Backtab << Qt::Key_Backspace << Qt::Key_Return
         << Qt::Key_Enter << Qt::Key_Insert << Qt::Key_Delete << Qt::Key_Pause << Qt::Key_Print << Qt::Key_Home
         << Qt::Key_End << Qt::Key_Left << Qt::Key_Up << Qt::Key_Right << Qt::Key_Down << Qt::Key_PageUp
         << Qt::Key_PageDown << Qt::Key_Menu;
    int produced = 0;
    for (const int key : std::as_const(keys)) {
        for (const Qt::KeyboardModifiers mods : modifierSets) {
            const QString c = chord(key, mods);
            if (c.isEmpty())
                continue;
            ++produced;
            const QKeySequence parsed = QKeySequence::fromString(c, QKeySequence::PortableText);
            QVERIFY2(parsed.count() == 1 && parsed[0].key() != Qt::Key_unknown && parsed[0].key() != 0,
                     qPrintable(QStringLiteral("%1 (key 0x%2)").arg(c).arg(key, 0, 16)));
            QCOMPARE(QKeySequence::fromString(parsed.toString(QKeySequence::PortableText), QKeySequence::PortableText), parsed);
            QCOMPARE(Keymap::normalizeChord(c), c);
        }
    }
    QVERIFY(produced > 500);
}

void EditorStateTest::keymapDisplayTextParsesPlusAsAKey()
{
    using drift::Keymap;
    QCOMPARE(Keymap::displayText(QStringLiteral("Ctrl++"), false), QStringLiteral("Ctrl++"));
    QCOMPARE(Keymap::displayText(QStringLiteral("Ctrl++"), true), QStringLiteral("⌘+"));
    QCOMPARE(Keymap::displayText(QStringLiteral("+"), true), QStringLiteral("+"));
    QCOMPARE(Keymap::displayText(QStringLiteral("Ctrl+Shift++"), true), QStringLiteral("⇧⌘+"));
    QCOMPARE(Keymap::displayText(QStringLiteral("Ctrl+Alt+Shift+Left"), true), QStringLiteral("⌥⇧⌘←"));
    QCOMPARE(Keymap::displayText(QStringLiteral("Meta+Ctrl+Backspace"), true), QStringLiteral("⌃⌘⌫"));
    QCOMPARE(Keymap::displayText(QStringLiteral("Num+5"), true), QStringLiteral("Num 5"));
    QCOMPARE(Keymap::displayText(QStringLiteral("Ctrl+="), true), QStringLiteral("⌘="));
    QCOMPARE(Keymap::displayText(QString(), true), QString());

    QStringList modifiers;
    QString key;
    drift::keymap::splitChord(QStringLiteral("Ctrl+Shift++"), &modifiers, &key);
    QCOMPARE(modifiers, (QStringList{QStringLiteral("Ctrl"), QStringLiteral("Shift")}));
    QCOMPARE(key, QStringLiteral("+"));
    drift::keymap::splitChord(QStringLiteral("Ctrl+-"), &modifiers, &key);
    QCOMPARE(key, QStringLiteral("-"));
}

void EditorStateTest::keymapTranslatesMetaOffMacAndFallsBackToDrift()
{
    using namespace drift::keymap;
    QCOMPARE(translateForPlatform(QStringLiteral("Meta+K"), false), QStringLiteral("Ctrl+Alt+K"));
    QCOMPARE(translateForPlatform(QStringLiteral("Meta+Shift+K"), false), QStringLiteral("Ctrl+Alt+Shift+K"));
    QCOMPARE(translateForPlatform(QStringLiteral("Ctrl+Meta+K"), false), QStringLiteral("Ctrl+Alt+K"));
    QCOMPARE(translateForPlatform(QStringLiteral("Meta++"), false), QStringLiteral("Ctrl+Alt++"));
    QCOMPARE(translateForPlatform(QStringLiteral("Ctrl+K"), false), QStringLiteral("Ctrl+K"));
    QCOMPARE(translateForPlatform(QStringLiteral("Meta+K"), true), QStringLiteral("Meta+K"));
    QCOMPARE(QKeySequence::fromString(translateForPlatform(QStringLiteral("Meta+Shift+Right"), false),
                                      QKeySequence::PortableText).toString(QKeySequence::PortableText),
             QStringLiteral("Ctrl+Alt+Shift+Right"));

    // A preset's missing actions are unbound, except panel-scoped ones, which take Drift's.
    const Preset *drift = findPreset(QLatin1String(kDefaultPresetId));
    QVERIFY(drift);
    const Preset sparse{QStringLiteral("sparse"), "Sparse", {{QStringLiteral("save"), {QStringLiteral("F9")}}}};
    QCOMPARE(presetChords(sparse, QStringLiteral("save"), QStringLiteral("global")), QStringList{QStringLiteral("F9")});
    QVERIFY(presetChords(sparse, QStringLiteral("undo"), QStringLiteral("global")).isEmpty());
    QCOMPARE(presetChords(sparse, QStringLiteral("undo"), QStringLiteral("keyframes")),
             presetChords(*drift, QStringLiteral("undo"), QStringLiteral("global")));
    const Preset cleared{QStringLiteral("cleared"), "Cleared", {{QStringLiteral("undo"), {}}}};
    QVERIFY(presetChords(cleared, QStringLiteral("undo"), QStringLiteral("keyframes")).isEmpty());
    QCOMPARE(drift->chords.value(QStringLiteral("saveAs")), QStringList{QStringLiteral("Ctrl+Alt+S")});
    QVERIFY(drift->chords.size() >= 90);
    for (const ActionDef &action : actions())
        QVERIFY2(drift->chords.contains(QLatin1String(action.id)), action.id);
}

void EditorStateTest::keymapPresetSwitchKeepsOrDiscardsOverrides()
{
    KeymapSandbox sandbox;
    {
        drift::Keymap keymap;
        QCOMPARE(keymap.presetId(), QStringLiteral("drift"));
        QVERIFY(keymap.addBinding(QStringLiteral("playPause"), QStringLiteral("F9")).isEmpty());
        keymap.setPreset(QStringLiteral("nonexistent"), true);
        QCOMPARE(keymap.presetId(), QStringLiteral("drift"));
        keymap.setPreset(QStringLiteral("drift"), true);
        QVERIFY(keymap.isModified(QStringLiteral("playPause")));
        keymap.setPreset(QStringLiteral("drift"), false);
        QVERIFY(!keymap.hasOverrides());
        QCOMPARE(kb(keymap, QStringLiteral("playPause")), QStringList{QStringLiteral("Space")});
    }
    QVERIFY(drift::Keymap().presets().size() >= 1);
}

void EditorStateTest::keymapPresetSwitchResolvesConflictsInFavourOfOverrides()
{
    KeymapSandbox sandbox;
    {
        drift::Keymap keymap;
        QVERIFY(keymap.addBinding(QStringLiteral("zoomToFit"), QStringLiteral("D")).isEmpty());
        QVERIFY(keymap.setBindings(QStringLiteral("playPause"), {QStringLiteral("F9")}).isEmpty());
        keymap.setPreset(QStringLiteral("premiere"), true);
        QCOMPARE(keymap.presetId(), QStringLiteral("premiere"));
        QVERIFY(keymap.hasOverrides());
        // Premiere gives D to selectClipAtPlayhead; the user's binding keeps it and the preset's
        // loses it in memory only.
        QCOMPARE(keymap.actionFor(QStringLiteral("global"), QStringLiteral("D")), QStringLiteral("zoomToFit"));
        QVERIFY(kb(keymap, QStringLiteral("selectClipAtPlayhead")).isEmpty());
        QVERIFY(!keymap.isModified(QStringLiteral("selectClipAtPlayhead")));
        QCOMPARE(kb(keymap, QStringLiteral("playPause")), QStringList{QStringLiteral("F9")});
        QCOMPARE(kb(keymap, QStringLiteral("split")), QStringList{QStringLiteral("Ctrl+K")});
    }
    {
        drift::Keymap keymap;
        QCOMPARE(keymap.presetId(), QStringLiteral("premiere"));
        QCOMPARE(keymap.actionFor(QStringLiteral("global"), QStringLiteral("D")), QStringLiteral("zoomToFit"));
        keymap.setPreset(QStringLiteral("premiere"), false);
        QVERIFY(!keymap.hasOverrides());
        QCOMPARE(keymap.actionFor(QStringLiteral("global"), QStringLiteral("D")), QStringLiteral("selectClipAtPlayhead"));
        QCOMPARE(kb(keymap, QStringLiteral("zoomToFit")), QStringList{QStringLiteral("\\")});
        QCOMPARE(kb(keymap, QStringLiteral("playPause")), QStringList{QStringLiteral("Space")});
    }
}

void EditorStateTest::keymapScopesShareChordsButNotWithinOneScope()
{
    KeymapSandbox sandbox;
    drift::Keymap keymap;

    // A global action and a panel action may share a chord: F is the masking lasso and also the
    // keyframes panel's fit key, Home is both goToStart and the keyframes and 3D view fit.
    QCOMPARE(keymap.actionFor(QStringLiteral("masking"), QStringLiteral("F")), QStringLiteral("masking.lassoTool"));
    QCOMPARE(keymap.actionFor(QStringLiteral("keyframes"), QStringLiteral("F")), QStringLiteral("keyframes.fitSelection"));
    QCOMPARE(keymap.actionFor(QStringLiteral("global"), QStringLiteral("Home")), QStringLiteral("goToStart"));
    QCOMPARE(keymap.actionFor(QStringLiteral("keyframes"), QStringLiteral("Home")), QStringLiteral("keyframes.fitAll"));
    QCOMPARE(keymap.actionFor(QStringLiteral("viewport3d"), QStringLiteral("Home")), QStringLiteral("viewport3d.frameAll"));
    QVERIFY(keymap.actionFor(QStringLiteral("global"), QStringLiteral("F")).isEmpty());
    QCOMPARE(keymap.actionFor(QStringLiteral("masking"), QStringLiteral("V")), QStringLiteral("masking.selectTool"));
    QCOMPARE(keymap.actionFor(QStringLiteral("global"), QStringLiteral("V")), QStringLiteral("selectTool"));

    QVERIFY(keymap.addBinding(QStringLiteral("masking.rectTool"), QStringLiteral("Ctrl+S")).isEmpty());
    QVERIFY(keymap.addBinding(QStringLiteral("viewport3d.frameAll"), QStringLiteral("Ctrl+S")).isEmpty());
    QCOMPARE(keymap.actionFor(QStringLiteral("global"), QStringLiteral("Ctrl+S")), QStringLiteral("save"));
    QCOMPARE(keymap.actionFor(QStringLiteral("masking"), QStringLiteral("Ctrl+S")), QStringLiteral("masking.rectTool"));
    QCOMPARE(keymap.actionFor(QStringLiteral("viewport3d"), QStringLiteral("Ctrl+S")), QStringLiteral("viewport3d.frameAll"));

    // Inside one scope the chord has a single owner and the refusal names it.
    QCOMPARE(keymap.addBinding(QStringLiteral("masking.ellipseTool"), QStringLiteral("R")), QStringLiteral("Rectangle mask tool"));
    QCOMPARE(kb(keymap, QStringLiteral("masking.ellipseTool")), QStringList{QStringLiteral("E")});
    QCOMPARE(keymap.addBinding(QStringLiteral("keyframes.addKey"), QStringLiteral("F")), keymap.labelFor(QStringLiteral("keyframes.fitSelection")));
    QCOMPARE(keymap.setBindings(QStringLiteral("viewport3d.gizmoScale"), {QStringLiteral("F9"), QStringLiteral("T")}),
             keymap.labelFor(QStringLiteral("viewport3d.gizmoMove")));
    QCOMPARE(kb(keymap, QStringLiteral("viewport3d.gizmoScale")), QStringList{QStringLiteral("E")});

    // Window-local scopes stay out of the app-wide shortcut list, panel scopes are in it.
    QVERIFY(keymap.chords().contains(QStringLiteral("K")));
    QVERIFY(keymap.chords().contains(QStringLiteral("Num+5")));
    QVERIFY(keymap.chords().contains(QStringLiteral("Num+1")));
    QVERIFY(!keymap.chords().contains(QStringLiteral("D")));
    QVERIFY(!keymap.chords().contains(QStringLiteral("Backspace")));
    QVERIFY(!keymap.chordsFor(QStringLiteral("fly3d")).isEmpty());
}

void EditorStateTest::keymapCatalogIsConsistent()
{
    using namespace drift::keymap;
    QSet<QString> ids;
    for (const ActionDef &action : actions()) {
        const QString id = QLatin1String(action.id);
        QVERIFY2(!ids.contains(id), qPrintable(id));
        ids.insert(id);
        const CategoryDef *category = findCategory(QLatin1String(action.category));
        QVERIFY2(category, qPrintable(id));
        const QString scope = scopeOf(action);
        if (scope == QLatin1String(kGlobalScope)) {
            QVERIFY2(!id.contains(QLatin1Char('.')) || id.startsWith(QLatin1String("workspace.")), qPrintable(id));
        } else {
            QVERIFY2(id.startsWith(scope + QLatin1Char('.')), qPrintable(id));
            QVERIFY2(!id.mid(scope.size() + 1).contains(QLatin1Char('.')), qPrintable(id));
        }
        QVERIFY2(!QString(QLatin1String(action.label)).contains(QLatin1String(" / ")), qPrintable(id));
    }
    QSet<QString> categoryIds;
    for (const CategoryDef &category : categories())
    {
        QVERIFY2(!categoryIds.contains(QLatin1String(category.id)), category.id);
        categoryIds.insert(QLatin1String(category.id));
    }

    // The Drift preset binds no chord twice within a scope. A preset table is complete, so a chord
    // that is missing or doubled here would silently lose an action at load time.
    const Preset *drift = findPreset(QLatin1String(kDefaultPresetId));
    QVERIFY(drift);
    QHash<QString, QHash<QString, QString>> seen;
    for (const ActionDef &action : actions()) {
        const QString id = QLatin1String(action.id);
        const QString scope = scopeOf(action);
        for (const QString &chord : drift->chords.value(id)) {
            QCOMPARE(drift::Keymap::normalizeChord(chord), chord);
            QVERIFY2(!seen[scope].contains(chord),
                     qPrintable(QStringLiteral("%1 and %2 both bind %3").arg(seen[scope].value(chord), id, chord)));
            seen[scope].insert(chord, id);
        }
    }

    // Everything the preset binds is in the catalog.
    for (auto it = drift->chords.cbegin(); it != drift->chords.cend(); ++it)
        QVERIFY2(ids.contains(it.key()), qPrintable(it.key()));

    // So the effective bindings equal the preset's, in every scope.
    KeymapSandbox sandbox;
    drift::Keymap keymap;
    for (const ActionDef &action : actions()) {
        const QString id = QLatin1String(action.id);
        QCOMPARE(kb(keymap, id), drift->chords.value(id));
    }
}

void EditorStateTest::keymapEveryPresetIsConsistent()
{
    using namespace drift::keymap;
    QCOMPARE(presets().size(), 7);
    const QStringList essentials = {QStringLiteral("undo"), QStringLiteral("redo"), QStringLiteral("save"),
                                    QStringLiteral("open"), QStringLiteral("newProject"), QStringLiteral("copy"),
                                    QStringLiteral("paste"), QStringLiteral("cut"), QStringLiteral("selectAll"),
                                    QStringLiteral("playPause"), QStringLiteral("delete")};
    QSet<QString> ids;
    QHash<QString, QString> scopes;
    for (const ActionDef &action : actions()) {
        ids.insert(QLatin1String(action.id));
        scopes.insert(QLatin1String(action.id), scopeOf(action));
    }
    for (const Preset &preset : presets()) {
        for (const bool mac : {true, false}) {
            const QString label = QStringLiteral("%1 mac=%2").arg(preset.id).arg(mac);
            QHash<QString, QHash<QString, QString>> seen;
            for (auto it = preset.chords.cbegin(); it != preset.chords.cend(); ++it) {
                QVERIFY2(ids.contains(it.key()), qPrintable(label + QLatin1Char(' ') + it.key()));
                for (const QString &raw : it.value()) {
                    const QString chord = translateForPlatform(raw, mac);
                    const QString where = QStringLiteral("%1 %2 %3").arg(label, it.key(), chord);
                    QCOMPARE(drift::Keymap::normalizeChord(raw), raw);
                    QCOMPARE(drift::Keymap::normalizeChord(chord), chord);
                    const QKeySequence parsed = QKeySequence::fromString(chord, QKeySequence::PortableText);
                    QVERIFY2(parsed.count() == 1, qPrintable(where));
                    QCOMPARE(QKeySequence::fromString(parsed.toString(QKeySequence::PortableText),
                                                      QKeySequence::PortableText), parsed);
                    const QString scope = scopes.value(it.key());
                    QVERIFY2(!seen[scope].contains(chord),
                             qPrintable(where + QStringLiteral(" already on ") + seen[scope].value(chord)));
                    seen[scope].insert(chord, it.key());
                }
            }
        }
        for (const QString &id : essentials)
            QVERIFY2(!preset.chords.value(id).isEmpty(), qPrintable(preset.id + QLatin1Char(' ') + id));
    }

    // The keymap built from each preset gives every listed chord to its action: nothing is dropped
    // by the in-memory conflict rule.
#ifdef Q_OS_MACOS
    constexpr bool hostMac = true;
#else
    constexpr bool hostMac = false;
#endif
    for (const Preset &preset : presets()) {
        KeymapSandbox sandbox;
        drift::Keymap keymap;
        keymap.setPreset(preset.id, false);
        for (auto it = preset.chords.cbegin(); it != preset.chords.cend(); ++it) {
            QStringList expected;
            for (const QString &raw : it.value())
                expected << translateForPlatform(raw, hostMac);
            QCOMPARE(kb(keymap, it.key()), expected);
        }
    }
}

void EditorStateTest::keymapCarriesBindingsOfSplitActionIds()
{
    KeymapSandbox sandbox;
    const auto seedOverrides = [](const QHash<QString, QStringList> &values) {
        QSettings settings;
        settings.remove(QStringLiteral("shortcuts"));
        settings.remove(QStringLiteral("keymap"));
        settings.setValue(QStringLiteral("keymap/schemaVersion"), 1);
        for (auto it = values.cbegin(); it != values.cend(); ++it)
            settings.setValue(QStringLiteral("keymap/overrides/") + it.key(), it.value());
        settings.sync();
    };

    // The old ids were one action doing a 3D gizmo job and a mask or tracker job at once, so a
    // rebinding lands on both.
    seedOverrides({{QStringLiteral("gizmoMove"), {QStringLiteral("F7")}},
                   {QStringLiteral("gizmoRotate"), {QStringLiteral("none")}},
                   {QStringLiteral("bladeTool"), {QStringLiteral("F8")}},
                   {QStringLiteral("maskingWandTool"), {QStringLiteral("F9")}},
                   {QStringLiteral("trackFrameForward"), {QStringLiteral("Ctrl+Alt+Right")}},
                   {QStringLiteral("masking.polygonTool"), {QStringLiteral("F10")}},
                   {QStringLiteral("maskingPolygonTool"), {QStringLiteral("F11")}}});
    {
        drift::Keymap keymap;
        QCOMPARE(kb(keymap, QStringLiteral("viewport3d.gizmoMove")), QStringList{QStringLiteral("F7")});
        QCOMPARE(kb(keymap, QStringLiteral("tracking.trackerTool")), QStringList{QStringLiteral("F7")});
        QVERIFY(kb(keymap, QStringLiteral("viewport3d.gizmoRotate")).isEmpty());
        QVERIFY(kb(keymap, QStringLiteral("masking.rectTool")).isEmpty());
        QVERIFY(keymap.isModified(QStringLiteral("masking.rectTool")));
        // bladeTool still exists, and the brush mask tool follows it.
        QCOMPARE(kb(keymap, QStringLiteral("bladeTool")), QStringList{QStringLiteral("F8")});
        QCOMPARE(kb(keymap, QStringLiteral("masking.brushTool")), QStringList{QStringLiteral("F8")});
        QCOMPARE(kb(keymap, QStringLiteral("masking.wandTool")), QStringList{QStringLiteral("F9")});
        QCOMPARE(kb(keymap, QStringLiteral("tracking.trackFrameForward")), QStringList{QStringLiteral("Ctrl+Alt+Right")});
        // A binding already stored under the new id wins over the carried one.
        QCOMPARE(kb(keymap, QStringLiteral("masking.polygonTool")), QStringList{QStringLiteral("F10")});
        QVERIFY(!keymap.actionFor(QStringLiteral("viewport3d"), QStringLiteral("F7")).isEmpty());
        // Untouched actions keep their defaults.
        QCOMPARE(kb(keymap, QStringLiteral("viewport3d.gizmoScale")), QStringList{QStringLiteral("E")});
    }
    // Persisted under the new ids; the removed ones are gone from the settings.
    {
        QSettings settings;
        QVERIFY(!settings.contains(QStringLiteral("keymap/overrides/gizmoMove")));
        QVERIFY(!settings.contains(QStringLiteral("keymap/overrides/maskingWandTool")));
        QCOMPARE(settings.value(QStringLiteral("keymap/overrides/tracking.trackerTool")).toStringList(),
                 QStringList{QStringLiteral("F7")});
        QCOMPARE(settings.value(QStringLiteral("keymap/overrides/masking.rectTool")).toStringList(),
                 QStringList{QStringLiteral("none")});
    }
    {
        drift::Keymap keymap;
        QCOMPARE(kb(keymap, QStringLiteral("masking.wandTool")), QStringList{QStringLiteral("F9")});
    }

    // The same through the legacy group.
    {
        QSettings settings;
        settings.remove(QStringLiteral("keymap"));
        settings.beginGroup(QStringLiteral("shortcuts"));
        settings.setValue(QStringLiteral("gizmoScale"), QStringLiteral("F6"));
        settings.setValue(QStringLiteral("maskingBrushSmaller"), QStringLiteral("["));
        settings.setValue(QStringLiteral("trackForward"), QStringLiteral("F5"));
        settings.endGroup();
        settings.sync();
    }
    {
        drift::Keymap keymap;
        QCOMPARE(kb(keymap, QStringLiteral("viewport3d.gizmoScale")), QStringList{QStringLiteral("F6")});
        QCOMPARE(kb(keymap, QStringLiteral("masking.ellipseTool")), QStringList{QStringLiteral("F6")});
        QCOMPARE(kb(keymap, QStringLiteral("tracking.trackForward")), QStringList{QStringLiteral("F5")});
        // Equal to the default, so not an override.
        QVERIFY(!keymap.isModified(QStringLiteral("masking.brushSmaller")));
    }
}

void EditorStateTest::splitLeftRightUndoRestoresTheDiscardedHalf()
{
    AssetLibrary library;
    AppController state(&library);
    state.addAdjustmentClip(0.0, 10.0);

    const drift::Clip original = state.project()->tracks().at(0).clips.at(0);

    state.splitClipLeftAt(0, 0, 4.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(4.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineDuration, drift::secondsToUs(6.0));

    // Regression: the undo snapshot used to alias the very clip it was meant to preserve.
    // Project's QLists are copy-on-write, and the Track&/Clip& references were taken before
    // the copy, so the split wrote straight through into `before` and undo did nothing.
    state.undo();
    {
        const drift::Clip &restored = state.project()->tracks().at(0).clips.at(0);
        QCOMPARE(restored.timelineStart, original.timelineStart);
        QCOMPARE(restored.timelineDuration, original.timelineDuration);
        QCOMPARE(restored.srcIn, original.srcIn);
        QCOMPARE(restored.srcOut, original.srcOut);
    }

    state.splitClipRightAt(0, 0, 4.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineDuration, drift::secondsToUs(4.0));

    state.undo();
    {
        const drift::Clip &restored = state.project()->tracks().at(0).clips.at(0);
        QCOMPARE(restored.timelineStart, original.timelineStart);
        QCOMPARE(restored.timelineDuration, original.timelineDuration);
        QCOMPARE(restored.srcIn, original.srcIn);
        QCOMPARE(restored.srcOut, original.srcOut);
    }
}

void EditorStateTest::deleteLeftRightActionsCutAtThePlayhead()
{
    AssetLibrary library;
    AppController state(&library);
    state.addAdjustmentClip(0.0, 10.0);
    state.addAdjustmentClip(10.0, 5.0);

    state.selectClip(0, 0);
    state.setRippleEnabled(false);
    state.setPlayheadSeconds(4.0);
    state.triggerAction(QStringLiteral("deleteLeft"));

    // Without ripple the surviving half stays where it sits and leaves a gap behind it.
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(4.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineDuration, drift::secondsToUs(6.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(10.0));

    state.undo();

    // With ripple on it slides back to where the discarded head began, dragging followers.
    // The dead splitSelectedClipLeft carried its own copy of the split and missed this.
    state.setRippleEnabled(true);
    state.setPlayheadSeconds(4.0);
    state.triggerAction(QStringLiteral("deleteLeft"));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(0.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineDuration, drift::secondsToUs(6.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(6.0));

    state.undo();

    // deleteRight keeps the head and pulls the follower up by what it dropped.
    state.setPlayheadSeconds(4.0);
    state.triggerAction(QStringLiteral("deleteRight"));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(0.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineDuration, drift::secondsToUs(4.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(4.0));
}

// Windows fills QScreen::refreshRate() from GetDeviceCaps(VREFRESH), which answers 0 or 1 for
// "the adapter's default mode". Taking 1 Hz at face value gives the preview a one-second
// presentation lead and a two-second backstop timer, which is worse than no rate at all: with
// none, requestFrameForPresentation aims at now and the timer runs at the frame interval.
void EditorStateTest::displayRefreshRateIgnoresDriverPlaceholders()
{
    AssetLibrary library;
    AppController state(&library);
    PlaybackEngine *playback = state.playback();

    QCOMPARE(playback->displayRefreshRate(), 0.0);

    playback->setDisplayRefreshRate(60.0);
    QCOMPARE(playback->displayRefreshRate(), 60.0);

    for (double placeholder : {0.0, 1.0, -1.0}) {
        playback->setDisplayRefreshRate(placeholder);
        QCOMPARE(playback->displayRefreshRate(), 0.0);
        playback->setDisplayRefreshRate(60.0);
    }

    // A real panel that is not 60: 48 Hz on battery, 240 on a gaming display.
    playback->setDisplayRefreshRate(47.95);
    QCOMPARE(playback->displayRefreshRate(), 47.95);
    playback->setDisplayRefreshRate(240.0);
    QCOMPARE(playback->displayRefreshRate(), 240.0);
}

void EditorStateTest::playbackRateStepsThroughTheOfferedRates()
{
    AssetLibrary library;
    AppController state(&library);
    PlaybackEngine *playback = state.playback();

    QCOMPARE(playback->playbackRate(), 1.0);

    for (double expected : {1.5, 2.0, 4.0}) {
        playback->stepPlaybackRate(1);
        QCOMPARE(playback->playbackRate(), expected);
    }
    // Clamps at the top: a held-down key must not wrap 4x round to the slowest rate.
    playback->stepPlaybackRate(1);
    QCOMPARE(playback->playbackRate(), 4.0);

    for (double expected : {2.0, 1.5, 1.0, 0.5, 0.25}) {
        playback->stepPlaybackRate(-1);
        QCOMPARE(playback->playbackRate(), expected);
    }
    playback->stepPlaybackRate(-1);
    QCOMPARE(playback->playbackRate(), 0.25);

    playback->stepPlaybackRate(0);
    QCOMPARE(playback->playbackRate(), 0.25);
}

void EditorStateTest::workAreaMarkClearAndUndo()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Pad"), 0.0);
    state.setClipDuration(0, 0, 10.0);

    QVERIFY(!state.workAreaActive());

    state.setPlayheadSeconds(2.0);
    state.markWorkAreaIn();
    QVERIFY(state.workAreaInSeconds() >= 0);
    QVERIFY(!state.workAreaActive());

    state.setPlayheadSeconds(6.0);
    state.markWorkAreaOut();
    QVERIFY(state.workAreaActive());
    QCOMPARE(state.workAreaInSeconds(), 2.0);
    QCOMPARE(state.workAreaOutSeconds(), 6.0);

    state.goToWorkAreaIn();
    QCOMPARE(state.playheadSeconds(), 2.0);
    state.goToWorkAreaOut();
    QCOMPARE(state.playheadSeconds(), 6.0);

    state.setLoopWorkAreaEnabled(true);
    QVERIFY(state.loopWorkAreaEnabled());

    state.clearWorkArea();
    QVERIFY(!state.workAreaActive());
    QVERIFY(state.undoAvailable());
    state.undo();
    QVERIFY(state.workAreaActive());
}

void EditorStateTest::setWorkAreaIsOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Pad"), 0.0);
    state.setClipDuration(0, 0, 10.0);

    state.setWorkArea(6.0, 2.0);
    QVERIFY(state.workAreaActive());
    QCOMPARE(state.workAreaInSeconds(), 2.0);
    QCOMPARE(state.workAreaOutSeconds(), 6.0);

    state.setWorkArea(3.0, 7.0);
    QCOMPARE(state.workAreaInSeconds(), 3.0);
    QCOMPARE(state.workAreaOutSeconds(), 7.0);
    state.undo();
    QCOMPARE(state.workAreaInSeconds(), 2.0);
    QCOMPARE(state.workAreaOutSeconds(), 6.0);
    state.undo();
    QVERIFY(!state.workAreaActive());

    state.redo();
    state.setWorkArea(4.0, 4.0);
    QCOMPARE(state.workAreaInSeconds(), 2.0);
    QCOMPARE(state.workAreaOutSeconds(), 6.0);
}

void EditorStateTest::playheadSnapsToWorkAreaWithoutSnappingToItself()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(true);
    state.addTextClip(QStringLiteral("Pad"), 0.0);
    state.setClipDuration(0, 0, 10.0);
    state.setWorkArea(4.0, 8.0);

    // A live scrub has already written the raw pointer time into the controller. Generic snapping
    // therefore sees the playhead itself at distance zero; playhead snapping must omit only that
    // moving target and still land on either work-area endpoint.
    state.setPlayheadSeconds(4.1);
    QCOMPARE(state.snapTime(4.1), 4.1);
    QCOMPARE(state.snapPlayheadTime(4.1), 4.0);
    state.setPlayheadSeconds(7.9);
    QCOMPARE(state.snapPlayheadTime(7.9), 8.0);
}

void EditorStateTest::bookmarkSnapTarget()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(true);
    state.addBookmark(2.0, QStringLiteral("Snap me"));
    // Within the 150ms snap window of the bookmark.
    QCOMPARE(state.snapTime(2.05), 2.0);
}

void EditorStateTest::renameClipAndAsset()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    QCOMPARE(state.clipAt(0, 0).name, QStringLiteral("Hello"));

    state.setClipName(0, 0, QStringLiteral("Intro title"));
    QCOMPARE(state.clipAt(0, 0).name, QStringLiteral("Intro title"));
    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(state.clipAt(0, 0).name, QStringLiteral("Hello"));

    // Asset rename is independent of clip names that were copied at add time.
    // Seed a bin row through the project table the library is bound to.
    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-1");
    asset.name = QStringLiteral("clip.mp4");
    asset.path = QStringLiteral("/tmp/clip.mp4");
    asset.kind = drift::MediaKind::Video;
    state.project()->assets().insert(asset.id, asset);
    state.project()->assetOrder().append(asset.id);
    library.syncToProject();
    QCOMPARE(library.count(), 1);

    QVERIFY(state.renameAsset(0, QStringLiteral("A-roll")));
    QCOMPARE(library.assetAt(0).name, QStringLiteral("A-roll"));
    // Existing timeline text clip is untouched.
    QCOMPARE(state.clipAt(0, 0).name, QStringLiteral("Hello"));
}

void EditorStateTest::createRenameAndDeleteBinFolder()
{
    AssetLibrary library;
    AppController state(&library);

    const QString id = state.bin()->createFolder(QStringLiteral("B-Roll"), QString());
    QVERIFY(!id.isEmpty());
    QCOMPARE(state.bin()->folderModel()->count(), 1);
    QCOMPARE(state.bin()->folderModel()->folderById(id).name,
             QStringLiteral("B-Roll"));

    QVERIFY(state.bin()->renameFolder(id, QStringLiteral("A-Roll")));
    QCOMPARE(state.bin()->folderModel()->folderById(id).name,
             QStringLiteral("A-Roll"));

    QVERIFY(state.bin()->deleteFolder(id));
    QCOMPARE(state.bin()->folderModel()->count(), 0);

    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(state.bin()->folderModel()->count(), 1);
    state.undo();
    QCOMPARE(state.bin()->folderModel()->folderById(id).name,
             QStringLiteral("B-Roll"));
    state.undo();
    QCOMPARE(state.bin()->folderModel()->count(), 0);
}

void EditorStateTest::undoingBinFolderRenameEmitsDataChanged()
{
    AssetLibrary library;
    AppController state(&library);

    const QString id = state.bin()->createFolder(QStringLiteral("B-Roll"), QString());
    QVERIFY(state.bin()->renameFolder(id, QStringLiteral("A-Roll")));

    // Consumers bound to BinFolderModel (the breadcrumb, folder tiles) rely on dataChanged to
    // notice a rename that undo/redo reverted behind their backs — the row's own value changing
    // isn't enough if nothing signals that it did.
    QSignalSpy dataChangedSpy(state.bin()->folderModel(), &QAbstractItemModel::dataChanged);
    state.undo();
    QVERIFY(dataChangedSpy.count() >= 1);
    const QModelIndex changedIndex = state.bin()->folderModel()->index(state.bin()->folderModel()->indexOfId(id));
    bool sawNameRole = false;
    for (const QList<QVariant> &args : dataChangedSpy) {
        const QModelIndex topLeft = args.at(0).toModelIndex();
        const QList<int> roles = args.at(2).value<QList<int>>();
        if (topLeft == changedIndex && roles.contains(int(BinFolderListModel::NameRole)))
            sawNameRole = true;
    }
    QVERIFY(sawNameRole);
    QCOMPARE(state.bin()->folderModel()->folderById(id).name,
             QStringLiteral("B-Roll"));
}

void EditorStateTest::importIntoDeletedFolderFallsBackToRoot()
{
    AssetLibrary library;
    AppController state(&library);

    const QString folderId = state.bin()->createFolder(QStringLiteral("Temp"), QString());
    library.setImportFolderId(folderId);
    // Mirrors a slow async import completing after its destination folder was deleted out from
    // under it — the captured id is stale by the time the placeholder row is created.
    QVERIFY(state.bin()->deleteFolder(folderId));

    QTemporaryFile file(QDir::tempPath() + QStringLiteral("/drift-import-XXXXXX.mp4"));
    QVERIFY(file.open());
    file.write("not a real media file");
    file.close();

    const QStringList ids = library.importLocalPaths({file.fileName()});
    QCOMPARE(ids.size(), 1);
    const int index = library.indexOfId(ids.first());
    QVERIFY(index >= 0);
    QCOMPARE(library.assetAt(index).folderId, QString());

    // The probe this kicked off runs on a QtConcurrent worker thread that captures `library` by
    // raw pointer. Qt's queued-connection context-object safety only protects the case where the
    // object is destroyed after the worker has already posted its result; it does nothing if the
    // worker is still running and dereferences that pointer after `library` goes out of scope at
    // the end of this function. Wait for the probe to actually finish first.
    QTRY_VERIFY_WITH_TIMEOUT(!library.isImportPending(ids.first()), 5000);
}

void EditorStateTest::importImageSequenceAsVideoAsset()
{
    AssetLibrary library;
    AppController state(&library);

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QList<QUrl> urls;
    for (int i = 1; i <= 5; ++i) {
        QImage image(16, 16, QImage::Format_RGB32);
        image.fill(Qt::black);
        const QString file = tempDir.path() + QStringLiteral("/f_") + QString::number(i).rightJustified(4, '0')
                             + QStringLiteral(".png");
        QVERIFY(image.save(file));
        urls.append(QUrl::fromLocalFile(file));
    }

    const QList<drift::ImageSequenceView> found = library.detectImageSequences(urls);
    QCOMPARE(found.size(), 1);
    const drift::ImageSequenceView &seq = found.first();
    QCOMPARE(seq.consumedUrls, urls);

    const QString path = library.imageSequenceImportPath(seq.pattern, seq.start, 10.0);
    QSignalSpy finished(&library, &AssetLibrary::importFinished);
    QVERIFY(library.importUrlsAsync({}, {path}));
    QVERIFY(finished.wait(5000));
    QCOMPARE(finished.first().at(0).toInt(), 1);
    QCOMPARE(library.count(), 1);

    const QString id = library.assetIdAt(0);
    QTRY_VERIFY_WITH_TIMEOUT(!library.isImportPending(id), 10000);
    QCOMPARE(library.count(), 1);
    const drift::AssetView asset = library.assetAt(0);
    QCOMPARE(asset.name, QStringLiteral("f_[0001-0005].png"));
    QCOMPARE(asset.kind, QStringLiteral("video"));
    QCOMPARE(asset.durationSeconds, 0.5);
}

void EditorStateTest::importUnreadableUrlReportsFailed()
{
    AssetLibrary library;
    AppController state(&library);

    // A dropped host path the sandbox cannot see used to land as a local URL, skip isFile(),
    // and toast "the format may be unsupported". Counting it as failed is what lets the UI
    // tell those two cases apart.
    QSignalSpy finished(&library, &AssetLibrary::importFinished);
    QVERIFY(library.importUrlsAsync(
        {QUrl::fromLocalFile(QStringLiteral("/no/such/drift-unreadable-import.mp4"))}));
    QVERIFY(finished.wait(5000));
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.first().at(0).toInt(), 0);
    QCOMPARE(finished.first().at(1).toInt(), 1);
    QCOMPARE(library.count(), 0);
}

void EditorStateTest::importFolderMirrorsDirectoryTree()
{
    AssetLibrary library;
    AppController state(&library);

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QDir root(tempDir.path());
    QVERIFY(root.mkpath(QStringLiteral("SubA/SubB")));
    QVERIFY(root.mkpath(QStringLiteral("EmptyDir")));

    // Real 1x1 images, not placeholder bytes: a file that fails to probe is dropped from the bin
    // again, and the folder assertions below need the rows to still be there.
    auto writeMedia = [](const QString &path) {
        QImage image(1, 1, QImage::Format_RGB32);
        image.fill(Qt::black);
        QVERIFY(image.save(path));
    };
    writeMedia(root.filePath(QStringLiteral("root.png")));
    writeMedia(root.filePath(QStringLiteral("SubA/a.png")));
    writeMedia(root.filePath(QStringLiteral("SubA/SubB/b.png")));
    // A non-media sidecar file must be left out of the import.
    QFile notes(root.filePath(QStringLiteral("SubA/notes.txt")));
    QVERIFY(notes.open(QIODevice::WriteOnly));
    notes.write("not a real media file");
    notes.close();

    QSignalSpy finished(state.bin(), &MediaBinController::folderImportFinished);
    QVERIFY(state.bin()->importFolder(QUrl::fromLocalFile(tempDir.path())));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    // root, SubA, SubB, EmptyDir.
    QCOMPARE(finished.first().at(0).toInt(), 4);
    QCOMPARE(finished.first().at(1).toInt(), 3);
    // notes.txt, and nothing else.
    QCOMPARE(finished.first().at(2).toInt(), 1);
    QVERIFY(!finished.first().at(3).toBool());
    QCOMPARE(library.count(), 3);
    QCOMPARE(state.bin()->folderModel()->count(), 4);

    const QString rootFolderId = [&] {
        for (int i = 0; i < state.bin()->folderModel()->count(); ++i) {
            const drift::BinFolder folder = state.bin()->folderModel()->folderAt(i);
            if (folder.name == root.dirName()
                && folder.parentId.isEmpty())
                return folder.id;
        }
        return QString();
    }();
    QVERIFY(!rootFolderId.isEmpty());

    auto folderNamed = [&](const QString &name, const QString &parentId) {
        for (int i = 0; i < state.bin()->folderModel()->count(); ++i) {
            const drift::BinFolder folder = state.bin()->folderModel()->folderAt(i);
            if (folder.name == name
                && folder.parentId == parentId)
                return folder.id;
        }
        return QString();
    };
    const QString subAId = folderNamed(QStringLiteral("SubA"), rootFolderId);
    QVERIFY(!subAId.isEmpty());
    const QString subBId = folderNamed(QStringLiteral("SubB"), subAId);
    QVERIFY(!subBId.isEmpty());
    QVERIFY(!folderNamed(QStringLiteral("EmptyDir"), rootFolderId).isEmpty());

    auto folderIdOfAsset = [&](const QString &fileName) {
        for (int i = 0; i < library.count(); ++i) {
            const drift::AssetView asset = library.assetAt(i);
            if (QFileInfo(asset.path).fileName() == fileName)
                return asset.folderId;
        }
        return QString(QStringLiteral("<not found>"));
    };
    QCOMPARE(folderIdOfAsset(QStringLiteral("root.png")), rootFolderId);
    QCOMPARE(folderIdOfAsset(QStringLiteral("a.png")), subAId);
    QCOMPARE(folderIdOfAsset(QStringLiteral("b.png")), subBId);

    // Import destination is left wherever the user was browsing (root), not inside the tree
    // this walk last populated.
    QCOMPARE(state.bin()->currentFolderId(), QString());

    // The probe this kicked off runs on a QtConcurrent worker thread that captures `library` by
    // raw pointer; wait for it to finish before the undo below tears the assets back down again.
    for (int i = 0; i < library.count(); ++i) {
        const QString id = library.assetIdAt(i);
        QTRY_VERIFY_WITH_TIMEOUT(!library.isImportPending(id), 5000);
    }

    // Marks the project dirty like any other bin folder mutation, or a close right after an
    // import silently drops the hierarchy with no prompt — but is not undoable: "undo" for a
    // folder import is deleting the folder by hand, the same as removing an imported asset.
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    QVERIFY(!state.undoAvailable());
}

void EditorStateTest::importFolderMovesAlreadyImportedMediaIntoMirroredFolder()
{
    AssetLibrary library;
    AppController state(&library);

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QDir root(tempDir.path());
    QVERIFY(root.mkpath(QStringLiteral("SubA")));

    const QString filePath = root.filePath(QStringLiteral("SubA/a.png"));
    QImage image(1, 1, QImage::Format_RGB32);
    image.fill(Qt::black);
    QVERIFY(image.save(filePath));

    // The file is already in the bin — imported individually, at the root — before the folder
    // import ever runs.
    const QStringList preexistingIds = library.importLocalPaths({filePath});
    QCOMPARE(preexistingIds.size(), 1);
    const QString assetId = preexistingIds.first();
    QCOMPARE(library.assetAt(library.indexOfId(assetId)).folderId,
             QString());

    QSignalSpy finished(state.bin(), &MediaBinController::folderImportFinished);
    QVERIFY(state.bin()->importFolder(QUrl::fromLocalFile(tempDir.path())));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    QCOMPARE(finished.first().at(1).toInt(), 1);
    QCOMPARE(library.count(), 1);

    // The mirrored SubA folder must actually contain the file, not sit empty while the count
    // above claims it was imported.
    QString subAId;
    for (int i = 0; i < state.bin()->folderModel()->count(); ++i) {
        const drift::BinFolder folder = state.bin()->folderModel()->folderAt(i);
        if (folder.name == QStringLiteral("SubA"))
            subAId = folder.id;
    }
    QVERIFY(!subAId.isEmpty());
    QCOMPARE(library.assetAt(library.indexOfId(assetId)).folderId,
             subAId);

    QTRY_VERIFY_WITH_TIMEOUT(!library.isImportPending(assetId), 5000);
}

void EditorStateTest::importFolderSkipsSymlinkCycles()
{
    AssetLibrary library;
    AppController state(&library);

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QDir root(tempDir.path());
    QVERIFY(root.mkpath(QStringLiteral("SubA")));

    // SubA/loop -> the temp dir itself, so recursing into it would walk back into root forever
    // without a visited-set guard.
    const QString linkPath = root.filePath(QStringLiteral("SubA/loop"));
    // QFile::link makes a .lnk shortcut on Windows, which the importer does not follow.
    std::error_code ec;
    std::filesystem::create_directory_symlink(std::filesystem::path(tempDir.path().toStdWString()),
                                              std::filesystem::path(linkPath.toStdWString()), ec);
    if (ec)
        QSKIP(qPrintable(QStringLiteral("Cannot create a directory symlink here: %1")
                             .arg(QString::fromStdString(ec.message()))));

    // Hangs (or stack-overflows) here if the visited-set guard regresses — there is no bound on
    // the recursion otherwise, since the symlink always resolves back to an already-mirrored
    // directory.
    QSignalSpy finished(state.bin(), &MediaBinController::folderImportFinished);
    QVERIFY(state.bin()->importFolder(QUrl::fromLocalFile(tempDir.path())));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    // root and SubA only — the cycle back through the symlink is skipped, not re-descended.
    QCOMPARE(finished.first().at(0).toInt(), 2);
}

void EditorStateTest::importFolderStopsAtFileLimit()
{
    AssetLibrary library;
    AppController state(&library);

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QDir root(tempDir.path());
    QVERIFY(root.mkpath(QStringLiteral("Deeper")));

    // Comfortably past the limit, and split across two directories so the walk has to stop
    // mid-tree rather than at a directory boundary.
    for (int i = 0; i < 400; ++i) {
        QFile file(root.filePath(QStringLiteral("root%1.mp4").arg(i)));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
    }
    for (int i = 0; i < 400; ++i) {
        QFile file(root.filePath(QStringLiteral("Deeper/deep%1.mp4").arg(i)));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
    }

    QSignalSpy finished(state.bin(), &MediaBinController::folderImportFinished);
    QVERIFY(state.bin()->importFolder(QUrl::fromLocalFile(tempDir.path())));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 30000);
    QVERIFY(finished.first().at(3).toBool());
    QCOMPARE(finished.first().at(1).toInt(), 500);
    // Everything in the tree is media, so stopping early must not be reported as skipping.
    QCOMPARE(finished.first().at(2).toInt(), 0);

    // The probes these kicked off run on worker threads that capture `library` by raw pointer, so
    // they have to finish before teardown. None of the placeholder files is real media, so every
    // one of them fails to probe and drops its row again — draining the bin is the wait.
    QTRY_COMPARE_WITH_TIMEOUT(library.count(), 0, 60000);
}

void EditorStateTest::moveAssetToFolderAndUndo()
{
    AssetLibrary library;
    AppController state(&library);

    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-1");
    asset.name = QStringLiteral("clip.mp4");
    asset.path = QStringLiteral("/tmp/clip.mp4");
    asset.kind = drift::MediaKind::Video;
    state.project()->assets().insert(asset.id, asset);
    state.project()->assetOrder().append(asset.id);
    library.syncToProject();
    QCOMPARE(library.count(), 1);

    const QString folderId = state.bin()->createFolder(QStringLiteral("B-Roll"), QString());
    QVERIFY(state.bin()->moveAssetToFolder(0, folderId));
    QCOMPARE(library.assetAt(0).folderId, folderId);

    state.undo();
    QCOMPARE(library.assetAt(0).folderId, QString());
}

void EditorStateTest::moveBinFolderReparentsAndUndo()
{
    AssetLibrary library;
    AppController state(&library);

    const QString interviewsId = state.bin()->createFolder(QStringLiteral("Interviews"), QString());
    const QString day1Id = state.bin()->createFolder(QStringLiteral("Day 1"), QString());
    const QString clipId = state.bin()->createFolder(QStringLiteral("Close-ups"), day1Id);

    // Reparent "Day 1" (and everything under it) into "Interviews".
    QVERIFY(state.bin()->moveFolder(day1Id, interviewsId));
    QCOMPARE(state.bin()->folderModel()->folderById(day1Id).parentId,
             interviewsId);
    // The child folder never had its own parentId touched — it moved along for free.
    QCOMPARE(state.bin()->folderModel()->folderById(clipId).parentId,
             day1Id);

    state.undo();
    QCOMPARE(state.bin()->folderModel()->folderById(day1Id).parentId,
             QString());
}

void EditorStateTest::moveBinFolderRefusesCycle()
{
    AssetLibrary library;
    AppController state(&library);

    const QString parentId = state.bin()->createFolder(QStringLiteral("Interviews"), QString());
    const QString childId = state.bin()->createFolder(QStringLiteral("Day 1"), parentId);
    const QString grandchildId = state.bin()->createFolder(QStringLiteral("Close-ups"), childId);

    // Into itself, and into its own descendant at any depth — either would disconnect the
    // whole branch from the root by making "Interviews" its own ancestor.
    QVERIFY(!state.bin()->moveFolder(parentId, parentId));
    QVERIFY(!state.bin()->moveFolder(parentId, childId));
    QVERIFY(!state.bin()->moveFolder(parentId, grandchildId));
    QCOMPARE(state.bin()->folderModel()->folderById(parentId).parentId,
             QString());

    // Already there is refused too — not a cycle, just not an actual move.
    QVERIFY(!state.bin()->moveFolder(childId, parentId));
}

void EditorStateTest::moveBinFolderRefusesNonexistentParent()
{
    AssetLibrary library;
    AppController state(&library);

    const QString folderId = state.bin()->createFolder(QStringLiteral("Interviews"), QString());

    // A stale or fabricated id (moveFolder is QML-invokable, so a caller could pass
    // anything) must not be assigned as-is — that would silently detach the folder and
    // everything under it from the root hierarchy instead of failing loudly.
    QVERIFY(!state.bin()->moveFolder(folderId, QStringLiteral("no-such-folder")));
    QCOMPARE(state.bin()->folderModel()->folderById(folderId).parentId,
             QString());
}

void EditorStateTest::deleteBinFolderMovesChildrenAndUndo()
{
    AssetLibrary library;
    AppController state(&library);

    const QString parentId = state.bin()->createFolder(QStringLiteral("Interviews"), QString());
    const QString childId = state.bin()->createFolder(QStringLiteral("Day 1"), parentId);

    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-1");
    asset.name = QStringLiteral("clip.mp4");
    asset.path = QStringLiteral("/tmp/clip.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.folderId = childId;
    state.project()->assets().insert(asset.id, asset);
    state.project()->assetOrder().append(asset.id);
    library.syncToProject();

    QVERIFY(state.bin()->deleteFolder(childId));
    QCOMPARE(state.bin()->folderModel()->count(), 1);
    QCOMPARE(library.assetAt(0).folderId, parentId);

    state.undo();
    QCOMPARE(state.bin()->folderModel()->count(), 2);
    QCOMPARE(library.assetAt(0).folderId, childId);
}

void EditorStateTest::removeAssetsIsOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);

    for (int i = 0; i < 3; ++i) {
        drift::MediaAsset asset;
        asset.id = QStringLiteral("asset-%1").arg(i);
        asset.name = QStringLiteral("clip-%1.mp4").arg(i);
        asset.path = QStringLiteral("/tmp/clip-%1.mp4").arg(i);
        asset.kind = drift::MediaKind::Video;
        state.project()->assets().insert(asset.id, asset);
        state.project()->assetOrder().append(asset.id);
    }
    library.syncToProject();
    QCOMPARE(library.count(), 3);

    // Removed out of position order deliberately — removeAssets must resolve each id fresh
    // rather than trusting indices captured before earlier removals shifted the rest down.
    const int removed = state.removeAssets({QStringLiteral("asset-2"), QStringLiteral("asset-0")});
    QCOMPARE(removed, 2);
    QCOMPARE(library.count(), 1);
    QCOMPARE(library.assetAt(0).id, QStringLiteral("asset-1"));

    // One undo step restores both, not one step per asset.
    state.undo();
    QCOMPARE(library.count(), 3);
}

void EditorStateTest::removeAssetsRefusesBatchWithInUseAsset()
{
    AssetLibrary library;
    AppController state(&library);
    drift::Project &project = *state.project();

    for (int i = 0; i < 3; ++i) {
        drift::MediaAsset asset;
        asset.id = QStringLiteral("asset-%1").arg(i);
        asset.name = QStringLiteral("clip-%1.mp4").arg(i);
        asset.path = QStringLiteral("/tmp/clip-%1.mp4").arg(i);
        asset.kind = drift::MediaKind::Video;
        project.assets().insert(asset.id, asset);
        project.assetOrder().append(asset.id);
    }

    // asset-1 is still referenced by a clip on the timeline.
    drift::Clip clip;
    clip.id = QStringLiteral("clip-0");
    clip.assetId = QStringLiteral("asset-1");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    drift::Track track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    track.clips.append(clip);
    project.tracks().append(track);
    library.syncToProject();
    QCOMPARE(library.count(), 3);

    // One in-use id anywhere in the batch must refuse the whole removal, not just skip
    // that one id — otherwise a caller that bypasses the QML confirmation flow's own
    // in-use check (AssetsPanel.qml's requestRemoveAsset) could orphan the clip above.
    const int removed = state.removeAssets(
        {QStringLiteral("asset-0"), QStringLiteral("asset-1"), QStringLiteral("asset-2")});
    QCOMPARE(removed, 0);
    QCOMPARE(library.count(), 3);
}

void EditorStateTest::removeAssetsAndClipsRemovesReferencesAndUndoesAtomically()
{
    AssetLibrary library;
    AppController state(&library);

    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-used");
    asset.name = QStringLiteral("used.mp4");
    asset.path = QStringLiteral("/tmp/used.mp4");
    asset.kind = drift::MediaKind::Video;

    state.project()->assets().insert(asset.id, asset);
    state.project()->assetOrder().append(asset.id);

    library.syncToProject();

    QCOMPARE(library.count(), 1);

    // Build the timeline through the controller's public editing path instead
    // of manually mutating Project tracks. This mirrors actual application use.
    state.addClipsFromAssets({asset.id});

    int initialReferences = 0;
    for (const drift::Track &track : state.project()->tracks()) {
        for (const drift::Clip &clip : track.clips) {
            if (clip.assetId == asset.id)
                ++initialReferences;
        }
    }
    QCOMPARE(initialReferences, 1);

    const int removed =
        state.removeAssetsAndClips({QStringLiteral("asset-used")});

    QCOMPARE(removed, 1);
    QCOMPARE(library.count(), 0);

    int remainingReferences = 0;
    for (const drift::Track &track : state.project()->tracks()) {
        for (const drift::Clip &clip : track.clips) {
            if (clip.assetId == QStringLiteral("asset-used"))
                ++remainingReferences;
        }
    }
    QCOMPARE(remainingReferences, 0);

    // The destructive removal itself must be exactly one undo operation.
    state.undo();

    QCOMPARE(library.count(), 1);

    int restoredReferences = 0;
    for (const drift::Track &track : state.project()->tracks()) {
        for (const drift::Clip &clip : track.clips) {
            if (clip.assetId == QStringLiteral("asset-used"))
                ++restoredReferences;
        }
    }

    QCOMPARE(restoredReferences, 1);
}


void EditorStateTest::moveAssetsToFolderIsOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);

    const QString folderId = state.bin()->createFolder(QStringLiteral("B-Roll"), QString());
    for (int i = 0; i < 2; ++i) {
        drift::MediaAsset asset;
        asset.id = QStringLiteral("asset-%1").arg(i);
        asset.name = QStringLiteral("clip-%1.mp4").arg(i);
        asset.path = QStringLiteral("/tmp/clip-%1.mp4").arg(i);
        asset.kind = drift::MediaKind::Video;
        state.project()->assets().insert(asset.id, asset);
        state.project()->assetOrder().append(asset.id);
    }
    library.syncToProject();

    const int moved = state.bin()->moveAssetsToFolder(
        {QStringLiteral("asset-0"), QStringLiteral("asset-1")}, folderId);
    QCOMPARE(moved, 2);
    QCOMPARE(library.assetAt(0).folderId, folderId);
    QCOMPARE(library.assetAt(1).folderId, folderId);

    state.undo();
    QCOMPARE(library.assetAt(0).folderId, QString());
    QCOMPARE(library.assetAt(1).folderId, QString());
}

void EditorStateTest::addClipsFromAssetsPlacesThemSequentially()
{
    AssetLibrary library;
    AppController state(&library);
    state.setPlayheadSeconds(0.0);

    drift::MediaAsset first;
    first.id = QStringLiteral("asset-0");
    first.name = QStringLiteral("first.mp4");
    first.path = QStringLiteral("/tmp/first.mp4");
    first.kind = drift::MediaKind::Video;
    first.durationUs = drift::secondsToUs(4.0);
    state.project()->assets().insert(first.id, first);
    state.project()->assetOrder().append(first.id);

    drift::MediaAsset second;
    second.id = QStringLiteral("asset-1");
    second.name = QStringLiteral("second.mp4");
    second.path = QStringLiteral("/tmp/second.mp4");
    second.kind = drift::MediaKind::Video;
    second.durationUs = drift::secondsToUs(2.0);
    state.project()->assets().insert(second.id, second);
    state.project()->assetOrder().append(second.id);
    library.syncToProject();

    state.addClipsFromAssets({QStringLiteral("asset-0"), QStringLiteral("asset-1")});

    // Both land on the same default video track, back to back in the order given — not both
    // sitting at the playhead on top of each other.
    int videoTrack = -1;
    for (int i = 0; i < state.project()->tracks().size(); ++i) {
        if (state.project()->tracks().at(i).clips.size() == 2) {
            videoTrack = i;
            break;
        }
    }
    QVERIFY(videoTrack >= 0);
    const drift::Track &track = state.project()->tracks().at(videoTrack);
    QCOMPARE(track.clips[0].assetId, QStringLiteral("asset-0"));
    QCOMPARE(track.clips[1].assetId, QStringLiteral("asset-1"));
    QCOMPARE(track.clips[0].timelineStart, drift::TimeUs(0));
    QCOMPARE(track.clips[1].timelineStart, track.clips[0].timelineEnd());

    // One undo step removes both clips added by the batch.
    state.undo();
    bool anyClipsLeft = false;
    for (const drift::Track &t : state.project()->tracks()) {
        if (!t.clips.isEmpty())
            anyClipsLeft = true;
    }
    QVERIFY(!anyClipsLeft);
}

void EditorStateTest::moveTrackReordersAndRemapsSelection()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Top"), 0.0);
    // addTextClip prepends a text track above the default video track.
    QCOMPARE(state.tracks().size(), 2);
    QCOMPARE(state.tracks().at(0).type,
             QStringLiteral("text"));
    QCOMPARE(state.tracks().at(1).type,
             QStringLiteral("video"));
    QCOMPARE(state.selectedTrack(), 0);

    state.moveTrack(0, 1);
    QCOMPARE(state.tracks().at(0).type,
             QStringLiteral("video"));
    QCOMPARE(state.tracks().at(1).type,
             QStringLiteral("text"));
    QCOMPARE(state.selectedTrack(), 1);

    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(state.tracks().at(0).type,
             QStringLiteral("text"));
    QCOMPARE(state.tracks().at(1).type,
             QStringLiteral("video"));
}

void EditorStateTest::addTrackInsertsEmptyTrackByType()
{
    AssetLibrary library;
    AppController state(&library);
    QCOMPARE(state.tracks().size(), 1);

    state.addTrack(QStringLiteral("audio"));
    QCOMPARE(state.tracks().size(), 2);
    QCOMPARE(state.tracks().at(0).type,
             QStringLiteral("audio"));
    QCOMPARE(state.tracks().at(0).clips.size(), 0);

    state.addTrack(QStringLiteral("video"));
    QCOMPARE(state.tracks().size(), 3);
    QCOMPARE(state.tracks().at(0).type,
             QStringLiteral("video"));
    QCOMPARE(state.tracks().at(1).type,
             QStringLiteral("audio"));

    state.addTrack(QStringLiteral("not-a-type"));
    QCOMPARE(state.tracks().size(), 3);

    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(state.tracks().size(), 2);
}

void EditorStateTest::renameTrackAndUndo()
{
    AssetLibrary library;
    AppController state(&library);
    QCOMPARE(state.tracks().size(), 1);

    // No custom name yet.
    QCOMPARE(state.tracks().at(0).name, QString());

    QVERIFY(state.renameTrack(0, QStringLiteral("Dialogue")));
    QCOMPARE(state.tracks().at(0).name,
             QStringLiteral("Dialogue"));

    const auto reloadedParsed = drift::Project::fromJson(state.project()->toJson());
    QVERIFY2(reloadedParsed.has_value(), reloadedParsed ? "" : qPrintable(reloadedParsed.error()));
    const drift::Project reloaded = *reloadedParsed;
    QCOMPARE(reloaded.tracks().at(0).name, QStringLiteral("Dialogue"));

    // Unchanged and out-of-range are both refused, not pushed as no-op undo steps.
    QVERIFY(!state.renameTrack(0, QStringLiteral("Dialogue")));
    QVERIFY(!state.renameTrack(5, QStringLiteral("Nope")));

    // Empty clears the custom name back to the type+position fallback, rather than being
    // refused the way an empty asset name is.
    QVERIFY(state.renameTrack(0, QStringLiteral("  ")));
    QCOMPARE(state.tracks().at(0).name, QString());

    state.undo();
    QCOMPARE(state.tracks().at(0).name,
             QStringLiteral("Dialogue"));
    state.undo();
    QCOMPARE(state.tracks().at(0).name, QString());
}

// Packaging embeds the derived artifacts and repoints the project at the extraction directory, so
// a matte survives its cache being swept — which is the whole reason the format exists.
void EditorStateTest::packagedProjectCarriesDerivedArtifacts()
{
    // Keeps the extraction directory out of the real app data location.
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    QTemporaryDir sources;
    QVERIFY(sources.isValid());
    const QString mattePath = sources.filePath(QStringLiteral("matte.mp4"));
    {
        QFile matte(mattePath);
        QVERIFY(matte.open(QIODevice::WriteOnly));
        matte.write(QByteArray(1024, '\x7f'));
    }

    QTemporaryDir out;
    QVERIFY(out.isValid());
    const QString bundlePath = out.filePath(QStringLiteral("packaged.drift"));

    // Close the packaging session and drop any decoder worker for mattePath before sweeping the
    // file: addTextClip schedules a preview composite on the background compositor thread, which
    // probes matte.mp4 while the event loop waits for packageFinished. On Windows an open FFmpeg
    // handle blocks QFile::remove() with ERROR_SHARING_VIOLATION until the worker exits.
    {
        AssetLibrary library;
        AppController state(&library);
        state.addTextClip(QStringLiteral("Masked"), 0.0);
        state.projectFile()->setProjectMetadata(QStringLiteral("Packaged"), QStringLiteral("Ada"),
                                 QStringLiteral("With a matte"));

        // No QML-facing setter carries a media path; the segmentation job pins it directly.
        drift::setLinkedMask(*state.project(), 0, 0, drift::fullFrameMediaMask(mattePath));

        QSignalSpy finished(state.projectFile(), &ProjectFileController::packageFinished);
        state.projectFile()->packageProject(QUrl::fromLocalFile(bundlePath));
        QVERIFY(finished.wait(30000));
        QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(1).toString()));
    }
    ClipReaderPool::instance().releasePath(mattePath);

    // The matte's own cache is gone, exactly as a sweep would leave it.
    QFile matteFile(mattePath);
    QVERIFY2(matteFile.remove(), qPrintable(matteFile.errorString()));

    AssetLibrary library;
    AppController state(&library);
    state.projectFile()->loadProject(QUrl::fromLocalFile(bundlePath));
    // Opening a bundle extracts its media on a worker thread and only applies the project
    // document once that finishes, so the timeline below is still the empty new project until
    // the load reports in.
    QTRY_COMPARE_WITH_TIMEOUT(state.lastMessage(), QStringLiteral("Project loaded"), 30000);

    QCOMPARE(state.projectFile()->projectMetadata().title,
             QStringLiteral("Packaged"));
    QCOMPARE(state.projectFile()->projectMetadata().author,
             QStringLiteral("Ada"));

    const QList<drift::LaneMask> masks = drift::laneMasksAt(*state.project(), 0, 0, state.project()->tracks().at(0).clips.at(0).id);
    QCOMPARE(masks.size(), 1);
    const QString loadedPath = masks.constFirst().mask.mediaPath;
    QVERIFY(loadedPath != mattePath);
    QVERIFY2(QFileInfo::exists(loadedPath), qPrintable(loadedPath));
    QCOMPARE(QFileInfo(loadedPath).size(), 1024);
}

void EditorStateTest::projectPersistenceRoundTrip()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Persist"), 0.0);
    state.setTrackMuted(0, true);
    state.addBookmark(2.0, QStringLiteral("Mark"));
    state.setMediaGridMode(false);
    QCOMPARE(state.tracks().size(), 2); // text + default video

    QTemporaryFile tempFile;
    QVERIFY(tempFile.open());
    tempFile.close();

    state.projectFile()->saveProject(QUrl::fromLocalFile(tempFile.fileName()));

    state.projectFile()->waitForSave();
    state.projectFile()->loadProject(QUrl::fromLocalFile(tempFile.fileName()));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());

    QVERIFY(state.durationSeconds() > 0.0);
    QCOMPARE(state.tracks().size(), 2);
    QCOMPARE(state.tracks().at(0).type,
             QStringLiteral("text"));
    QVERIFY(state.trackMuted(0));
    QCOMPARE(state.bookmarks().size(), 1);
    QCOMPARE(state.mediaGridMode(), false);
}

void EditorStateTest::saveProjectAsDuplicatesProject()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Original"), 0.0);
    state.projectFile()->setProjectMetadata(QStringLiteral("Wedding"), QStringLiteral("Ada"),
                             QStringLiteral("First cut"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString originalPath = dir.filePath(QStringLiteral("wedding.drift"));
    const QString copyPath = dir.filePath(QStringLiteral("wedding-short.drift"));

    state.projectFile()->saveProject(QUrl::fromLocalFile(originalPath));

    state.projectFile()->waitForSave();
    QCOMPARE(state.projectFile()->currentProjectPath(), originalPath);
    const QString originalId = state.project()->id();
    const QByteArray originalBytes = readFile(originalPath);
    QVERIFY(!originalBytes.isEmpty());

    state.projectFile()->saveProjectAs(QUrl::fromLocalFile(copyPath));

    state.projectFile()->waitForSave();
    QCOMPARE(state.lastMessage(), QStringLiteral("Saved a copy"));
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    // The session continues in the copy, and the copy is its own project.
    QCOMPARE(state.projectFile()->currentProjectPath(), copyPath);
    QVERIFY(state.project()->id() != originalId);
    // Title follows the file name, so the header stops naming the project it came from.
    QCOMPARE(state.projectFile()->projectName(), QStringLiteral("wedding-short"));
    QCOMPARE(state.projectFile()->projectMetadata().author,
             QStringLiteral("Ada"));

    // The whole point: the file it was copied from is byte-for-byte what it was.
    QCOMPARE(readFile(originalPath), originalBytes);

    // Editing the copy and saving must still leave the original alone.
    state.addTextClip(QStringLiteral("Only in the copy"), 5.0);
    state.projectFile()->saveProject(QUrl::fromLocalFile(copyPath));
    state.projectFile()->waitForSave();
    QCOMPARE(readFile(originalPath), originalBytes);

    const auto clipCount = [&state]() {
        int n = 0;
        for (const drift::Track &track : state.project()->tracks())
            n += int(track.clips.size());
        return n;
    };

    // And the original still opens as it was, under its own id and name.
    state.projectFile()->loadProject(QUrl::fromLocalFile(originalPath));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.project()->id(), originalId);
    QCOMPARE(state.projectFile()->projectName(), QStringLiteral("Wedding"));
    QCOMPARE(clipCount(), 1); // without the clip that was only ever added to the copy

    state.projectFile()->loadProject(QUrl::fromLocalFile(copyPath));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.projectFile()->projectName(), QStringLiteral("wedding-short"));
    QCOMPARE(clipCount(), 2);
}

void EditorStateTest::projectJsonExportImportRoundTrip()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("JsonRoundTrip"), 0.0);
    state.setTrackMuted(0, true);
    state.addBookmark(2.0, QStringLiteral("Mark"));
    state.setMediaGridMode(false);
    state.projectFile()->setProjectMetadata(QStringLiteral("FromJson"), QStringLiteral("Ada"), QString());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString jsonPath = dir.filePath(QStringLiteral("project.json"));
    const QString driftPath = dir.filePath(QStringLiteral("project.drift"));

    state.projectFile()->saveProject(QUrl::fromLocalFile(driftPath));

    state.projectFile()->waitForSave();
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QCOMPARE(state.projectFile()->currentProjectPath(), driftPath);

    state.projectFile()->saveProjectJson(QUrl::fromLocalFile(jsonPath));
    QVERIFY(QFileInfo::exists(jsonPath));
    // Export leaves the .drift association and dirty flag alone.
    QCOMPARE(state.projectFile()->currentProjectPath(), driftPath);
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QCOMPARE(state.lastMessage(), QStringLiteral("Project JSON saved"));

    state.projectFile()->newProject();
    QVERIFY(state.projectFile()->currentProjectPath().isEmpty());

    state.projectFile()->loadProjectJson(QUrl::fromLocalFile(jsonPath));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.lastMessage(), QStringLiteral("Project JSON loaded"));
    QCOMPARE(state.projectFile()->projectMetadata().title,
             QStringLiteral("FromJson"));
    QCOMPARE(state.projectFile()->projectMetadata().author,
             QStringLiteral("Ada"));
    QCOMPARE(state.tracks().size(), 2);
    QVERIFY(state.trackMuted(0));
    QCOMPARE(state.bookmarks().size(), 1);
    QCOMPARE(state.mediaGridMode(), false);
    // Import is not a project of record: Save must ask for a .drift path.
    QVERIFY(state.projectFile()->currentProjectPath().isEmpty());
    QVERIFY(state.projectFile()->hasUnsavedChanges());

    // loadProject sniffs JSON so a dropped file, CLI arg or MCP load_project works.
    state.projectFile()->newProject();
    state.projectFile()->loadProject(QUrl::fromLocalFile(jsonPath));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.lastMessage(), QStringLiteral("Project JSON loaded"));
    QCOMPARE(state.projectFile()->projectMetadata().title,
             QStringLiteral("FromJson"));
    QVERIFY(state.projectFile()->currentProjectPath().isEmpty());
    QVERIFY(state.projectFile()->hasUnsavedChanges());
}

void EditorStateTest::guidesTravelWithProject()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestGuides"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("preview"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });
    QSettings().remove(QStringLiteral("preview"));

    AssetLibrary library;
    AppController state(&library);
    state.setGuideSetActive(QStringLiteral("thirds"), true);
    state.setGuideSetActive(QStringLiteral("safe"), true);
    state.setGuideSetActive(QStringLiteral("no-such-set"), true);
    state.preview()->setGuidesEnabled(true);
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    QCOMPARE(state.guideItems().size(), 6);

    state.setGuideSetActive(QStringLiteral("aspect-9x16"), true);
    const drift::GuideSnapTargets snap = state.guideSnapTargets(1920, 1080);
    const QList<double> &xs = snap.x;
    const QList<double> &ys = snap.y;
    for (double x : {640.0, 1280.0, 96.0, 1824.0, 48.0, 1872.0, 656.25, 1263.75})
        QVERIFY2(xs.contains(x), qPrintable(QString::number(x)));
    for (double y : {360.0, 720.0, 54.0, 1026.0, 0.0, 1080.0})
        QVERIFY2(ys.contains(y), qPrintable(QString::number(y)));
    state.setGuideSetActive(QStringLiteral("aspect-9x16"), false);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString jsonPath = dir.filePath(QStringLiteral("project.json"));
    state.projectFile()->saveProjectJson(QUrl::fromLocalFile(jsonPath));

    // A custom set from another machine's library rides along in the file.
    QJsonObject root = QJsonDocument::fromJson(readFile(jsonPath)).object();
    QJsonObject session = root.value(QStringLiteral("session")).toObject();
    QJsonObject guides = session.value(QStringLiteral("guides")).toObject();
    QCOMPARE(guides.value(QStringLiteral("active")).toArray().size(), 2);
    QVERIFY(guides.value(QStringLiteral("sets")).toArray().isEmpty());
    drift::GuideSet custom{QStringLiteral("custom-1"), QStringLiteral("Mine"), false, {}};
    drift::GuideItem line;
    line.kind = drift::GuideKind::Horizontal;
    line.pos = 0.2;
    custom.items.append(line);
    guides.insert(QStringLiteral("active"), QJsonArray{QStringLiteral("custom-1")});
    guides.insert(QStringLiteral("sets"), QJsonArray{drift::guideSetToJson(custom)});
    session.insert(QStringLiteral("guides"), guides);
    root.insert(QStringLiteral("session"), session);
    {
        QFile file(jsonPath);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(QJsonDocument(root).toJson());
    }

    state.preview()->setGuidesEnabled(false);
    state.projectFile()->loadProjectJson(QUrl::fromLocalFile(jsonPath));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QVERIFY(state.preview()->guidesEnabled());
    const QList<drift::GuideItem> items = state.guideItems();
    QCOMPARE(items.size(), 1);
    QCOMPARE(drift::guideKindToString(items.first().kind), QStringLiteral("h"));
    QCOMPARE(items.first().pos, 0.2);
    QStringList active;
    for (const drift::GuideSetView &entry : state.guideSets()) {
        if (entry.active)
            active.append(entry.id);
    }
    QCOMPARE(active, QStringList{QStringLiteral("custom-1")});

    // Saving again keeps the copy, since this library still does not have it.
    state.projectFile()->saveProjectJson(QUrl::fromLocalFile(jsonPath));
    guides = QJsonDocument::fromJson(readFile(jsonPath)).object().value(QStringLiteral("session")).toObject()
                 .value(QStringLiteral("guides")).toObject();
    QCOMPARE(guides.value(QStringLiteral("sets")).toArray().size(), 1);

    // Undo leaves guide state alone.
    state.addTextClip(QStringLiteral("Undo me"), 0.0);
    state.setGuideSetActive(QStringLiteral("thirds"), true);
    state.undo();
    QCOMPARE(state.guideItems().size(), 5);
}

void EditorStateTest::guideLibraryEditing()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestGuideLibrary"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("preview"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });
    QSettings().remove(QStringLiteral("preview"));

    const auto findSet = [](AppController &state, const QString &id) -> drift::GuideSetView {
        for (const drift::GuideSetView &entry : state.guideSets()) {
            if (entry.id == id)
                return entry;
        }
        return {};
    };

    AssetLibrary library;
    AppController state(&library);
    state.setGuideSetActive(QStringLiteral("thirds"), true);

    // Duplicating a built-in swaps the copy in, so the preview does not change.
    const QString copy = state.duplicateGuideSet(QStringLiteral("thirds"));
    QVERIFY(!copy.isEmpty());
    QVERIFY(!findSet(state, QStringLiteral("thirds")).active);
    drift::GuideSetView copied = findSet(state, copy);
    QVERIFY(copied.active);
    QVERIFY(copied.inLibrary);
    QCOMPARE(copied.items.size(), 4);

    // Built-ins stay read-only.
    QVERIFY(state.addGuideItem(QStringLiteral("thirds"), QStringLiteral("v")).isEmpty());

    const QString item = state.addGuideItem(copy, QStringLiteral("aspect"));
    state.setGuideItemProperty(copy, item, QStringLiteral("aspectW"), 4);
    state.setGuideItemProperty(copy, item, QStringLiteral("aspectH"), 5);
    state.setGuideItemProperty(copy, item, QStringLiteral("opacity"), 2.0);
    state.setGuideItemProperty(copy, item, QStringLiteral("color"), QStringLiteral("#80ff0000"));
    state.setGuideItemProperty(copy, item, QStringLiteral("locked"), true);
    state.renameGuideSet(copy, QStringLiteral("  Mine  "));
    copied = findSet(state, copy);
    QCOMPARE(copied.name, QStringLiteral("Mine"));
    const drift::GuideItem added = copied.items.last();
    QCOMPARE(added.aspect(), 0.8);
    QCOMPARE(added.opacity, 1.0);
    QCOMPARE(added.colorName(), QStringLiteral("#ff0000"));
    QVERIFY(added.locked);

    // The library outlives the controller.
    {
        AppController reopened(&library);
        QCOMPARE(findSet(reopened, copy).items.size(), 5);
    }

    state.removeGuideItem(copy, item);
    QCOMPARE(findSet(state, copy).items.size(), 4);

    // Edit mode: library sets only, shows the set, and shares the preview with crop and mask modes.
    state.preview()->setGuideEditSetId(QStringLiteral("thirds"));
    QVERIFY(state.preview()->guideEditSetId().isEmpty());
    state.preview()->setGuidesEnabled(false);
    state.setGuideSetActive(copy, false);
    state.preview()->setGuideEditSetId(copy);
    QCOMPARE(state.preview()->guideEditSetId(), copy);
    QVERIFY(state.preview()->guidesEnabled());
    QVERIFY(findSet(state, copy).active);
    state.preview()->setCanvasCropMode(true);
    QVERIFY(state.preview()->guideEditSetId().isEmpty());
    state.preview()->setGuideEditSetId(copy);
    QVERIFY(!state.preview()->canvasCropMode());
    state.preview()->setGuidesEnabled(false);
    QVERIFY(state.preview()->guideEditSetId().isEmpty());
    state.preview()->setGuideEditSetId(copy);

    state.deleteGuideSet(copy);
    QVERIFY(findSet(state, copy).id.isEmpty());
    QVERIFY(state.preview()->guideEditSetId().isEmpty());
    QVERIFY(state.guideItems().isEmpty());

    const QString fresh = state.createGuideSet(QString());
    QVERIFY(findSet(state, fresh).active);
}

void EditorStateTest::projectJsonImportRejectsGarbageAndLeavesTimeline()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("KeepMe"), 0.0);
    QCOMPARE(state.tracks().size(), 2);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("nope.json"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{ \"hello\": true }");
    }

    state.projectFile()->loadProjectJson(QUrl::fromLocalFile(path));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.lastMessageSeverity(), QStringLiteral("error"));
    QCOMPARE(state.lastMessage(), QStringLiteral("This file isn’t a Drift project."));
    QCOMPARE(state.tracks().size(), 2);
    QCOMPARE(state.tracks().at(0).clips.size(), 1);
}

// Projects from before stabilized videos were bin assets kept the render on the clip as
// "stabilizePath". Loading one turns the render into a "(stabilized)" asset the clip reads, shared
// by every clip that used it; a render that is gone leaves the clip on its original.
void EditorStateTest::legacyStabilizedRenderBecomesBinAsset()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString original = dir.filePath(QStringLiteral("shaky.mp4"));
    const QString render = dir.filePath(QStringLiteral("render.mp4"));
    for (const QString &path : {original, render}) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("x");
    }

    drift::Project project;
    drift::MediaAsset asset;
    asset.kind = drift::MediaKind::Video;
    asset.path = original;
    asset.name = QStringLiteral("shaky");
    asset.durationUs = 10 * drift::kUsPerSecond;
    asset.width = 1080;
    asset.height = 1920;
    asset.rotationDegrees = 90;
    const QString assetId = project.addAsset(asset);
    for (int i = 0; i < 3; ++i) {
        drift::Clip clip;
        clip.id = QStringLiteral("clip-%1").arg(i);
        clip.type = drift::ClipType::Video;
        clip.assetId = assetId;
        clip.path = original;
        clip.timelineStart = i * 2 * drift::kUsPerSecond;
        clip.timelineDuration = 2 * drift::kUsPerSecond;
        clip.srcIn = i * 2 * drift::kUsPerSecond;
        clip.srcOut = clip.srcIn + 2 * drift::kUsPerSecond;
        project.tracks()[0].clips.append(clip);
    }

    QJsonObject root = project.toJson();
    QJsonArray tracks = root.value(QStringLiteral("tracks")).toArray();
    QJsonObject track = tracks.at(0).toObject();
    QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
    for (int i = 0; i < 3; ++i) {
        QJsonObject clip = clips.at(i).toObject();
        clip.insert(QStringLiteral("stabilizePath"),
                    i < 2 ? render : dir.filePath(QStringLiteral("gone.mp4")));
        clip.insert(QStringLiteral("stabilizeSmoothing"), 22);
        clips.replace(i, clip);
    }
    track.insert(QStringLiteral("clips"), clips);
    tracks.replace(0, track);
    root.insert(QStringLiteral("tracks"), tracks);
    // stabilizePath is a pre-v49 key, read only through the load-time migration.
    root.insert(QStringLiteral("version"), 48);
    const QString jsonPath = dir.filePath(QStringLiteral("project.json"));
    {
        QFile file(jsonPath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(root).toJson());
    }

    AssetLibrary library;
    AppController state(&library);
    state.projectFile()->loadProjectJson(QUrl::fromLocalFile(jsonPath));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    const drift::Project &loaded = *state.project();
    QCOMPARE(loaded.assetOrder().size(), 2);

    const QList<drift::Clip> &loadedClips = loaded.tracks().at(0).clips;
    const drift::MediaAsset *stabilized = loaded.asset(loadedClips.at(0).assetId);
    QVERIFY(stabilized);
    QVERIFY(stabilized->id != assetId);
    QCOMPARE(stabilized->path, render);
    QCOMPARE(stabilized->name, QStringLiteral("shaky (stabilized)"));
    // Upright: the render dropped the tag and turned the pixels.
    QCOMPARE(stabilized->width, 1920);
    QCOMPARE(stabilized->height, 1080);
    QCOMPARE(stabilized->generator.value(QStringLiteral("kind")).toString(), QStringLiteral("stabilize"));
    QCOMPARE(stabilized->generator.value(QStringLiteral("sourceAssetId")).toString(), assetId);
    QCOMPARE(stabilized->generator.value(QStringLiteral("smoothing")).toInt(), 22);

    // The render covers the whole source in its own time, so the range carries over unchanged.
    QCOMPARE(loadedClips.at(0).path, render);
    QCOMPARE(loadedClips.at(0).srcIn, 0);
    QCOMPARE(loadedClips.at(1).assetId, stabilized->id);
    QCOMPARE(loadedClips.at(1).srcIn, 2 * drift::kUsPerSecond);
    QCOMPARE(loadedClips.at(2).assetId, assetId);
    QCOMPARE(loadedClips.at(2).path, original);
    for (const drift::Clip &clip : loadedClips)
        QVERIFY(clip.legacyStabilizePath.isEmpty());

    state.projectFile()->saveProjectJson(QUrl::fromLocalFile(jsonPath));
    QVERIFY(!readFile(jsonPath).contains("stabilizePath"));
}

namespace {
QString addSourceLabAsset(AppController &state, AssetLibrary &library, const QString &path,
                          drift::MediaKind kind)
{
    drift::MediaAsset asset;
    asset.kind = kind;
    asset.path = path;
    asset.name = QStringLiteral("take");
    asset.durationUs = drift::secondsToUs(10);
    const QString id = state.project()->addAsset(asset);
    library.syncToProject();
    return id;
}
} // namespace

void EditorStateTest::sourceLabRangeCrudUndoRedo()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    AssetLibrary library;
    AppController state(&library);
    const QString id = addSourceLabAsset(state, library, file.fileName(), drift::MediaKind::Video);
    SourceLabController *lab = state.sourceLab();
    QVERIFY(lab->load(id));
    QCOMPARE(lab->durationSeconds(), 10.0);

    const QString late = lab->addRange(5, 8);
    const QString early = lab->addRange(1, 20);
    QVERIFY(!late.isEmpty());
    QVERIFY(!early.isEmpty());
    QVERIFY(lab->addRange(4, 4).isEmpty());
    QCOMPARE(lab->ranges().size(), 2);
    QCOMPARE(lab->ranges().at(0).id, early);
    // Clamped to the asset's length.
    QCOMPARE(lab->ranges().at(0).outSeconds(), 10.0);

    QVERIFY(lab->updateRange(late, 0, 2));
    QCOMPARE(lab->ranges().at(0).id, late);
    QVERIFY(lab->setRangeRating(late, 1));
    QVERIFY(lab->renameRange(late, QStringLiteral("hero")));
    const QModelIndex row = library.index(0, 0);
    QCOMPARE(library.data(row, AssetLibrary::RangeCountRole).toInt(), 2);
    QCOMPARE(library.data(row, AssetLibrary::FavoriteRangeCountRole).toInt(), 1);
    QVERIFY(lab->setAssetRating(1));
    QCOMPARE(library.data(row, AssetLibrary::RatingRole).toInt(), 1);
    // The map the bin's QML filter reads agrees with the roles.
    const drift::AssetView card = library.assetAt(0);
    QCOMPARE(card.rating, 1);
    QCOMPARE(card.rangeCount, 2);
    QCOMPARE(card.favoriteRangeCount, 1);

    QVERIFY(lab->removeRange(early));
    QCOMPARE(lab->ranges().size(), 1);
    state.undo();
    QCOMPARE(lab->ranges().size(), 2);
    state.redo();
    QCOMPARE(lab->ranges().size(), 1);
    for (int i = 0; i < 5; ++i)
        state.undo();
    QCOMPARE(library.data(row, AssetLibrary::FavoriteRangeCountRole).toInt(), 0);
    QCOMPARE(lab->ranges().at(0).name, QString());

    const auto span = [](double in, double out) {
        drift::SourceRange range;
        range.inUs = drift::secondsToUs(in);
        range.outUs = drift::secondsToUs(out);
        return range;
    };
    QVERIFY(lab->replaceRanges({span(6, 7), span(1, 2), span(3, 3)}));
    QCOMPARE(lab->ranges().size(), 2);
    QCOMPARE(lab->ranges().at(0).inSeconds(), 1.0);
    state.undo();
    QCOMPARE(lab->ranges().size(), 2);
    QCOMPARE(lab->ranges().at(0).inSeconds(), 1.0);
}

void EditorStateTest::sourceLabMakeSubclipsIsOneUndoStep()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    AssetLibrary library;
    AppController state(&library);
    const QString id = addSourceLabAsset(state, library, file.fileName(), drift::MediaKind::Audio);
    SourceLabController *lab = state.sourceLab();
    QVERIFY(lab->load(id));

    const QString a = lab->addRange(1, 2);
    const QString b = lab->addRange(3, 4);
    lab->addRange(5, 6);
    lab->renameRange(a, QStringLiteral("intro"));
    lab->setRangeRating(a, 1);
    lab->setRangeRating(b, -1);

    const QStringList made = lab->makeSubclips({a, b});
    QCOMPARE(made.size(), 2);
    QCOMPARE(state.project()->assetOrder().size(), 3);
    const drift::MediaAsset *first = state.project()->asset(made.at(0));
    QCOMPARE(first->name, QStringLiteral("intro"));
    QCOMPARE(first->rating, 1);
    QCOMPARE(first->trimInUs, drift::secondsToUs(1));
    QCOMPARE(first->trimOutUs, drift::secondsToUs(2));
    QVERIFY(first->ranges.isEmpty());
    QCOMPARE(state.project()->asset(made.at(1))->rating, -1);

    state.undo();
    QCOMPARE(state.project()->assetOrder().size(), 1);
    state.redo();
    QCOMPARE(state.project()->assetOrder().size(), 3);
}

void EditorStateTest::sourceLabRecipePureTrimCrop()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    AssetLibrary library;
    AppController state(&library);
    const QString id = addSourceLabAsset(state, library, file.fileName(), drift::MediaKind::Video);
    SourceLabController *lab = state.sourceLab();
    QVERIFY(lab->load(id));
    QVERIFY(lab->recipeIsPureTrimCrop());
    QVERIFY(!lab->recipeDirty());

    lab->setRecipeValue(QStringLiteral("trimIn"), 2.0);
    lab->setRecipeValue(QStringLiteral("crop"), QRectF(0.1, 0.1, 0.5, 0.5));
    QVERIFY(lab->recipeIsPureTrimCrop());
    QVERIFY(lab->recipeDirty());

    lab->setRecipeValue(QStringLiteral("speed"), 2.0);
    QVERIFY(!lab->recipeIsPureTrimCrop());
    lab->resetRecipe(QStringLiteral("speed"));
    QVERIFY(lab->recipeIsPureTrimCrop());
    lab->setRecipeValue(QStringLiteral("denoise"), true);
    QVERIFY(!lab->recipeIsPureTrimCrop());
    lab->resetRecipe(QStringLiteral("audio"));
    QVERIFY(lab->recipeIsPureTrimCrop());

    // Survives switching away and back.
    const QString other = addSourceLabAsset(state, library, file.fileName(), drift::MediaKind::Video);
    QVERIFY(lab->load(other));
    QCOMPARE(lab->recipe().trimIn, 0.0);
    QVERIFY(lab->load(id));
    QCOMPARE(lab->recipe().trimIn, 2.0);

    lab->resetRecipe(QStringLiteral("all"));
    QCOMPARE(lab->recipe().crop, QRectF(0, 0, 1, 1));
    QVERIFY(!lab->recipeDirty());
}

void EditorStateTest::sourceLabPureTrimCropReplaceIsOneUndoStep()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    AssetLibrary library;
    AppController state(&library);
    const QString id = addSourceLabAsset(state, library, file.fileName(), drift::MediaKind::Video);
    SourceLabController *lab = state.sourceLab();
    QVERIFY(lab->load(id));

    lab->setRecipeValue(QStringLiteral("trimIn"), 2.0);
    lab->setRecipeValue(QStringLiteral("trimOut"), 8.0);
    lab->setRecipeValue(QStringLiteral("crop"), QRectF(0.1, 0.2, 0.5, 0.5));
    QVERIFY(lab->recipeIsPureTrimCrop());
    QVERIFY(!lab->plan(QStringLiteral("replace")).encode);

    const qsizetype jobsBefore = state.jobRegistry()->jobs().size();
    QVERIFY(lab->apply(QStringLiteral("replace")).isEmpty());
    QVERIFY(!lab->busy());
    QVERIFY(lab->lastError().isEmpty());
    QCOMPARE(state.jobRegistry()->jobs().size(), jobsBefore);

    const drift::MediaAsset *asset = state.project()->asset(id);
    QCOMPARE(asset->trimInUs, drift::secondsToUs(2));
    QCOMPARE(asset->trimOutUs, drift::secondsToUs(8));
    QCOMPARE(asset->sourceFrame, QRectF(0.1, 0.2, 0.5, 0.5));
    QVERIFY(!lab->recipeDirty());

    state.undo();
    asset = state.project()->asset(id);
    QCOMPARE(asset->trimInUs, 0);
    QCOMPARE(asset->trimOutUs, -1);
    QCOMPARE(asset->sourceFrame, QRectF(0, 0, 1, 1));
}

void EditorStateTest::sourceLabPureTrimCropCopyKeepsCrop()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    AssetLibrary library;
    AppController state(&library);
    const QString id = addSourceLabAsset(state, library, file.fileName(), drift::MediaKind::Video);
    SourceLabController *lab = state.sourceLab();
    QVERIFY(lab->load(id));

    lab->setRecipeValue(QStringLiteral("trimIn"), 1.0);
    lab->setRecipeValue(QStringLiteral("trimOut"), 4.0);
    lab->setRecipeValue(QStringLiteral("crop"), QRectF(0, 0, 0.5, 1));
    QVERIFY(lab->apply(QStringLiteral("copy")).isEmpty());
    QCOMPARE(state.project()->assetOrder().size(), 2);

    const drift::MediaAsset *copy = state.project()->asset(state.project()->assetOrder().at(1));
    QCOMPARE(copy->name, QStringLiteral("take (edited)"));
    QCOMPARE(copy->trimInUs, drift::secondsToUs(1));
    QCOMPARE(copy->trimOutUs, drift::secondsToUs(4));
    QCOMPARE(copy->sourceFrame, QRectF(0, 0, 0.5, 1));
    // The source itself is untouched.
    QCOMPARE(state.project()->asset(id)->trimInUs, 0);
    QCOMPARE(state.project()->asset(id)->sourceFrame, QRectF(0, 0, 1, 1));

    state.undo();
    QCOMPARE(state.project()->assetOrder().size(), 1);
}

namespace {
bool makeSourceLabFixture(const QString &path)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return false;
    QProcess process;
    process.start(ffmpeg, {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                           QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                           QStringLiteral("testsrc=d=4:r=30:s=320x240"),
                           QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                           QStringLiteral("sine=d=4"), QStringLiteral("-pix_fmt"),
                           QStringLiteral("yuv420p"), QStringLiteral("-c:v"), QStringLiteral("libx264"),
                           QStringLiteral("-c:a"), QStringLiteral("aac"), QStringLiteral("-shortest"),
                           path});
    return process.waitForFinished(60'000) && process.exitCode() == 0;
}
} // namespace

namespace {
bool transcodeToProRes(const QString &source, const QString &out)
{
    QProcess process;
    process.start(QStandardPaths::findExecutable(QStringLiteral("ffmpeg")),
                  {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                   QStringLiteral("-i"), source, QStringLiteral("-c:v"), QStringLiteral("prores_ks"),
                   QStringLiteral("-an"), out});
    return process.waitForFinished(60'000) && process.exitCode() == 0;
}
} // namespace

void EditorStateTest::loadRelinksVerifiedProResTranscodes()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("clip.mp4"));
    if (!makeSourceLabFixture(source))
        QSKIP("ffmpeg not available to make a fixture");
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("Transcodes_ProRes")));
    const QString transcode = dir.filePath(QStringLiteral("Transcodes_ProRes/clip.mov"));
    if (!transcodeToProRes(source, transcode))
        QSKIP("ffmpeg cannot write ProRes");

    const auto loadedAssetPath = [&](const QString &projectPath, QString *path, bool *dirty, bool *editFriendly) {
        AssetLibrary library;
        AppController state(&library);
        drift::MediaAsset asset;
        asset.kind = drift::MediaKind::Video;
        asset.path = source;
        asset.name = QStringLiteral("clip");
        asset.durationUs = 4 * drift::kUsPerSecond;
        asset.width = 320;
        asset.height = 240;
        asset.fps = 30.0;
        const QString id = state.project()->addAsset(asset);
        library.syncToProject();
        state.projectFile()->saveProject(QUrl::fromLocalFile(projectPath));
        state.projectFile()->waitForSave();

        AppController reopened(&library);
        reopened.projectFile()->loadProject(QUrl::fromLocalFile(projectPath));
        QTRY_VERIFY(!reopened.projectFile()->projectLoadPending());
        const drift::MediaAsset *loaded = reopened.project()->asset(id);
        *dirty = reopened.projectFile()->hasUnsavedChanges();
        *editFriendly = loaded && loaded->editFriendly;
        *path = loaded ? loaded->path : QString();
    };

    QString path;
    bool dirty = false;
    bool editFriendly = false;
    loadedAssetPath(dir.filePath(QStringLiteral("a.drift")), &path, &dirty, &editFriendly);
    QCOMPARE(path, transcode);
    QVERIFY(dirty);
    QVERIFY(editFriendly);

    // A non-ProRes file in Transcodes_ProRes is not accepted.
    QVERIFY(QFile::remove(transcode));
    QVERIFY(QFile::copy(source, dir.filePath(QStringLiteral("Transcodes_ProRes/clip.mov"))));
    loadedAssetPath(dir.filePath(QStringLiteral("b.drift")), &path, &dirty, &editFriendly);
    QCOMPARE(path, source);
    QVERIFY(!dirty);
    QVERIFY(!editFriendly);

    // A same-directory clip.mov is no longer a candidate.
    QVERIFY(QFile::remove(dir.filePath(QStringLiteral("Transcodes_ProRes/clip.mov"))));
    QVERIFY(transcodeToProRes(source, dir.filePath(QStringLiteral("clip.mov"))));
    loadedAssetPath(dir.filePath(QStringLiteral("c.drift")), &path, &dirty, &editFriendly);
    QCOMPARE(path, source);
    QVERIFY(!dirty);
}

void EditorStateTest::sourceLabReplaceWithSpeedRebasesEverything()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("take.mp4"));
    if (!makeSourceLabFixture(source))
        QSKIP("ffmpeg not available to make a fixture");

    AssetLibrary library;
    AppController state(&library);
    drift::Project &project = *state.project();
    drift::MediaAsset asset;
    asset.kind = drift::MediaKind::Video;
    asset.path = source;
    asset.name = QStringLiteral("take");
    asset.durationUs = 4 * drift::kUsPerSecond;
    asset.width = 320;
    asset.height = 240;
    asset.fps = 30.0;
    asset.hasAudio = true;
    asset.hasAudioKnown = true;
    asset.rating = 1;
    asset.ranges.append({QStringLiteral("inside"), 1'500'000, 2'500'000, 0, {}, {}});
    asset.ranges.append({QStringLiteral("outside"), 3'200'000, 3'800'000, 0, {}, {}});
    asset.markers.append({QStringLiteral("keep"), 2'000'000, {}, {}});
    asset.markers.append({QStringLiteral("drop"), 3'500'000, {}, {}});
    const QString assetId = project.addAsset(asset);
    library.syncToProject();

    const auto makeClip = [&](const QString &clipId, drift::TimeUs in, drift::TimeUs out,
                              drift::TimeUs start) {
        drift::Clip clip;
        clip.id = clipId;
        clip.type = drift::ClipType::Video;
        clip.assetId = assetId;
        clip.path = source;
        clip.timelineStart = start;
        clip.timelineDuration = out - in;
        clip.srcIn = in;
        clip.srcOut = out;
        return clip;
    };
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks()[0].clips.append(makeClip(QStringLiteral("mid"), 1'500'000, 2'500'000, 0));
    project.tracks()[0].clips.append(makeClip(QStringLiteral("early"), 0, 500'000, 2'000'000));

    SourceLabController *lab = state.sourceLab();
    QVERIFY(lab->load(assetId));
    lab->setRecipeValue(QStringLiteral("trimIn"), 1.0);
    lab->setRecipeValue(QStringLiteral("trimOut"), 3.0);
    lab->setRecipeValue(QStringLiteral("speed"), 2.0);
    QVERIFY(!lab->recipeIsPureTrimCrop());

    const SourceLabPlan plan = lab->plan(QStringLiteral("replace"));
    QVERIFY(plan.encode);
    QCOMPARE(plan.outputDuration, 1.0);
    QVERIFY(plan.error.isEmpty());

    const QString jobId = lab->apply(QStringLiteral("replace"));
    QVERIFY(!jobId.isEmpty());
    QVERIFY(lab->busy());
    QTRY_VERIFY_WITH_TIMEOUT(!lab->busy(), 120'000);
    QVERIFY2(lab->lastError().isEmpty(), qPrintable(lab->lastError()));
    QVERIFY(state.jobRegistry()->job(jobId).value(QStringLiteral("ok")).toBool());

    const drift::MediaAsset *replaced = state.project()->asset(assetId);
    QVERIFY(replaced->path != source);
    QCOMPARE(replaced->name, QStringLiteral("take"));
    QCOMPARE(replaced->rating, 1);
    QVERIFY(qAbs(replaced->durationUs - drift::kUsPerSecond) <= 100'000);
    QCOMPARE(replaced->trimInUs, 0);
    QCOMPARE(replaced->trimOutUs, -1);
    QCOMPARE(replaced->sourceFrame, QRectF(0, 0, 1, 1));
    QCOMPARE(replaced->ranges.size(), 1);
    QCOMPARE(replaced->ranges.at(0).id, QStringLiteral("inside"));
    QCOMPARE(replaced->ranges.at(0).inUs, 250'000);
    QCOMPARE(replaced->ranges.at(0).outUs, 750'000);
    QCOMPARE(replaced->markers.size(), 1);
    QCOMPARE(replaced->markers.at(0).timeUs, 500'000);
    const drift::TimeUs newDuration = replaced->durationUs;

    const drift::Clip &mid = state.project()->tracks().at(0).clips.at(0);
    QCOMPARE(mid.path, replaced->path);
    QCOMPARE(mid.srcIn, 250'000);
    QCOMPARE(mid.srcOut, 750'000);
    QCOMPARE(mid.timelineDuration, 500'000);
    // Before the kept range: held as one frame at the start rather than removed.
    const drift::Clip &early = state.project()->tracks().at(0).clips.at(1);
    QCOMPARE(early.srcIn, 0);
    QCOMPARE(early.srcOut, 33'333);
    QVERIFY(early.srcOut <= newDuration);
    // The recipe starts over from what the replaced asset is.
    QCOMPARE(lab->recipe().speed, 1.0);
    QCOMPARE(lab->recipe().trimIn, 0.0);
    QVERIFY(!lab->recipeDirty());

    state.undo();
    const drift::MediaAsset *restored = state.project()->asset(assetId);
    QCOMPARE(restored->path, source);
    QCOMPARE(restored->ranges.size(), 2);
    QCOMPARE(restored->markers.size(), 2);
    const drift::Clip &midBack = state.project()->tracks().at(0).clips.at(0);
    QCOMPARE(midBack.path, source);
    QCOMPARE(midBack.srcIn, 1'500'000);
    QCOMPARE(midBack.srcOut, 2'500'000);
    QCOMPARE(midBack.timelineDuration, 1'000'000);
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).srcOut, 500'000);
}

void EditorStateTest::sourceLabStreamCopyPlanReportsSnappedIn()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("take.mp4"));
    if (!makeSourceLabFixture(source))
        QSKIP("ffmpeg not available to make a fixture");

    AssetLibrary library;
    AppController state(&library);
    drift::MediaAsset asset;
    asset.kind = drift::MediaKind::Video;
    asset.path = source;
    asset.name = QStringLiteral("take");
    asset.durationUs = 4 * drift::kUsPerSecond;
    asset.width = 320;
    asset.height = 240;
    asset.fps = 30.0;
    const QString id = state.project()->addAsset(asset);
    library.syncToProject();
    SourceLabController *lab = state.sourceLab();
    QVERIFY(lab->load(id));
    lab->setRecipeValue(QStringLiteral("trimIn"), 1.3);
    lab->setRecipeValue(QStringLiteral("trimOut"), 3.0);

    SourceLabExportOptions copyOptions;
    copyOptions.streamCopy = true;
    const SourceLabPlan copyPlan = lab->plan(QStringLiteral("export"), copyOptions);
    QVERIFY(copyPlan.streamCopy);
    QVERIFY(!copyPlan.encode);
    const double snapped = copyPlan.snappedIn;
    QVERIFY(snapped <= 1.3);
    QCOMPARE(snapped, drift::usToSeconds(drift::keyframeAtOrBefore(source, drift::secondsToUs(1.3))));
    QVERIFY(!copyPlan.steps.isEmpty());

    // A crop rules stream copy out.
    lab->setRecipeValue(QStringLiteral("crop"), QRectF(0, 0, 0.5, 0.5));
    QVERIFY(!lab->plan(QStringLiteral("export"), copyOptions).streamCopy);
    lab->resetRecipe(QStringLiteral("crop"));

    QSignalSpy exported(lab, &SourceLabController::exported);
    const QString out = dir.filePath(QStringLiteral("cut.mp4"));
    copyOptions.path = out;
    QVERIFY(!lab->apply(QStringLiteral("export"), copyOptions).isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(exported.size(), 1, 60'000);
    QVERIFY2(lab->lastError().isEmpty(), qPrintable(lab->lastError()));
    const MediaInfo info = MediaProbe::probe(out);
    QVERIFY(info.ok);
    QVERIFY(qAbs(info.durationUs - drift::secondsToUs(3.0 - snapped)) <= 200'000);
}

// Bake mode renders only the clip's source range, with its audio, into a "(stabilized)" bin asset,
// points the clip at it and drops the linked audio clip — one undoable edit.
void EditorStateTest::stabilizeRendersRangeIntoBinAndSwapsClip()
{
    if (!drift::hasVideoFilter("vidstabdetect") || !drift::hasVideoFilter("vidstabtransform"))
        QSKIP("libavfilter here was built without vid.stab");
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not on PATH");
    // Without it the playback engine's "preview needs OpenGL 3.3" error overwrites lastMessage.
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("shaky.mp4"));
    QProcess process;
    process.start(ffmpeg, {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                           QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                           QStringLiteral("testsrc=d=2:r=30:s=400x300"),
                           QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                           QStringLiteral("sine=d=2"),
                           QStringLiteral("-vf"),
                           QStringLiteral("crop=320:240:40+30*sin(t*20):30+20*cos(t*17)"),
                           QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                           QStringLiteral("-c:v"), QStringLiteral("libx264"),
                           QStringLiteral("-c:a"), QStringLiteral("aac"),
                           QStringLiteral("-shortest"), source});
    QVERIFY(process.waitForFinished(60'000));
    QCOMPARE(process.exitCode(), 0);

    AssetLibrary library;
    AppController state(&library);
    drift::Project &project = *state.project();
    drift::MediaAsset asset;
    asset.kind = drift::MediaKind::Video;
    asset.path = source;
    asset.name = QStringLiteral("shaky");
    asset.durationUs = 2 * drift::kUsPerSecond;
    asset.width = 320;
    asset.height = 240;
    asset.fps = 30.0;
    asset.hasAudio = true;
    asset.hasAudioKnown = true;
    const QString assetId = project.addAsset(asset);

    drift::Clip video;
    video.id = QStringLiteral("v1");
    video.type = drift::ClipType::Video;
    video.assetId = assetId;
    video.path = source;
    video.linkId = QStringLiteral("pair");
    video.suppressEmbeddedAudio = true;
    video.timelineStart = 0;
    video.timelineDuration = drift::kUsPerSecond;
    video.srcIn = 500'000;
    video.srcOut = 1'500'000;
    drift::Clip audio = video;
    audio.id = QStringLiteral("a1");
    audio.type = drift::ClipType::Audio;
    audio.suppressEmbeddedAudio = false;
    audio.volume.setKeyframe(0, 0.5);
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks()[0].clips.append(video);
    project.tracks()[1].clips.append(audio);
    state.selectClip(0, 0);

    state.stabilize()->run(0, 0);
    QTRY_VERIFY_WITH_TIMEOUT(!state.project()->tracks().at(0).clips.at(0).stabilizing, 120'000);
    QCOMPARE(state.lastMessage(), QStringLiteral("Stabilized video added to the media bin"));

    const drift::Clip &swapped = state.project()->tracks().at(0).clips.at(0);
    const drift::MediaAsset *stabilized = state.project()->asset(swapped.assetId);
    QVERIFY(stabilized);
    QVERIFY(stabilized->id != assetId);
    QCOMPARE(stabilized->name, QStringLiteral("shaky (stabilized)"));
    QCOMPARE(swapped.path, stabilized->path);
    QCOMPARE(stabilized->generator.value(QStringLiteral("sourceAssetId")).toString(), assetId);
    QCOMPARE(stabilized->generator.value(QStringLiteral("sourceInUs")).toInteger(), 500'000);
    // The render starts at the old in-point and holds only the range, with the audio.
    QCOMPARE(swapped.srcIn, 0);
    QCOMPARE(swapped.srcOut, drift::kUsPerSecond);
    const MediaInfo info = MediaProbe::probe(stabilized->path);
    QVERIFY(info.ok);
    QVERIFY(qAbs(info.durationUs - drift::kUsPerSecond) <= 50'000);
    QVERIFY(std::any_of(info.streams.begin(), info.streams.end(), [](const StreamInfo &stream) {
        return stream.type == StreamInfo::Type::Audio;
    }));

    QVERIFY(swapped.linkId.isEmpty());
    QVERIFY(!swapped.suppressEmbeddedAudio);
    QCOMPARE(swapped.volume.evaluateAt(0), 0.5);
    QVERIFY(state.project()->tracks().at(1).clips.isEmpty());
    QCOMPARE(swapped.stabilizeAppliedMode, drift::StabilizeMode::Bake);

    state.undo();
    const drift::Clip &restored = state.project()->tracks().at(0).clips.at(0);
    QCOMPARE(restored.assetId, assetId);
    QCOMPARE(restored.srcIn, 500'000);
    QCOMPARE(restored.linkId, QStringLiteral("pair"));
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);
}

namespace {

// A clip's effect stack no longer lives on the clip: it sits on the adjustment linked to it, in
// one of its track's nested lanes. These resolve it the way the app does, so the tests below
// assert what a clip *has* rather than where it happens to be stored.
const drift::Clip *adjustmentFor(const drift::Project &project, const QString &clipId,
                                 drift::AdjustmentKind kind)
{
    for (const drift::Track &track : project.tracks()) {
        if (!track.isAdjustmentLane())
            continue;
        for (const drift::Clip &adjustment : track.clips) {
            if (adjustment.adjustmentKind == kind && adjustment.linkedClipId == clipId)
                return &adjustment;
        }
    }
    return nullptr;
}

QList<drift::Effect> videoEffectsOf(const drift::Project &project, const drift::Clip &clip)
{
    const drift::Clip *host =
        adjustmentFor(project, clip.id, drift::AdjustmentKind::VideoEffects);
    return host ? host->effects : clip.effects;
}

QList<drift::Effect> audioEffectsOf(const drift::Project &project, const drift::Clip &clip)
{
    const drift::Clip *host =
        adjustmentFor(project, clip.id, drift::AdjustmentKind::AudioEffects);
    return host ? host->audioEffects : clip.audioEffects;
}

// Adding an effect inserts a lane track, so a literal track index written before that no longer
// points where it did. This finds the nth track that actually carries media.
int mediaTrackIndex(const drift::Project &project, int nth)
{
    int seen = 0;
    for (int i = 0; i < project.tracks().size(); ++i) {
        if (project.tracks().at(i).isAdjustment())
            continue;
        if (seen++ == nth)
            return i;
    }
    return -1;
}

const drift::Clip &mediaClip(const drift::Project &project, int trackNth, int clipIndex)
{
    return project.tracks().at(mediaTrackIndex(project, trackNth)).clips.at(clipIndex);
}


bool writeSimpleZipForTest(const QString &outPath, const QList<QPair<QString, QByteArray>> &files)
{
    QFile out(outPath);
    if (!out.open(QIODevice::WriteOnly))
        return false;

    struct EntryRecord {
        QString name;
        quint32 crc = 0;
        quint32 size = 0;
        quint32 localOffset = 0;
    };
    QList<EntryRecord> records;

    for (const auto &file : files) {
        EntryRecord rec;
        rec.name = file.first;
        rec.size = static_cast<quint32>(file.second.size());
        rec.crc = crc32(0L, reinterpret_cast<const Bytef *>(file.second.constData()), rec.size);
        rec.localOffset = static_cast<quint32>(out.pos());

        const QByteArray nameBytes = rec.name.toUtf8();
        const quint16 nameLen = static_cast<quint16>(nameBytes.size());

        QByteArray header(30, 0);
        header[0] = 0x50; header[1] = 0x4b; header[2] = 0x03; header[3] = 0x04;
        header[4] = 20; header[5] = 0;
        header[6] = 0; header[7] = 0;
        header[8] = 0; header[9] = 0;
        header[10] = 0; header[11] = 0;
        header[12] = 0; header[13] = 0;
        header[14] = rec.crc & 0xff;
        header[15] = (rec.crc >> 8) & 0xff;
        header[16] = (rec.crc >> 16) & 0xff;
        header[17] = (rec.crc >> 24) & 0xff;
        header[18] = rec.size & 0xff;
        header[19] = (rec.size >> 8) & 0xff;
        header[20] = (rec.size >> 16) & 0xff;
        header[21] = (rec.size >> 24) & 0xff;
        header[22] = rec.size & 0xff;
        header[23] = (rec.size >> 8) & 0xff;
        header[24] = (rec.size >> 16) & 0xff;
        header[25] = (rec.size >> 24) & 0xff;
        header[26] = nameLen & 0xff;
        header[27] = (nameLen >> 8) & 0xff;
        header[28] = 0; header[29] = 0;

        out.write(header);
        out.write(nameBytes);
        out.write(file.second);

        records.append(rec);
    }

    const quint32 cdOffset = static_cast<quint32>(out.pos());
    QByteArray cd;

    for (const auto &rec : records) {
        const QByteArray nameBytes = rec.name.toUtf8();
        const quint16 nameLen = static_cast<quint16>(nameBytes.size());

        QByteArray cdh(46, 0);
        cdh[0] = 0x50; cdh[1] = 0x4b; cdh[2] = 0x01; cdh[3] = 0x02;
        cdh[4] = 20; cdh[5] = 0;
        cdh[6] = 20; cdh[7] = 0;
        cdh[8] = 0; cdh[9] = 0;
        cdh[10] = 0; cdh[11] = 0;
        cdh[12] = 0; cdh[13] = 0;
        cdh[14] = 0; cdh[15] = 0;
        cdh[16] = rec.crc & 0xff;
        cdh[17] = (rec.crc >> 8) & 0xff;
        cdh[18] = (rec.crc >> 16) & 0xff;
        cdh[19] = (rec.crc >> 24) & 0xff;
        cdh[20] = rec.size & 0xff;
        cdh[21] = (rec.size >> 8) & 0xff;
        cdh[22] = (rec.size >> 16) & 0xff;
        cdh[23] = (rec.size >> 24) & 0xff;
        cdh[24] = rec.size & 0xff;
        cdh[25] = (rec.size >> 8) & 0xff;
        cdh[26] = (rec.size >> 16) & 0xff;
        cdh[27] = (rec.size >> 24) & 0xff;
        cdh[28] = nameLen & 0xff;
        cdh[29] = (nameLen >> 8) & 0xff;
        cdh[30] = 0; cdh[31] = 0;
        cdh[32] = 0; cdh[33] = 0;
        cdh[34] = 0; cdh[35] = 0;
        cdh[36] = 0; cdh[37] = 0;
        cdh[38] = 0; cdh[39] = 0; cdh[40] = 0; cdh[41] = 0;
        cdh[42] = rec.localOffset & 0xff;
        cdh[43] = (rec.localOffset >> 8) & 0xff;
        cdh[44] = (rec.localOffset >> 16) & 0xff;
        cdh[45] = (rec.localOffset >> 24) & 0xff;

        cd.append(cdh);
        cd.append(nameBytes);
    }

    const quint32 cdSize = static_cast<quint32>(cd.size());
    out.write(cd);

    QByteArray eocd(22, 0);
    eocd[0] = 0x50; eocd[1] = 0x4b; eocd[2] = 0x05; eocd[3] = 0x06;
    eocd[4] = 0; eocd[5] = 0;
    eocd[6] = 0; eocd[7] = 0;
    const quint16 recCount = static_cast<quint16>(records.size());
    eocd[8] = recCount & 0xff;
    eocd[9] = (recCount >> 8) & 0xff;
    eocd[10] = recCount & 0xff;
    eocd[11] = (recCount >> 8) & 0xff;
    eocd[12] = cdSize & 0xff;
    eocd[13] = (cdSize >> 8) & 0xff;
    eocd[14] = (cdSize >> 16) & 0xff;
    eocd[15] = (cdSize >> 24) & 0xff;
    eocd[16] = cdOffset & 0xff;
    eocd[17] = (cdOffset >> 8) & 0xff;
    eocd[18] = (cdOffset >> 16) & 0xff;
    eocd[19] = (cdOffset >> 24) & 0xff;
    eocd[20] = 0; eocd[21] = 0;

    out.write(eocd);
    return true;
}
} // namespace

// A .sog is a model by name; .ply, .zip and meta.json only when their content says Gaussian splat,
// so a plain zip or a mesh PLY stays out of the model kind.
void EditorStateTest::splatInputsAreModelPaths()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    auto write = [&](const char *name, const QByteArray &bytes) {
        const QString path = dir.filePath(QLatin1String(name));
        QFile f(path);
        if (f.open(QIODevice::WriteOnly))
            f.write(bytes);
        return path;
    };

    QVERIFY(AssetLibrary::isModelPath(QStringLiteral("scene.glb")));
    QVERIFY(AssetLibrary::isModelPath(QStringLiteral("scene.SOG")));
    QVERIFY(AssetLibrary::isMediaPath(QStringLiteral("scene.sog")));
    QVERIFY(AssetLibrary::isModelPath(write("splat.ply",
        "ply\nformat binary_little_endian 1.0\nelement vertex 1\nproperty float x\nproperty float y\n"
        "property float z\nproperty float f_dc_0\nproperty float f_dc_1\nproperty float f_dc_2\n"
        "property float opacity\nproperty float scale_0\nproperty float scale_1\nproperty float scale_2\n"
        "property float rot_0\nproperty float rot_1\nproperty float rot_2\nproperty float rot_3\n"
        "end_header\n")));
    QVERIFY(!AssetLibrary::isModelPath(write("mesh.ply",
        "ply\nformat ascii 1.0\nelement vertex 1\nproperty float x\nproperty float y\n"
        "property float z\nelement face 0\nproperty list uchar int vertex_indices\nend_header\n")));

    const QString bundle = dir.filePath(QStringLiteral("bundle.zip"));
    QVERIFY(writeSimpleZipForTest(bundle, {{QStringLiteral("meta.json"), "{}"}}));
    QVERIFY(AssetLibrary::isModelPath(bundle));
    QVERIFY(AssetLibrary::isMediaPath(bundle));
    const QString plain = dir.filePath(QStringLiteral("plain.zip"));
    QVERIFY(writeSimpleZipForTest(plain, {{QStringLiteral("readme.txt"), "hi"}}));
    QVERIFY(!AssetLibrary::isModelPath(plain));
    QVERIFY(!AssetLibrary::isMediaPath(plain));
    QVERIFY(!AssetLibrary::isModelPath(QStringLiteral("missing.zip")));
}

void EditorStateTest::mogrtImportIntoExistingProject()
{
    AssetLibrary library;
    AppController state(&library);

    // Add an initial text clip at 0
    state.addTextClip(QStringLiteral("Existing Scene"), 0.0);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString mogrtPath = dir.filePath(QStringLiteral("overlay.mogrt"));

    const QByteArray defJson = QByteArray(
        "{\n"
        "  \"name\": \"Overlay Title\",\n"
        "  \"sequence\": {\n"
        "    \"duration\": 2.5\n"
        "  },\n"
        "  \"properties\": [\n"
        "    {\n"
        "      \"name\": \"Title\",\n"
        "      \"type\": \"text\",\n"
        "      \"value\": \"Chapter 2\"\n"
        "    }\n"
        "  ]\n"
        "}");

    const QList<QPair<QString, QByteArray>> files = {
        {QStringLiteral("definition.json"), defJson}
    };
    QVERIFY(writeSimpleZipForTest(mogrtPath, files));

    // Place playhead at 5.0 seconds (5,000,000 us)
    state.setPlayheadUs(5000000LL);

    // Import into existing project
    QSignalSpy imported(state.interchange(), &InterchangeController::importFinished);
    state.interchange()->analyze(QUrl::fromLocalFile(mogrtPath));
    QTRY_VERIFY(!state.interchange()->busy());
    QVERIFY(state.interchange()->analysis().ok);
    state.interchange()->importAnalyzed();
    QTRY_COMPARE(imported.count(), 1);
    QVERIFY(imported.first().first().toBool());

    // Existing clip at 0 should be intact
    bool foundExisting = false;
    bool foundImported = false;
    for (const auto &track : state.project()->tracks()) {
        for (const auto &clip : track.clips) {
            if (clip.textContent == QStringLiteral("Existing Scene")) {
                foundExisting = true;
                QCOMPARE(clip.timelineStart, 0LL);
            }
            if (clip.textContent == QStringLiteral("Chapter 2")) {
                foundImported = true;
                QCOMPARE(clip.timelineStart, 5000000LL);
                QCOMPARE(clip.timelineDuration, 2500000LL);
            }
        }
    }

    QVERIFY(foundExisting);
    QVERIFY(foundImported);
}

void EditorStateTest::interchangeEntryPointsAndImport()
{
    AssetLibrary library;
    AppController state(&library);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString otioPath = dir.filePath(QStringLiteral("cut.otio"));
    QFile file(otioPath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(R"({
      "OTIO_SCHEMA": "Timeline.1", "name": "t",
      "tracks": {"OTIO_SCHEMA": "Stack.1", "children": [
        {"OTIO_SCHEMA": "Track.1", "kind": "Video", "children": [
          {"OTIO_SCHEMA": "Clip.1", "name": "c",
           "source_range": {"start_time": {"value": 0, "rate": 24}, "duration": {"value": 24, "rate": 24}},
           "effects": [{"OTIO_SCHEMA": "Effect.1", "name": "Blur"}],
           "media_reference": {"OTIO_SCHEMA": "ExternalReference.1", "target_url": "/tmp/x.mp4"}},
          {"OTIO_SCHEMA": "Transition.1", "name": "Dissolve"}
        ]}
      ]}
    })");
    file.close();

    QSignalSpy loadSpy(state.projectFile(), &ProjectFileController::projectLoadFinished);
    state.projectFile()->loadProject(QUrl::fromLocalFile(otioPath));
    QCOMPARE(loadSpy.count(), 1);
    QVERIFY(!loadSpy.first().at(0).toBool());
    QVERIFY(loadSpy.first().at(1).toString().contains(QStringLiteral("Import/Export")));

    InterchangeController *interchange = state.interchange();
    QVERIFY(!interchange->formats().isEmpty());
    interchange->analyze(QUrl::fromLocalFile(otioPath));
    QTRY_VERIFY(!interchange->busy());
    const drift::InterchangeAnalysis analysis = interchange->analysis();
    QVERIFY(analysis.ok);
    QCOMPARE(analysis.formatId, QStringLiteral("otio"));
    QCOMPARE(analysis.clips, 1);
    QVERIFY(!analysis.issues.isEmpty());
    QCOMPARE(analysis.issues.first().severity, QStringLiteral("dropped"));

    QSignalSpy imported(interchange, &InterchangeController::importFinished);
    interchange->importAnalyzed();
    QTRY_COMPARE(imported.count(), 1);
    QVERIFY(imported.first().first().toBool());
    int clips = 0;
    for (const auto &track : state.project()->tracks())
        clips += track.clips.size();
    QCOMPARE(clips, 1);
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    QVERIFY(state.projectFile()->currentProjectPath().isEmpty());
}

// resetToDefaultTimeline() only clears the tracks, so New Project used to keep the asset pool,
// name, canvas size, bookmarks and work area of the project it replaced.
void EditorStateTest::newProjectClearsEverything()
{
    AssetLibrary library;
    AppController state(&library);

    drift::MediaAsset asset;
    asset.name = QStringLiteral("clip.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/nonexistent/clip.mp4");
    asset.durationUs = drift::secondsToUs(5.0);
    state.project()->addAsset(asset);
    library.syncToProject();
    QCOMPARE(library.count(), 1);

    state.addTextClip(QStringLiteral("Old"), 0.0);
    state.addBookmark(2.0, QStringLiteral("Mark"));
    state.setPlayheadSeconds(1.0);
    state.markWorkAreaIn();
    state.setPlayheadSeconds(3.0);
    state.markWorkAreaOut();
    state.projectFile()->setProjectMetadata(QStringLiteral("Old project"), QStringLiteral("Ada"),
                             QStringLiteral("Notes"));
    state.projectFile()->setProjectSetup(1080, 1920, 60);
    state.setMediaGridMode(false);
    QVERIFY(state.workAreaActive());
    QVERIFY(state.projectFile()->hasUnsavedChanges());

    state.projectFile()->newProject();

    QCOMPARE(library.count(), 0);
    QVERIFY(state.project()->assets().isEmpty());
    QVERIFY(state.project()->assetOrder().isEmpty());
    QCOMPARE(state.projectFile()->projectName(), QStringLiteral("Untitled Project"));
    QCOMPARE(state.projectFile()->projectMetadata().description, QString());
    QCOMPARE(state.bookmarks().size(), 0);
    QVERIFY(!state.workAreaActive());
    QCOMPARE(state.projectFile()->projectWidth(), 1920);
    QCOMPARE(state.projectFile()->projectHeight(), 1080);
    QCOMPARE(state.projectFile()->projectFps(), 30);
    QCOMPARE(state.tracks().size(), 1);
    QCOMPARE(state.tracks().at(0).type,
             QStringLiteral("video"));
    QVERIFY(state.project()->tracks().at(0).clips.isEmpty());
    QCOMPARE(state.mediaGridMode(), true);
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QVERIFY(!state.undoAvailable());
}

// Answering the first-run layout chooser is the project taking its initial shape, not an edit, so
// it must not leave a brand-new project dirty with an undo step.
void EditorStateTest::projectSetupOnPristineProjectStaysClean()
{
    AssetLibrary library;
    AppController state(&library);

    state.projectFile()->setProjectSetup(1080, 1920, 60);

    QCOMPARE(state.projectFile()->projectWidth(), 1080);
    QCOMPARE(state.projectFile()->projectHeight(), 1920);
    QCOMPARE(state.projectFile()->projectFps(), 60);
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QVERIFY(!state.undoAvailable());

    // Once there is something to undo back to, it is a real edit again.
    state.addTextClip(QStringLiteral("Titled"), 0.0);
    state.projectFile()->setProjectSetup(1920, 1080, 30);
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(state.projectFile()->projectWidth(), 1080);
    QCOMPARE(state.projectFile()->projectHeight(), 1920);
}

// The preview canvas takes its shape from these properties, so a size that changes unannounced
// leaves the frame letterboxed in a canvas of the old shape.
void EditorStateTest::projectSetupAnnouncesEveryChange()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Titled"), 0.0);
    QSignalSpy spy(state.projectFile(), &ProjectFileController::projectSetupChanged);

    state.projectFile()->setProjectSetup(1920, 1200, 30);
    QCOMPARE(spy.count(), 1);
    state.addTextClip(QStringLiteral("Another"), 5.0);
    QCOMPARE(spy.count(), 1);
    state.undo();
    state.undo();
    QCOMPARE(state.projectFile()->projectHeight(), 1080);
    QCOMPARE(spy.count(), 2);
    state.projectFile()->setProjectFps(60);
    QCOMPARE(spy.count(), 3);
    state.projectFile()->newProject();
    QCOMPARE(state.projectFile()->projectFps(), 30);
    QCOMPARE(spy.count(), 4);
}

void EditorStateTest::projectFpsCanChangeAfterSetup()
{
    AssetLibrary library;
    AppController state(&library);

    QCOMPARE(state.projectFile()->projectFps(), 30);
    QCOMPARE(state.projectFile()->projectWidth(), 1920);
    QCOMPARE(state.projectFile()->projectHeight(), 1080);

    state.projectFile()->setProjectFps(60);
    QCOMPARE(state.projectFile()->projectFps(), 60);
    QCOMPARE(state.projectFile()->projectWidth(), 1920);
    QCOMPARE(state.projectFile()->projectHeight(), 1080);

    state.projectFile()->setProjectFps(0);
    QCOMPARE(state.projectFile()->projectFps(), 1);
    state.projectFile()->setProjectFps(999);
    QCOMPARE(state.projectFile()->projectFps(), 240);
    state.projectFile()->setProjectFps(24);
    QCOMPARE(state.projectFile()->projectFps(), 24);
}

// The picker offers a backend only when its device opens here, and a mode naming one
// this machine lacks has to fall back to Auto rather than to a choice that would never
// engage — settings outlive the GPU they were written on.
void EditorStateTest::decodeModePickerListsOnlyWorkingBackends()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("preview/decodeMode"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    QSettings().remove(QStringLiteral("preview/decodeMode"));

    AssetLibrary library;
    AppController state(&library);
    PlaybackEngine *playback = state.playback();

    const QList<drift::DecodeModeOption> modes = playback->decodeModes();
    QVERIFY(modes.size() >= 2);
    QCOMPARE(modes.at(0).id, QStringLiteral("auto"));
    QCOMPARE(modes.at(1).id, QStringLiteral("software"));

    QStringList hardwareIds;
    for (qsizetype i = 2; i < modes.size(); ++i) {
        const drift::DecodeModeOption &row = modes.at(i);
        QVERIFY(row.id.startsWith(QStringLiteral("hw:")));
        QVERIFY(!row.label.isEmpty());
        hardwareIds.append(row.id);
    }
    QCOMPARE(hardwareIds.size(), drift::hwaccel::availableDecodeBackends().size());

    QCOMPARE(playback->decodeMode(), QStringLiteral("auto"));

    playback->setDecodeMode(QStringLiteral("software"));
    QCOMPARE(playback->decodeMode(), QStringLiteral("software"));

    playback->setDecodeMode(QStringLiteral("hw:nosuchgpu"));
    QCOMPARE(playback->decodeMode(), QStringLiteral("auto"));

    // The previous two-state value resolves to whichever backend the probe would pick.
    playback->setDecodeMode(QStringLiteral("hardware"));
    QCOMPARE(playback->decodeMode(),
             hardwareIds.isEmpty() ? QStringLiteral("auto") : hardwareIds.first());

    for (const QString &id : std::as_const(hardwareIds)) {
        playback->setDecodeMode(id);
        QCOMPARE(playback->decodeMode(), id);
    }
}

// NVDEC while OpenGL draws on the integrated GPU: the row still has to be offered — the user
// may want it for a codec the iGPU cannot decode — but it has to carry the flag and the
// sentence the picker's warning glyph and its confirm dialog both read.
void EditorStateTest::decodeModePickerMarksOffGpuBackends()
{
    const QString liveVendor = drift::hwaccel::renderVendor();
    const auto restore = qScopeGuard([liveVendor] { drift::hwaccel::setRenderVendor(liveVendor); });
    drift::hwaccel::setRenderVendor(QStringLiteral("Intel"));

    AssetLibrary library;
    AppController state(&library);
    PlaybackEngine *playback = state.playback();

    const QList<drift::DecodeModeOption> modes = playback->decodeModes();
    QVERIFY(modes.size() >= 2);
    // Auto and Software decode wherever they land; neither can be on the wrong GPU.
    QVERIFY(!modes.at(0).warn);
    QVERIFY(!modes.at(1).warn);

    for (qsizetype i = 2; i < modes.size(); ++i) {
        const drift::DecodeModeOption &row = modes.at(i);
        // NVDEC is the one backend bound to a vendor, so on an Intel renderer it is the one
        // that must warn — and every warning has to come with something to show the user.
        QCOMPARE(row.warn, row.id == QStringLiteral("hw:nvdec"));
        QCOMPARE(row.note.isEmpty(), !row.warn);
    }
}

void EditorStateTest::darkModePreferencePersistsAcrossSessions()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("ui/darkMode"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    QSettings().remove(QStringLiteral("ui/darkMode"));

    AssetLibrary library;
    {
        AppController state(&library);
        // Never toggled: no override, so the UI is free to follow the OS scheme.
        QVERIFY(!state.preferences()->darkModeOverridden());

        QSignalSpy spy(state.preferences(), &PreferencesController::darkModePreferenceChanged);
        state.preferences()->setDarkModePreference(false);
        QCOMPARE(spy.count(), 1);
        QVERIFY(state.preferences()->darkModeOverridden());
        QCOMPARE(state.preferences()->darkModePreferred(), false);
    }

    AppController relaunched(&library);
    QVERIFY(relaunched.preferences()->darkModeOverridden());
    QCOMPARE(relaunched.preferences()->darkModePreferred(), false);
}

void EditorStateTest::uiScalePersistsAcrossSessions()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    const QByteArray previousScale = qgetenv("QT_SCALE_FACTOR");
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("ui/scale"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
        if (previousScale.isNull())
            qunsetenv("QT_SCALE_FACTOR");
        else
            qputenv("QT_SCALE_FACTOR", previousScale);
    });
    QSettings().remove(QStringLiteral("ui/scale"));

    AssetLibrary library;
    {
        AppController state(&library);
        QCOMPARE(state.preferences()->uiScale(), 1.0);

        QSignalSpy spy(state.preferences(), &PreferencesController::uiScaleChanged);
        state.preferences()->setUiScale(1.3);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(state.preferences()->uiScale(), 1.25);

        state.preferences()->setUiScale(9.0);
        QCOMPARE(state.preferences()->uiScale(), 2.0);
        state.preferences()->setUiScale(0.1);
        QCOMPARE(state.preferences()->uiScale(), 0.75);
        state.preferences()->setUiScale(0.0);
        QCOMPARE(state.preferences()->uiScale(), 0.0);
        QCOMPARE(QSettings().value(QStringLiteral("ui/scale")).toDouble(), 0.0);
        state.preferences()->setUiScale(0.82);
        QCOMPARE(state.preferences()->uiScale(), 0.8);
        state.preferences()->setUiScale(1.0);
        QCOMPARE(state.preferences()->uiScale(), 1.0);
        QVERIFY(!QSettings().contains(QStringLiteral("ui/scale")));

        state.preferences()->setUiScale(1.5);
        QCOMPARE(state.preferences()->uiScale(), 1.5);
    }

    AppController relaunched(&library);
    QCOMPARE(relaunched.preferences()->uiScale(), 1.5);

    qunsetenv("QT_SCALE_FACTOR");
    PreferencesController::applyStoredUiScale();
    QCOMPARE(qgetenv("QT_SCALE_FACTOR"), QByteArray("1.5"));

    qputenv("QT_SCALE_FACTOR", "3");
    PreferencesController::applyStoredUiScale();
    QCOMPARE(qgetenv("QT_SCALE_FACTOR"), QByteArray("3"));
}

void EditorStateTest::uiLanguagePersistsAcrossSessions()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTest"));
    const auto restore = qScopeGuard([&] {
        QSettings settings;
        settings.remove(QStringLiteral("ui/language"));
        settings.remove(QStringLiteral("ui/languageChosen"));
        settings.remove(QStringLiteral("lastSessionPath"));
        settings.remove(QStringLiteral("recentProjects"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    {
        QSettings settings;
        settings.remove(QStringLiteral("ui/language"));
        settings.remove(QStringLiteral("ui/languageChosen"));
        settings.remove(QStringLiteral("lastSessionPath"));
        settings.remove(QStringLiteral("recentProjects"));
    }

    AssetLibrary library;
    {
        AppController state(&library);
        // Brand-new install: no session history, so the first-launch chooser should ask.
        QVERIFY(state.preferences()->needsUiLanguagePrompt());
        QCOMPARE(state.preferences()->uiLanguage(), QString());

        QSignalSpy spy(state.preferences(), &PreferencesController::uiLanguageChanged);
        state.preferences()->chooseUiLanguage(QStringLiteral("en"));
        QVERIFY(spy.count() >= 1);
        QCOMPARE(state.preferences()->uiLanguage(), QStringLiteral("en"));
        QVERIFY(!state.preferences()->needsUiLanguagePrompt());
        QCOMPARE(QSettings().value(QStringLiteral("ui/language")).toString(), QStringLiteral("en"));
        QVERIFY(QSettings().value(QStringLiteral("ui/languageChosen")).toBool());
    }

    {
        AppController relaunched(&library);
        QCOMPARE(relaunched.preferences()->uiLanguage(), QStringLiteral("en"));
        QVERIFY(!relaunched.preferences()->needsUiLanguagePrompt());

        relaunched.preferences()->setUiLanguage(QStringLiteral("es"));
        QCOMPARE(relaunched.preferences()->uiLanguage(), QStringLiteral("es"));
    }

    AppController afterSettingsChange(&library);
    QCOMPARE(afterSettingsChange.preferences()->uiLanguage(), QStringLiteral("es"));
    QVERIFY(!afterSettingsChange.preferences()->needsUiLanguagePrompt());

    {
        QSettings settings;
        settings.remove(QStringLiteral("ui/language"));
        settings.remove(QStringLiteral("ui/languageChosen"));
        settings.setValue(QStringLiteral("lastSessionPath"), QStringLiteral("/tmp/used.drift"));
    }
    AppController returningUser(&library);
    QVERIFY(!returningUser.preferences()->needsUiLanguagePrompt());
}

void EditorStateTest::invertTimelineScrollPersistsAcrossSessions()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("timeline/invertScroll"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    QSettings().remove(QStringLiteral("timeline/invertScroll"));

    AssetLibrary library;
    {
        AppController state(&library);
        QVERIFY(!state.preferences()->invertTimelineScroll());

        QSignalSpy spy(state.preferences(), &PreferencesController::invertTimelineScrollChanged);
        state.preferences()->setInvertTimelineScroll(true);
        QCOMPARE(spy.count(), 1);
        QVERIFY(state.preferences()->invertTimelineScroll());
        state.preferences()->setInvertTimelineScroll(true);
        QCOMPARE(spy.count(), 1);
    }

    AppController relaunched(&library);
    QVERIFY(relaunched.preferences()->invertTimelineScroll());
}

void EditorStateTest::fitSourceFrameToStraightenInvokable()
{
    AssetLibrary library;
    AppController state(&library);
    const QRectF fit = state.fitSourceFrameToStraighten(0, 0, 1, 1, 5, 1920, 1080);
    const QRectF expected = drift::fitCropInsideRotation(QRectF(0, 0, 1, 1), 5, 1920, 1080);
    QVERIFY(expected.width() < 1.0);
    QCOMPARE(fit.x(), expected.x());
    QCOMPARE(fit.y(), expected.y());
    QCOMPARE(fit.width(), expected.width());
    QCOMPARE(fit.height(), expected.height());

    // Unknown source size: the box comes back unchanged.
    const QRectF same = state.fitSourceFrameToStraighten(0.1, 0.2, 0.5, 0.5, 5, 0, 0);
    QCOMPARE(same.x(), 0.1);
    QCOMPARE(same.height(), 0.5);
}

void EditorStateTest::exportFrameRatePersistsAcrossSessions()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("export"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    QSettings().remove(QStringLiteral("export"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString outPath = dir.filePath(QStringLiteral("out.mp4"));

    AssetLibrary library;
    {
        AppController state(&library);
        QVERIFY(!state.hasLastExportSettings());

        // The default entry follows the project rather than pinning a rate.
        const QList<drift::ExportFrameRateOption> options = state.exportFrameRateOptions();
        QVERIFY(!options.isEmpty());
        QCOMPARE(options.first().id, QStringLiteral("project"));
        QCOMPARE(options.first().fpsNum, 0);

        drift::ExportOptions settings;
        settings.scaleId = QStringLiteral("source");
        settings.videoCodecId = QStringLiteral("h264");
        settings.audioCodecId = QStringLiteral("aac");
        settings.fpsNum = 30000;
        settings.fpsDen = 1001;

        // The choice is remembered before any encoding starts, so an empty timeline
        // still exercises the write path without needing an encoder.
        QSignalSpy finished(&state, &AppController::exportFinished);
        state.exportWithSettings(QUrl::fromLocalFile(outPath), settings);
        // Must not outlive the worker: it captures `state`.
        QVERIFY(finished.wait(15000));
    }

    AppController relaunched(&library);
    const drift::ExportOptions remembered = relaunched.lastExportSettings();
    QCOMPARE(remembered.fpsNum, 30000);
    QCOMPARE(remembered.fpsDen, 1001);
    QCOMPARE(relaunched.lastExportFolder(), dir.path());
}

// #61: the export progress dialog said "Exporting video" for an audio-only export. It reads
// exportAudioOnly, set when the export starts.
void EditorStateTest::exportAudioOnlyIsExposedWhileExporting()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("export"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    QSettings().remove(QStringLiteral("export"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AssetLibrary library;
    AppController state(&library);
    QVERIFY(!state.exportAudioOnly());

    // What the property says at the moment the export starts, for each kind of export.
    QList<bool> seenAtStart;
    connect(&state, &AppController::exportInProgressChanged, &state, [&] {
        if (state.exportInProgress())
            seenAtStart.append(state.exportAudioOnly());
    });

    // Audio only, a video, then a GIF with audioOnly also set (a GIF wins, as in the exporter).
    const QList<QPair<bool, bool>> kinds{{true, false}, {false, false}, {true, true}};
    for (const auto &[audioOnly, gif] : kinds) {
        drift::ExportOptions settings;
        settings.audioOnly = audioOnly;
        settings.gifExport = gif;
        settings.videoCodecId = QStringLiteral("h264");
        settings.audioCodecId = QStringLiteral("aac");
        const QString name = gif ? QStringLiteral("out.gif") : audioOnly ? QStringLiteral("out.m4a") : QStringLiteral("out.mp4");
        QSignalSpy finished(&state, &AppController::exportFinished);
        state.exportWithSettings(QUrl::fromLocalFile(dir.filePath(name)), settings);
        // Must not outlive the worker: it captures `state`.
        QVERIFY(finished.wait(15000));
    }
    QCOMPARE(seenAtStart, (QList<bool>{true, false, false}));
}

void EditorStateTest::completedExportTracksOnlyTheCurrentFile()
{
    const QString historyKey = QStringLiteral("exports/history");
    const QVariant history = QSettings().value(historyKey);
    const auto restoreHistory = qScopeGuard([&] {
        if (history.isValid())
            QSettings().setValue(historyKey, history);
        else
            QSettings().remove(historyKey);
    });
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AssetLibrary library;
    AppController state(&library);
    state.projectFile()->setProjectSetup(320, 180, 15);
    state.addTextClip(QStringLiteral("Export result"), 0.0);
    drift::ExportOptions settings;
    settings.gifExport = true;
    settings.useBakes = false;

    QVERIFY(state.lastLocalExport().isEmpty());
    const QUrl output = QUrl::fromLocalFile(dir.filePath(QStringLiteral("finished export.gif")));
    QSignalSpy finished(&state, &AppController::exportFinished);
    state.exportWithSettings(output, settings, false);
    QVERIFY(state.exportInProgress());
    QVERIFY(state.lastLocalExport().isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 15000);
    QVERIFY(finished.at(0).at(0).toBool());
    QVERIFY(QFileInfo::exists(output.toLocalFile()));
#if defined(Q_OS_ANDROID) || defined(Q_OS_WASM)
    QVERIFY(state.lastLocalExport().isEmpty());
#else
    QCOMPARE(state.lastLocalExport(), output);
#endif

    const QUrl failed = QUrl::fromLocalFile(dir.filePath(QStringLiteral("missing/export.gif")));
    state.exportWithSettings(failed, settings, false);
    QVERIFY(state.lastLocalExport().isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, 15000);
    QVERIFY(!finished.at(1).at(0).toBool());
    QVERIFY(state.lastLocalExport().isEmpty());
}

void EditorStateTest::exportCurrentFrameWritesProjectResolutionPng()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("export/lastFolder"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString outPath = dir.filePath(QStringLiteral("current-frame.png"));

    AssetLibrary library;
    AppController state(&library);
    state.projectFile()->setProjectSetup(320, 180, 30);
    state.setPlayheadSeconds(1.25);

    QSignalSpy busyChanged(&state, &AppController::imageExportInProgressChanged);
    QSignalSpy finished(&state, &AppController::imageExportFinished);
    state.exportCurrentFrame(QUrl::fromLocalFile(outPath));

    QVERIFY(state.imageExportInProgress());
    QCOMPARE(busyChanged.count(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 15000);
    QVERIFY(finished.at(0).at(0).toBool());
    QVERIFY(!state.imageExportInProgress());
    QCOMPARE(busyChanged.count(), 2);

    const QImage exported(outPath);
    QVERIFY(!exported.isNull());
    QCOMPARE(exported.size(), QSize(320, 180));
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
}

// A real relaunch re-parses the INI and every value comes back a QString. QML reads
// this map directly, and JavaScript treats the string "false" as truthy — so an
// untyped audioOnly opened the export dialog in audio mode on every launch after
// the first. Writing strings here reproduces that round-trip without a second
// process (same-process QSettings would otherwise serve typed values from cache).
void EditorStateTest::lastExportSettingsNormalisesStringTypedValues()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("export"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });

    {
        QSettings store;
        store.remove(QStringLiteral("export"));
        store.beginGroup(QStringLiteral("export"));
        store.setValue(QStringLiteral("scaleId"), QStringLiteral("source"));
        store.setValue(QStringLiteral("videoCodecId"), QStringLiteral("h264"));
        store.setValue(QStringLiteral("audioOnly"), QStringLiteral("false"));
        store.setValue(QStringLiteral("fpsNum"), QStringLiteral("30000"));
        store.setValue(QStringLiteral("fpsDen"), QStringLiteral("1001"));
        store.setValue(QStringLiteral("crf"), QStringLiteral("23"));
        store.endGroup();
    }

    AssetLibrary library;
    AppController state(&library);
    const drift::ExportOptions remembered = state.lastExportSettings();

    // The stored strings come back as the field types QML branches on.
    QCOMPARE(remembered.audioOnly, false);
    QCOMPARE(remembered.fpsNum, 30000);
    QCOMPARE(remembered.fpsDen, 1001);
    QCOMPARE(remembered.crf, 23);
}

void EditorStateTest::textRoleEditRoundTrip()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    QVERIFY(track >= 0);

    state.patchTextStyle(track, clip, QVariantMap{{"accent", QVariantMap{{"rule", QStringLiteral("firstWord")},
                                                                       {"colorEnabled", true}}}});
    const QList<drift::TextRoleStyleView> before = state.textRoleStyles(track, clip);
    QCOMPARE(before.size(), 5);
    QCOMPARE(before.at(2).colorEnabled, true);

    state.setTextRoleKey(track, clip, 3,
                         QVariantMap{{"scale", 1.5}, {"italic", 1}, {"emphasisAnimation", QStringLiteral("pop-overshoot")},
                                     {"color", QStringLiteral("#ff112233")}, {"colorEnabled", true},
                                     {"highlight", QVariantMap{{"enabled", true}, {"padding", 9.0}}},
                                     {"underline", QVariantMap{{"enabled", true}, {"sweep", true}}}});
    auto styleNow = [&]() { return state.project()->tracks().at(track).clips.at(clip).textStyle; };
    drift::TextStyle s = styleNow();
    QCOMPARE(s.roles.size(), 5);
    QCOMPARE(s.roles.at(3).scale, 1.5);
    QCOMPARE(s.roles.at(3).italic, 1);
    QCOMPARE(s.roles.at(3).color, QColor(0x11, 0x22, 0x33));
    QCOMPARE(s.roles.at(3).emphasisAnimation, QStringLiteral("pop-overshoot"));
    QVERIFY(s.roles.at(3).highlight.enabled);
    QCOMPARE(s.roles.at(3).highlight.padding, 9.0);
    QVERIFY(s.roles.at(3).underline.enabled);
    QVERIFY(s.roles.at(3).underline.sweep);
    QVERIFY(s.roles.at(2).colorEnabled);

    state.undo();
    s = styleNow();
    QVERIFY(s.roles.isEmpty());
}

void EditorStateTest::textStyleBlendModeKeyframesAndEffects()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);

    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    QVERIFY(track >= 0);
    QVERIFY(clip >= 0);

    // Text style: partial update only touches the given keys.
    state.patchTextStyle(track, clip,
                       QVariantMap{{"pixelSize", 120}, {"fontWeight", 300},
                                   {"color", QStringLiteral("#ffff0000")}});
    QVariantMap style = drift::appcontroller_detail::textStyleViewToVariant(state.selectedClipData().textStyle);
    QCOMPARE(style.value(QStringLiteral("pixelSize")).toInt(), 120);
    QCOMPARE(style.value(QStringLiteral("fontWeight")).toInt(), 300);
    QCOMPARE(style.value(QStringLiteral("color")).toString(), QStringLiteral("#ffff0000"));

    // Nested animation maps patch-merge like any other key.
    state.patchTextStyle(track, clip, QVariantMap{{"animIn", QVariantMap{{"kind", QStringLiteral("pop")},
                                                                       {"duration", 0.25}}}});
    style = drift::appcontroller_detail::textStyleViewToVariant(state.selectedClipData().textStyle);
    const QVariantMap animIn = style.value(QStringLiteral("animIn")).toMap();
    QCOMPARE(animIn.value(QStringLiteral("kind")).toString(), QStringLiteral("pop"));
    QCOMPARE(animIn.value(QStringLiteral("duration")).toDouble(), 0.25);
    QCOMPARE(style.value(QStringLiteral("pixelSize")).toInt(), 120); // untouched

    // Presets overwrite the whole style.
    state.applyTextPreset(track, clip, QStringLiteral("title"));
    style = drift::appcontroller_detail::textStyleViewToVariant(state.selectedClipData().textStyle);
    QCOMPARE(style.value(QStringLiteral("pixelSize")).toInt(), 96);
    QCOMPARE(style.value(QStringLiteral("fontWeight")).toInt(), 800);

    // Blend mode.
    state.setClipBlendMode(track, clip, QStringLiteral("multiply"));
    QCOMPARE(state.selectedClipData().blendMode, QStringLiteral("multiply"));

    // Keyframes: add, list, remove.
    state.setClipKeyframe(track, clip, QStringLiteral("opacity"), 0.0, 0.5);
    QList<drift::KeyframePointView> keyframes = state.clipKeyframes(track, clip, QStringLiteral("opacity"));
    QCOMPARE(keyframes.size(), 1);
    QCOMPARE(keyframes.first().value, 0.5);

    // A preview drag announces only the properties it wrote; the full selectedClipData refresh
    // waits for the commit, though a read in between already sees the new value.
    QSignalSpy clipDataSpy(&state, &AppController::selectedClipDataChanged);
    QSignalSpy previewedSpy(&state, &AppController::clipPropertiesPreviewed);
    state.beginPreviewDrag(QStringLiteral("Move clip"));
    state.previewSetClipPosition(track, clip, 100.0, 200.0);
    QCOMPARE(clipDataSpy.count(), 0);
    QCOMPARE(previewedSpy.count(), 1);
    QCOMPARE(previewedSpy.first().at(2).toStringList(),
             QStringList({QStringLiteral("positionX"), QStringLiteral("positionY")}));
    const QList<drift::KeyframePointView> xKeys = state.selectedClipData().keyframes.positionX.points;
    QVERIFY(!xKeys.isEmpty());
    QCOMPARE(xKeys.first().value, 100.0);
    state.commitPreviewDrag();
    QVERIFY(clipDataSpy.count() >= 1);

    state.beginPreviewDrag(QStringLiteral("Resize clip"));
    state.previewSetClipScale(track, clip, 0.5, 0.5);
    state.commitPreviewDrag();
    state.resetClipTransform(track, clip);
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("opacity")).size(), 0);
    // Reset leaves position and scale empty: centred at 100%.
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("positionX")).size(), 0);
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("scaleX")).size(), 0);

    state.removeClipKeyframe(track, clip, QStringLiteral("opacity"), 0.0);
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("opacity")).size(), 0);

    // Effect catalog wiring: add a known effect, tweak its param, remove it.
    const QList<EffectCatalogItem> catalog = state.effectCatalog();
    QVERIFY(!catalog.isEmpty());

    state.addEffect(track, clip, QStringLiteral("adjust.contrast"));
    QList<EffectView> effects = state.selectedClipData().effects;
    QCOMPARE(effects.size(), 1);
    QCOMPARE(state.selectedClipEffects().size(), 1);
    QCOMPARE(effects.first().catalogId, QStringLiteral("adjust.contrast"));

    state.setEffectParam(track, clip, 0, QStringLiteral("contrast"), 2.5);
    effects = state.selectedClipData().effects;
    QCOMPARE(effects.first().params.first().value.toDouble(), 2.5);

    // Preview drag coalesces many slider moves into a single undo step.
    state.beginPreviewDrag(QStringLiteral("Edit effect"));
    state.previewSetEffectParam(track, clip, 0, QStringLiteral("contrast"), 1.2);
    state.previewSetEffectParam(track, clip, 0, QStringLiteral("contrast"), 1.8);
    state.commitPreviewDrag();
    effects = state.selectedClipData().effects;
    QCOMPARE(effects.first().params.first().value.toDouble(), 1.8);
    QVERIFY(state.undoAvailable());
    state.undo();
    effects = state.selectedClipData().effects;
    QCOMPARE(effects.first().params.first().value.toDouble(), 2.5);

    state.removeEffect(track, clip, 0);
    QCOMPARE(state.selectedClipData().effects.size(), 0);
    QCOMPARE(state.selectedClipEffects().size(), 0);
}

void EditorStateTest::effectParamKeyframes()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Animate me"), 0.0);

    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.addEffect(track, clip, QStringLiteral("adjust.contrast"));

    const QString prop = QStringLiteral("fx.0.contrast");

    // Reading a never-keyed param must not mint a track behind the const accessor.
    QCOMPARE(state.clipKeyframes(track, clip, prop).size(), 0);
    QList<EffectParamRow> params = state.selectedClipData().effects.first().params;
    QCOMPARE(params.first().keyframes.points.size(), 0);
    QCOMPARE(params.first().prop, prop);

    // Auto-key off: a slider drag moves the static value without animating the param.
    state.setRecordKeyframes(false);
    state.beginPreviewDrag(QStringLiteral("Edit effect"));
    state.previewSetClipKeyframe(track, clip, prop, 0.0, 1.4);
    state.commitPreviewDrag();
    QCOMPARE(state.clipKeyframes(track, clip, prop).size(), 0);
    params = state.selectedClipData().effects.first().params;
    QCOMPARE(params.first().value.toDouble(), 1.4);

    // The diamond forces a key, and the static value tracks it.
    state.setClipKeyframe(track, clip, prop, 0.0, 0.5);
    state.setClipKeyframe(track, clip, prop, 2.0, 2.5);
    QList<drift::KeyframePointView> keys = state.clipKeyframes(track, clip, prop);
    QCOMPARE(keys.size(), 2);
    QCOMPARE(keys.first().value, 0.5);
    QCOMPARE(keys.last().seconds, 2.0);

    // Easing applies to the key at the playhead, not to the whole track, and is reported
    // back on that key rather than on the track it belongs to.
    state.setPlayheadSeconds(0.0);
    state.setKeyframeInterpolation(track, clip, prop, QStringLiteral("ease"));
    keys = state.clipKeyframes(track, clip, prop);
    QCOMPARE(keys.first().easing,
             QStringLiteral("ease"));
    QVERIFY(!keys.first().custom);
    // The key at 2.0s was not touched, so it keeps the straight-line default.
    QCOMPARE(keys.last().easing,
             QStringLiteral("linear"));

    // Dragging a tangent puts the key into a shape no preset describes.
    state.setKeyframeTangents(track, clip, prop, 0.0, 0.0, 0.0, 0.4, 1.7, false);
    keys = state.clipKeyframes(track, clip, prop);
    QVERIFY(keys.first().custom);
    QVERIFY(std::abs(keys.first().outDx - 0.4) < 1e-6);

    // Hold overrides the tangents when evaluated but does not destroy them, so switching it
    // back off restores the shape the user drew instead of silently flattening it.
    state.setKeyframeHold(track, clip, prop, 0.0, true);
    keys = state.clipKeyframes(track, clip, prop);
    QVERIFY(keys.first().hold);
    QCOMPARE(keys.first().easing,
             QStringLiteral("hold"));

    state.setKeyframeHold(track, clip, prop, 0.0, false);
    keys = state.clipKeyframes(track, clip, prop);
    QVERIFY(!keys.first().hold);
    QVERIFY(std::abs(keys.first().outDx - 0.4) < 1e-6);
    QVERIFY(keys.first().custom);

    state.removeClipKeyframe(track, clip, prop, 2.0);
    QCOMPARE(state.clipKeyframes(track, clip, prop).size(), 1);

    // An out-of-range effect index resolves to nothing rather than crashing.
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("fx.9.contrast")).size(), 0);
}

void EditorStateTest::keyframeRowsListEffectParamsAndChannels()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Rows"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();

    auto findRow = [](const QList<drift::KeyframePropEntry> &rows, const QString &prop) {
        for (const drift::KeyframePropEntry &row : rows) {
            if (row.prop == prop)
                return row;
        }
        return drift::KeyframePropEntry{};
    };

    // A fresh clip offers the transform group, unanimated.
    const QList<drift::KeyframePropEntry> fresh = state.keyframes()->animatableProperties(track, clip);
    const drift::KeyframePropEntry x = findRow(fresh, QStringLiteral("positionX"));
    QCOMPARE(x.group, QStringLiteral("transform"));
    QCOMPARE(x.animated, false);
    QVERIFY(state.keyframes()->animatableProperties(track, 99).isEmpty());

    // An un-keyed effect param is listed under its effect's group, and a colour expands to four channels.
    state.addEffect(track, clip, QStringLiteral("adjust.contrast"));
    state.addEffect(track, clip, QStringLiteral("stylize.vignette"));
    const QList<drift::KeyframePropEntry> rows = state.keyframes()->animatableProperties(track, clip);
    const drift::KeyframePropEntry contrast = findRow(rows, QStringLiteral("fx.0.contrast"));
    QCOMPARE(contrast.group, QStringLiteral("fx.0"));
    QCOMPARE(contrast.kind, QStringLiteral("scalar"));
    QCOMPARE(contrast.animated, false);
    QCOMPARE(contrast.keyProp, QStringLiteral("fx.0.contrast"));

    const drift::KeyframePropEntry color = findRow(rows, QStringLiteral("fx.1.color"));
    QCOMPARE(color.kind, QStringLiteral("color"));
    QCOMPARE(color.tracks,
             (QStringList{QStringLiteral("fx.1.color.r"), QStringLiteral("fx.1.color.g"),
                          QStringLiteral("fx.1.color.b"), QStringLiteral("fx.1.color.a")}));
}

void EditorStateTest::keyframeStaticChannelsReadTheStoredValue()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Channels"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    // The vignette has a colour param (fx.0.color) and a vec2 param (fx.0.center).
    state.addEffect(track, clip, QStringLiteral("stylize.vignette"));
    QVERIFY(state.setEffectColorParam(track, clip, 0, QStringLiteral("color"), QStringLiteral("#3366cc")));
    QVERIFY(state.setEffectVec2Param(track, clip, 0, QStringLiteral("center"), 0.25, 0.75));

    const QStringList colorProps{QStringLiteral("fx.0.color.r"), QStringLiteral("fx.0.color.g"),
                                 QStringLiteral("fx.0.color.b"), QStringLiteral("fx.0.color.a")};
    QVERIFY(qAbs(state.propertyBaseValue(track, clip, QStringLiteral("fx.0.color.r"), -1.0) - 0x33 / 255.0) < 1e-6);
    state.keyframes()->addKeysAt(track, clip, colorProps, 1.0);
    const double expected[4] = {0x33 / 255.0, 0x66 / 255.0, 0xcc / 255.0, 1.0};
    for (int i = 0; i < colorProps.size(); ++i) {
        const double value = state.propertyValueAt(track, clip, colorProps.at(i), 1.0, -1.0);
        QVERIFY2(qAbs(value - expected[i]) < 1e-6, qPrintable(colorProps.at(i)));
    }
    // Channel keys fold into the stored hex; no "color.r" entries in the params, stored or resolved.
    state.setClipKeyframe(track, clip, QStringLiteral("fx.0.color.r"), 1.0, 1.0);
    const QList<drift::Effect> effects =
        videoEffectsOf(*state.project(), state.project()->tracks().at(track).clips.at(clip));
    QVERIFY(!effects.isEmpty());
    const drift::Effect &fx = effects.at(0);
    QVERIFY(!fx.parameters.contains(QStringLiteral("color.r")));
    QCOMPARE(fx.parameters.value(QStringLiteral("color")).toString().left(3), QStringLiteral("#ff"));
    const drift::Effect resolved = fx.resolvedAt(drift::secondsToUs(1.0));
    QVERIFY(!resolved.parameters.contains(QStringLiteral("color.r")));
    QCOMPARE(resolved.parameters.value(QStringLiteral("color")).toString().left(3), QStringLiteral("#ff"));

    state.keyframes()->addKeysAt(track, clip, {QStringLiteral("fx.0.center.x"), QStringLiteral("fx.0.center.y")}, 2.0);
    QVERIFY(qAbs(state.propertyValueAt(track, clip, QStringLiteral("fx.0.center.x"), 2.0, -1.0) - 0.25) < 1e-6);
    QVERIFY(qAbs(state.propertyValueAt(track, clip, QStringLiteral("fx.0.center.y"), 2.0, -1.0) - 0.75) < 1e-6);
}

void EditorStateTest::keyframeBatchOpsAreOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Batch"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString x = QStringLiteral("positionX");
    const QString rotation = QStringLiteral("rotation");
    state.setPositionLinked(false);
    state.setClipKeyframe(track, clip, x, 1.0, 10.0);
    state.setClipKeyframe(track, clip, rotation, 1.0, 5.0);
    const int xCount = state.clipKeyframes(track, clip, x).size();
    const int rotationCount = state.clipKeyframes(track, clip, rotation).size();

    QList<drift::KeyframeRef> refs;
    refs << drift::KeyframeRef{x, 1.0};
    refs << drift::KeyframeRef{rotation, 1.0};
    state.keyframes()->removeKeys(track, clip, refs);
    QCOMPARE(state.clipKeyframes(track, clip, x).size(), xCount - 1);
    QCOMPARE(state.clipKeyframes(track, clip, rotation).size(), rotationCount - 1);

    state.undo();
    QCOMPARE(state.clipKeyframes(track, clip, x).size(), xCount);
    QCOMPARE(state.clipKeyframes(track, clip, rotation).size(), rotationCount);
}

void EditorStateTest::keyframeAddMirrorsPositionAndKeysScaleAlone()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Linked keys"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString x = QStringLiteral("positionX");
    const QString y = QStringLiteral("positionY");
    const QString scaleX = QStringLiteral("scaleX");
    const QString scaleY = QStringLiteral("scaleY");

    const auto keyAt = [](const QList<drift::KeyframePointView> &keys, double seconds) {
        for (const drift::KeyframePointView &key : keys) {
            if (qAbs(key.seconds - seconds) < 1e-3)
                return drift::json::toVariant(key).toMap();
        }
        return QVariantMap{};
    };

    state.setPositionLinked(true);
    state.keyframes()->addKeysAt(track, clip, {x}, 1.0);
    QVERIFY(!keyAt(state.clipKeyframes(track, clip, x), 1.0).isEmpty());
    QVERIFY(!keyAt(state.clipKeyframes(track, clip, y), 1.0).isEmpty());

    state.keyframes()->addKeysAt(track, clip, {scaleX, scaleY}, 2.0);
    QVERIFY(!keyAt(state.clipKeyframes(track, clip, scaleX), 2.0).isEmpty());
    QVERIFY(!keyAt(state.clipKeyframes(track, clip, scaleY), 2.0).isEmpty());
    QVERIFY(keyAt(state.clipKeyframes(track, clip, x), 2.0).isEmpty());
    QVERIFY(keyAt(state.clipKeyframes(track, clip, y), 2.0).isEmpty());

    state.keyframes()->removeKeysAt(track, clip, {scaleX, scaleY}, 2.0);
    QVERIFY(keyAt(state.clipKeyframes(track, clip, scaleX), 2.0).isEmpty());
    QVERIFY(!keyAt(state.clipKeyframes(track, clip, x), 1.0).isEmpty());
}

void EditorStateTest::keyframeClearRestoresStaticHome()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Clear"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString x = QStringLiteral("positionX");
    const QString contrast = QStringLiteral("fx.0.contrast");

    state.setPositionLinked(false);
    state.setClipKeyframe(track, clip, x, 0.0, 0.0);
    state.setClipKeyframe(track, clip, x, 2.0, 100.0);
    state.setPlayheadSeconds(1.0);
    state.keyframes()->clearProperties(track, clip, {x});
    const QList<drift::KeyframePointView> xKeys = state.clipKeyframes(track, clip, x);
    QCOMPARE(xKeys.size(), 1);
    QCOMPARE(xKeys.first().seconds, 0.0);
    QVERIFY(qAbs(xKeys.first().value - 50.0) < 1e-6);

    state.addEffect(track, clip, QStringLiteral("adjust.contrast"));
    state.setClipKeyframe(track, clip, contrast, 0.0, 0.2);
    state.setClipKeyframe(track, clip, contrast, 2.0, 0.8);
    state.keyframes()->clearProperties(track, clip, {contrast});
    QCOMPARE(state.clipKeyframes(track, clip, contrast).size(), 0);
    const QList<EffectParamRow> params = state.selectedClipData().effects.first().params;
    QVERIFY(qAbs(params.first().value.toDouble() - 0.5) < 1e-6);
}

void EditorStateTest::keyframeMoveKeepsTangentsAndHold()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Move"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString rotation = QStringLiteral("rotation");

    const auto keyAt = [](const QList<drift::KeyframePointView> &keys, double seconds) {
        for (const drift::KeyframePointView &key : keys) {
            if (qAbs(key.seconds - seconds) < 1e-3)
                return drift::json::toVariant(key).toMap();
        }
        return QVariantMap{};
    };

    state.setPositionLinked(false);
    state.setClipKeyframe(track, clip, rotation, 1.0, 10.0);
    state.setClipKeyframe(track, clip, rotation, 2.0, 20.0);
    state.setKeyframeTangents(track, clip, rotation, 1.0, 0.1, 2.0, 0.3, 4.0, false);
    state.setKeyframeHold(track, clip, rotation, 1.0, true);
    const QVariantMap before = keyAt(state.clipKeyframes(track, clip, rotation), 1.0);
    QVERIFY(!before.isEmpty());

    const QList<drift::KeyframeRef> refs = state.keyframes()->moveKeys(
        track, clip, {drift::KeyframeRef{rotation, 1.0}}, 0.25);
    QCOMPARE(refs.size(), 1);
    QCOMPARE(refs.first().seconds, 1.25);

    const QList<drift::KeyframePointView> keys = state.clipKeyframes(track, clip, rotation);
    QVERIFY(keyAt(keys, 1.0).isEmpty());
    const QVariantMap after = keyAt(keys, 1.25);
    QVERIFY(!after.isEmpty());
    for (const char *field : {"value", "inDx", "inDy", "outDx", "outDy"})
        QCOMPARE(after.value(QString::fromLatin1(field)).toDouble(), before.value(QString::fromLatin1(field)).toDouble());
    QCOMPARE(after.value(QStringLiteral("hold")).toBool(), true);
}

void EditorStateTest::keyframePreviewMoveRoundTripKeepsKeys()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Round trip"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString rotation = QStringLiteral("rotation");

    const auto keyAt = [](const QList<drift::KeyframePointView> &keys, double seconds) {
        for (const drift::KeyframePointView &key : keys) {
            if (qAbs(key.seconds - seconds) < 1e-3)
                return drift::json::toVariant(key).toMap();
        }
        return QVariantMap{};
    };

    state.setPositionLinked(false);
    state.setClipKeyframe(track, clip, rotation, 1.0, 10.0);
    state.setClipKeyframe(track, clip, rotation, 2.0, 20.0);
    state.setKeyframeTangents(track, clip, rotation, 1.0, 0.1, 2.0, 0.3, 4.0, false);
    state.setKeyframeHold(track, clip, rotation, 1.0, true);
    const QVariantMap first = keyAt(state.clipKeyframes(track, clip, rotation), 1.0);
    const QVariantMap second = keyAt(state.clipKeyframes(track, clip, rotation), 2.0);
    QVERIFY(!first.isEmpty());
    QVERIFY(!second.isEmpty());

    const QList<drift::KeyframeRef> press{drift::KeyframeRef{rotation, 1.0}};
    // Landing on the key at 2.0 overwrites it while the drag is live.
    state.keyframes()->previewMoveKeys(track, clip, press, 1.0);
    QVERIFY(keyAt(state.clipKeyframes(track, clip, rotation), 1.0).isEmpty());
    state.keyframes()->previewMoveKeys(track, clip, press, 0.0);
    state.commitPreviewDrag();

    const QList<drift::KeyframePointView> keys = state.clipKeyframes(track, clip, rotation);
    QCOMPARE(keys.size(), 2);
    const QVariantMap restored = keyAt(keys, 1.0);
    for (const char *field : {"value", "inDx", "inDy", "outDx", "outDy"})
        QCOMPARE(restored.value(QString::fromLatin1(field)).toDouble(), first.value(QString::fromLatin1(field)).toDouble());
    QCOMPARE(restored.value(QStringLiteral("hold")).toBool(), true);
    QCOMPARE(keyAt(keys, 2.0).value(QStringLiteral("value")).toDouble(), second.value(QStringLiteral("value")).toDouble());
}

void EditorStateTest::keyframePreviewMoveIsOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Drag undo"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString rotation = QStringLiteral("rotation");

    const auto keyAt = [](const QList<drift::KeyframePointView> &keys, double seconds) {
        for (const drift::KeyframePointView &key : keys) {
            if (qAbs(key.seconds - seconds) < 1e-3)
                return drift::json::toVariant(key).toMap();
        }
        return QVariantMap{};
    };

    state.setPositionLinked(false);
    state.setClipKeyframe(track, clip, rotation, 1.0, 10.0);
    state.setClipKeyframe(track, clip, rotation, 3.0, 30.0);
    const int count = state.clipKeyframes(track, clip, rotation).size();

    const QList<drift::KeyframeRef> press{drift::KeyframeRef{rotation, 1.0}};
    state.keyframes()->previewMoveKeys(track, clip, press, 0.25);
    state.keyframes()->previewMoveKeys(track, clip, press, 0.5);
    state.keyframes()->previewMoveKeys(track, clip, press, 0.75);
    state.commitPreviewDrag();
    QVERIFY(!keyAt(state.clipKeyframes(track, clip, rotation), 1.75).isEmpty());

    state.undo();
    const QList<drift::KeyframePointView> undone = state.clipKeyframes(track, clip, rotation);
    QCOMPARE(undone.size(), count);
    QVERIFY(!keyAt(undone, 1.0).isEmpty());
    QVERIFY(keyAt(undone, 1.75).isEmpty());
}

void EditorStateTest::keyframePreviewStretchScalesOffsetAndTangent()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Stretch"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString rotation = QStringLiteral("rotation");

    const auto keyAt = [](const QList<drift::KeyframePointView> &keys, double seconds) {
        for (const drift::KeyframePointView &key : keys) {
            if (qAbs(key.seconds - seconds) < 1e-3)
                return drift::json::toVariant(key).toMap();
        }
        return QVariantMap{};
    };

    state.setPositionLinked(false);
    state.setClipKeyframe(track, clip, rotation, 1.0, 10.0);
    state.setClipKeyframe(track, clip, rotation, 2.0, 20.0);
    state.setKeyframeTangents(track, clip, rotation, 2.0, -0.1, 0.0, 0.3, 0.0, false);
    const QVariantMap second = keyAt(state.clipKeyframes(track, clip, rotation), 2.0);
    QVERIFY(second.value(QStringLiteral("outDx")).toDouble() > 0.0);

    const auto ref = [&rotation](double seconds) {
        return drift::KeyframeRef{rotation, seconds};
    };
    state.keyframes()->previewStretchKeys(track, clip, {ref(1.0), ref(2.0)}, 1.0, 2.0);
    state.commitPreviewDrag();

    const QList<drift::KeyframePointView> keys = state.clipKeyframes(track, clip, rotation);
    QVERIFY(!keyAt(keys, 1.0).isEmpty());
    QVERIFY(keyAt(keys, 2.0).isEmpty());
    const QVariantMap moved = keyAt(keys, 3.0);
    QVERIFY(!moved.isEmpty());
    QCOMPARE(moved.value(QStringLiteral("value")).toDouble(), 20.0);
    QCOMPARE(moved.value(QStringLiteral("inDx")).toDouble(), 2.0 * second.value(QStringLiteral("inDx")).toDouble());
    QCOMPARE(moved.value(QStringLiteral("outDx")).toDouble(), 2.0 * second.value(QStringLiteral("outDx")).toDouble());
}

void EditorStateTest::keyframeRowsModelDiffsRebuildsAndNavigates()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Rows"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.setPositionLinked(false);
    state.setClipKeyframe(track, clip, QStringLiteral("rotation"), 1.0, 10.0);
    state.setClipKeyframe(track, clip, QStringLiteral("rotation"), 2.0, 20.0);

    KeyframeTimeView view;
    KeyframeRowsModel model;
    model.setController(state.keyframes());
    model.setTimeView(&view);
    model.setProperty("track", track);
    model.setProperty("clip", clip);
    QSignalSpy inserted(&model, &QAbstractItemModel::rowsInserted);
    QSignalSpy removed(&model, &QAbstractItemModel::rowsRemoved);

    model.rebuild();
    QVERIFY(model.rowCount() > 1);
    QCOMPARE(model.index(0, 0).data(KeyframeRowsModel::RowKeyRole).toString(), QStringLiteral("g:transform"));
    int rotationRow = -1;
    for (int i = 0; i < model.rowCount(); ++i) {
        if (model.rowAt(i).prop == QLatin1String("rotation"))
            rotationRow = i;
    }
    QVERIFY(rotationRow > 0);
    QCOMPARE(model.rowAt(rotationRow).keys.size(), 2);

    const int rowsBefore = model.rowCount();
    const int insertedBefore = inserted.count();
    model.rebuild();
    QCOMPARE(model.rowCount(), rowsBefore);
    QCOMPARE(inserted.count(), insertedBefore);
    QCOMPARE(removed.count(), 0);

    QCOMPARE(model.nextKeyTime({rotationRow}, 1.0), 2.0);
    QCOMPARE(model.prevKeyTime({rotationRow}, 2.0), 1.0);
    QCOMPARE(model.prevKeyTime({rotationRow}, 1.0), -1.0);
    QCOMPARE(model.refsAt(rotationRow, 1.0, 1e-4).size(), 1);
    QVERIFY(model.allVisibleKeyRefs().size() >= 2);

    const QList<int> targets = model.targetIndices({QStringLiteral("rotation")}, QString());
    QCOMPARE(targets, QList<int>{rotationRow});
    QVERIFY(model.targetsHaveKeys(targets));
    QVERIFY(model.allTargetsKeyed(targets, 1.0, 0.01));
    QVERIFY(!model.allTargetsKeyed(targets, 1.5, 0.01));
    QCOMPARE(model.targetTracks(targets), QStringList{QStringLiteral("rotation")});

    view.setPxPerSecond(100);

    // With snapping suspended a key still lands on the frame grid.
    const double fps = state.projectFile()->projectFps();
    QCOMPARE(state.keyframes()->gestureTime(1.0, 100, {}, true, false), 1.0);
    QVERIFY(qAbs(state.keyframes()->gestureTime(1.503, 100, {}, true, false) - std::round(1.503 * fps) / fps) < 1e-9);

    model.setProperty("animatedOnly", true);
    model.rebuild();
    QVERIFY(model.rowCount() < rowsBefore);
    QVERIFY(removed.count() > 0);
    model.clear();
    QCOMPARE(model.rowCount(), 0);
}

void EditorStateTest::keyframeMoveReportsCollisions()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Collide"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString rotation = QStringLiteral("rotation");
    state.setPositionLinked(false);
    state.setClipKeyframe(track, clip, rotation, 1.0, 10.0);
    state.setClipKeyframe(track, clip, rotation, 2.0, 20.0);

    QSignalSpy spy(state.keyframes(), &KeyframeController::collisionsChanged);
    const QList<drift::KeyframeRef> press{drift::KeyframeRef{rotation, 1.0}};
    state.keyframes()->previewMoveKeys(track, clip, press, 1.0);
    QCOMPARE(state.keyframes()->collisions().size(), 1);
    QVERIFY(state.keyframes()->collidesWith({drift::KeyframeRef{rotation, 2.0}}));
    state.keyframes()->previewMoveKeys(track, clip, press, 0.5);
    QVERIFY(state.keyframes()->collisions().isEmpty());
    QVERIFY(spy.count() >= 2);
    state.keyframes()->previewMoveKeys(track, clip, press, 1.0);
    state.keyframes()->clearCollisions();
    QVERIFY(state.keyframes()->collisions().isEmpty());
    state.cancelPreviewDrag();
}

void EditorStateTest::keyframeNudgesFoldIntoOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Nudge"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString rotation = QStringLiteral("rotation");
    state.setPositionLinked(false);
    state.setClipKeyframe(track, clip, rotation, 1.0, 10.0);
    state.setClipKeyframe(track, clip, rotation, 3.0, 20.0);

    const int fps = std::max(1, state.projectFile()->projectFps());
    const double step = 1.0 / fps;
    KeyframeSelection selection;
    KeyframeInteraction interaction;
    interaction.setSelection(&selection);
    interaction.setProperty("track", track);
    interaction.setProperty("clip", clip);
    interaction.setProperty("fps", double(fps));
    interaction.attach(nullptr, nullptr, nullptr, state.keyframes());
    selection.replace({drift::KeyframeRef{rotation, 1.0}});
    for (int i = 0; i < 3; ++i) {
        QVERIFY(interaction.nudge(1, 0, false));
        QCOMPARE(selection.count(), 1);
    }
    QVERIFY(qAbs(selection.refs().first().seconds - (1.0 + 3 * step)) < 1e-4);
    QVERIFY(state.previewDragActive());
    state.drag()->commit();
    QVERIFY(!state.previewDragActive());

    state.undo();
    const QList<drift::KeyframePointView> keys = state.clipKeyframes(track, clip, rotation);
    QCOMPARE(keys.size(), 2);
    QVERIFY(qAbs(keys.first().seconds - 1.0) < 1e-6);
}

void EditorStateTest::keyframeScaleMoveLeavesPositionKeysAlone()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Scale keys"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.setPositionLinked(false);
    const QString x = QStringLiteral("positionX");
    const QString scaleX = QStringLiteral("scaleX");
    const QString scaleY = QStringLiteral("scaleY");

    state.keyframes()->addKeysAt(track, clip, {scaleX, scaleY}, 1.0);
    state.setClipKeyframe(track, clip, x, 1.0, 5.0);
    state.setClipKeyframe(track, clip, x, 2.0, 7.0);
    const auto has = [&](const QString &prop, double seconds) {
        for (const drift::KeyframePointView &k : state.clipKeyframes(track, clip, prop)) {
            if (qAbs(k.seconds - seconds) < 1e-4)
                return true;
        }
        return false;
    };
    const int xCount = state.clipKeyframes(track, clip, x).size();
    QVERIFY(has(x, 1.0) && has(x, 2.0) && has(scaleX, 1.0) && has(scaleY, 1.0));

    const auto ref = [](const QString &prop, double seconds) {
        return drift::KeyframeRef{prop, seconds};
    };
    const QList<drift::KeyframeRef> scale{ref(scaleX, 1.0), ref(scaleY, 1.0)};
    state.keyframes()->previewMoveKeys(track, clip, scale, 0.5);
    state.keyframes()->previewMoveKeys(track, clip, scale, 0.75);
    QVERIFY(has(scaleX, 1.75) && has(scaleY, 1.75));
    QVERIFY(has(x, 1.0) && has(x, 2.0) && !has(x, 1.75));
    QCOMPARE(state.clipKeyframes(track, clip, x).size(), xCount);

    state.commitPreviewDrag();
    state.undo();
    QVERIFY(has(scaleX, 1.0) && has(scaleY, 1.0));
    QVERIFY(has(x, 1.0) && has(x, 2.0) && !has(x, 1.75));
}

void EditorStateTest::keyframeCurvesModelHitTestsMarqueesAndFits()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Curves"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.setPositionLinked(false);
    const QString rotation = QStringLiteral("rotation");
    state.setClipKeyframe(track, clip, rotation, 1.0, 10.0);
    state.setClipKeyframe(track, clip, rotation, 2.0, 20.0);

    KeyframeTimeView view;
    view.setPxPerSecond(100);
    KeyframeRowsModel rows;
    rows.setController(state.keyframes());
    rows.setTimeView(&view);
    rows.setProperty("track", track);
    rows.setProperty("clip", clip);
    rows.rebuild();
    KeyframeSelection selection;
    KeyframeCurvesModel curves;
    curves.setRowsModel(&rows);
    curves.setSelection(&selection);
    curves.setGraphMargin(8);
    curves.setViewHeight(116);
    QCOMPARE(curves.graphHeight(), 100.0);
    curves.setCurveShown({rotation});
    QCOMPARE(curves.count(), 1);

    QVERIFY(qAbs(curves.vMin() - 9.0) < 1e-9);
    QVERIFY(qAbs(curves.vMax() - 21.0) < 1e-9);
    QVERIFY(qAbs(curves.screenY(10.0, 0) - (8 + 100 - 100.0 / 12)) < 1e-6);
    QVERIFY(qAbs(curves.valueForY(curves.screenY(15.0, 0) - 8, 0) - 15.0) < 1e-6);

    selection.replace({drift::KeyframeRef{rotation, 2.0}});
    curves.fitValues(true);
    QVERIFY(qAbs(curves.vMin() - 18.0) < 1e-9 && qAbs(curves.vMax() - 22.0) < 1e-9);
    selection.clear();
    curves.fitValues(true);
    QVERIFY(qAbs(curves.vMin() - 9.0) < 1e-9 && qAbs(curves.vMax() - 21.0) < 1e-9);

    curves.lockRanges();
    curves.panValuesBy(50);
    QVERIFY(qAbs(curves.vMin() - 15.0) < 1e-9);
    QVERIFY(qAbs(curves.series().first().valueMin - 9.0) < 1e-9);
    QVERIFY(qAbs(curves.valueDelta(rotation, -100) - 12.0) < 1e-9);
    curves.unlockRanges();
    QVERIFY(qAbs(curves.series().first().valueMin - 15.0) < 1e-9);
    QCOMPARE(curves.valueDelta(rotation, -100), 0.0);

    curves.setNormalize(true);
    // Rotation can span several turns, so it has no fixed range: normalizing uses its padded keys.
    const drift::KeyframeCurveSeries own = curves.series().first();
    QCOMPARE(own.valueMin, 9.0);
    QCOMPARE(own.valueMax, 22.0);
}

void EditorStateTest::keyframeScaleMathMatchesTheCanvasBox()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Scale me"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.beginPreviewDrag(QStringLiteral("Scale"));
    state.keyframes()->previewScale(track, clip, drift::KeyframeScale{1.0, 0.5}, 2.0);
    state.commitPreviewDrag();
    const drift::Clip &scaled = state.project()->tracks().at(track).clips.at(clip);
    QCOMPARE(scaled.scaleX.evaluateAt(0), 2.0);
    QCOMPARE(scaled.scaleY.evaluateAt(0), 1.0);
    QVERIFY(scaled.positionX.keyframes().size() <= 1);
}

void EditorStateTest::keyframeCopyPasteRemapsEffectsAndSkipsOutOfRange()
{
    AssetLibrary library;
    AppController state(&library);
    state.setPositionLinked(false);
    state.addTextClip(QStringLiteral("Source"), 0.0);
    const int track = state.selectedTrack();
    const int source = state.selectedClip();
    state.addEffect(track, source, QStringLiteral("adjust.contrast"));
    const QString x = QStringLiteral("positionX");
    const QString contrast = QStringLiteral("fx.0.contrast");
    state.setClipKeyframe(track, source, x, 1.0, 10.0);
    state.setClipKeyframe(track, source, contrast, 1.5, 0.7);

    const auto ref = [](const QString &prop, double seconds) {
        return drift::KeyframeRef{prop, seconds};
    };
    QCOMPARE(state.keyframes()->copyKeys(track, source, {ref(x, 1.0), ref(contrast, 1.5)}), 2);
    QCOMPARE(state.keyframes()->clipboardCount(), 2);

    // The target's contrast lands on fx.1: its vignette comes first, so the catalogId index differs.
    state.addTextClip(QStringLiteral("Target"), 10.0, QString(), track);
    const int target = state.selectedClip();
    state.addEffect(track, target, QStringLiteral("stylize.vignette"));
    state.addEffect(track, target, QStringLiteral("adjust.contrast"));
    const QString remappedContrast = QStringLiteral("fx.1.contrast");
    const drift::Clip &targetClip = state.project()->tracks().at(track).clips.at(target);
    const double start = drift::usToSeconds(targetClip.timelineStart);
    const double end = drift::usToSeconds(targetClip.timelineStart + targetClip.timelineDuration);

    const auto keyAt = [](const QList<drift::KeyframePointView> &keys, double seconds) {
        for (const drift::KeyframePointView &key : keys) {
            if (qAbs(key.seconds - seconds) < 1e-3)
                return drift::json::toVariant(key).toMap();
        }
        return QVariantMap{};
    };
    const int xBefore = state.clipKeyframes(track, target, x).size();
    const int contrastBefore = state.clipKeyframes(track, target, remappedContrast).size();

    const QList<drift::KeyframeRef> pasted = state.keyframes()->pasteKeys(track, target, start + 0.5);
    QCOMPARE(pasted.size(), 2);
    const QVariantMap xKey = keyAt(state.clipKeyframes(track, target, x), start + 0.5);
    QVERIFY(!xKey.isEmpty());
    QCOMPARE(xKey.value(QStringLiteral("value")).toDouble(), 10.0);
    const QVariantMap contrastKey = keyAt(state.clipKeyframes(track, target, remappedContrast), start + 1.0);
    QVERIFY(!contrastKey.isEmpty());
    QCOMPARE(contrastKey.value(QStringLiteral("value")).toDouble(), 0.7);
    QCOMPARE(state.clipKeyframes(track, target, QStringLiteral("fx.0.contrast")).size(), 0);

    state.undo();
    QCOMPARE(state.clipKeyframes(track, target, x).size(), xBefore);
    QCOMPARE(state.clipKeyframes(track, target, remappedContrast).size(), contrastBefore);

    // Only x fits before the clip's end, so the contrast key is skipped and nothing else is written.
    const QList<drift::KeyframeRef> partial = state.keyframes()->pasteKeys(track, target, end - 0.25);
    QCOMPARE(partial.size(), 1);
    QCOMPARE(partial.first().prop, x);
    QVERIFY(!keyAt(state.clipKeyframes(track, target, x), end - 0.25).isEmpty());
    QCOMPARE(state.clipKeyframes(track, target, remappedContrast).size(), contrastBefore);
}

void EditorStateTest::depthEffectEditorStateResolvesHandles()
{
    AssetLibrary library;
    AppController state(&library);
    // Without an effect with handles there is nothing to draw.
    state.addTextClip(QStringLiteral("Lit"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    QVERIFY(!state.preview()->depthEffectEditorState().frame.hasFrame);

    state.addEffect(track, clip, QStringLiteral("adjust.contrast"));
    state.addEffect(track, clip, QStringLiteral("depth.relight"));
    state.addEffect(track, clip, QStringLiteral("depth.focus"));
    state.setPlayheadSeconds(1.0);

    const auto firstLight = [&]() {
        for (const drift::DepthEffectHandle &h : state.preview()->depthEffectEditorState().handles) {
            if (h.kind == QLatin1String("light") && h.light == 1)
                return h;
        }
        return drift::DepthEffectHandle{};
    };
    drift::DepthEditorState editor = state.preview()->depthEffectEditorState();
    QVERIFY(editor.frame.hasFrame);
    // Indices are the stack's, so the overlay's "fx.<i>.<key>" writes land on the right effect.
    // Defaults are filled in for parameters the clip never set: light 1 is on, at x 0.2.
    QCOMPARE(firstLight().effect, 1);
    QCOMPARE(firstLight().x, 0.2);
    QCOMPARE(editor.handles.constLast().kind, QStringLiteral("focus"));
    QCOMPARE(editor.handles.constLast().effect, 2);

    // A handle drag writes the static value while the parameter is not animated...
    state.setRecordKeyframes(false);
    state.beginPreviewDrag(QStringLiteral("Move light"));
    state.previewSetClipKeyframe(track, clip, QStringLiteral("fx.1.light1_x"), 1.0, 0.6);
    state.commitPreviewDrag();
    QCOMPARE(firstLight().x, 0.6);

    // ...and once it is, the handle sits where the animation puts it at the playhead.
    state.setClipKeyframe(track, clip, QStringLiteral("fx.1.light1_x"), 0.0, 0.0);
    state.setClipKeyframe(track, clip, QStringLiteral("fx.1.light1_x"), 2.0, 1.0);
    QVERIFY(std::abs(firstLight().x - 0.5) < 1e-6);

    // A disabled effect draws no handles.
    state.setEffectEnabled(track, clip, 1, false);
    editor = state.preview()->depthEffectEditorState();
    QCOMPARE(editor.handles.size(), 1);
    QCOMPARE(editor.handles.constFirst().kind, QStringLiteral("focus"));
}

void EditorStateTest::behindSubjectTargetsAChosenClip()
{
    AssetLibrary library;
    AppController state(&library);
    drift::Project &project = *state.project();
    project.tracks().clear();
    for (int i = 0; i < 3; ++i)
        project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    // A title on top, two stills beneath it, the lower one estimated.
    const auto still = [&](const QString &id, const QString &name, int track) {
        drift::Clip clip;
        clip.id = id;
        clip.name = name;
        clip.type = drift::ClipType::Image;
        clip.path = QStringLiteral("/tmp/%1.png").arg(id);
        clip.timelineDuration = drift::secondsToUs(4.0);
        clip.srcOut = clip.timelineDuration;
        project.tracks()[track].clips.append(clip);
    };
    drift::Clip title;
    title.id = QStringLiteral("title");
    title.type = drift::ClipType::Text;
    title.textContent = QStringLiteral("Behind");
    title.timelineDuration = drift::secondsToUs(4.0);
    project.tracks()[0].clips.append(title);
    still(QStringLiteral("near"), QStringLiteral("Overlay"), 1);
    still(QStringLiteral("far"), QStringLiteral("Interview"), 2);
    project.tracks()[2].clips[0].depthPath = QStringLiteral("/tmp/far.driftdepth");

    state.addEffect(0, 0, QStringLiteral("depth.occlude"));
    state.selectClip(0, 0);
    state.setPlayheadSeconds(1.0);

    const QList<EffectClipTarget> candidates = state.effectClipCandidates(0, 0);
    QCOMPARE(candidates.size(), 2);
    QCOMPARE(candidates.at(0).id, QStringLiteral("near"));
    QCOMPARE(candidates.at(1).name, QStringLiteral("Interview"));
    QVERIFY(candidates.at(1).hasDepth);

    // Automatic is the nearest clip beneath, depth or not — the same one the renderer uses.
    EffectClipTarget target = state.effectClipTarget(0, 0, 0, QStringLiteral("target"));
    QCOMPARE(target.id, QStringLiteral("near"));
    QVERIFY(!target.isExplicit);
    QVERIFY(!target.hasDepth);

    QVERIFY(state.setEffectClipParam(0, 0, 0, QStringLiteral("target"), QStringLiteral("far")));
    target = state.effectClipTarget(0, 0, 0, QStringLiteral("target"));
    QCOMPARE(target.id, QStringLiteral("far"));
    QVERIFY(target.isExplicit);
    QVERIFY(target.hasDepth);
    // Adding the effect gave the title an adjustment lane, so indices are checked by what they
    // point at: they are what the inspector hands to depth.estimate.
    QCOMPARE(project.tracks().at(target.track).clips.at(target.clip).id, QStringLiteral("far"));

    // Only clip params take a clip id.
    QVERIFY(!state.setEffectClipParam(0, 0, 0, QStringLiteral("depth"), QStringLiteral("far")));

    // One undo step back to automatic.
    state.undo();
    target = state.effectClipTarget(0, 0, 0, QStringLiteral("target"));
    QCOMPARE(target.id, QStringLiteral("near"));
}

void EditorStateTest::effectRemovalRemapsGraphSelection()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Two effects"), 0.0);

    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.addEffect(track, clip, QStringLiteral("adjust.contrast"));
    state.addEffect(track, clip, QStringLiteral("adjust.brightness"));

    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("positionX"));
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("fx.0.contrast"));
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("fx.1.brightness"));
    QCOMPARE(state.keyframeGraphHiddenProperties(),
             (QStringList { QStringLiteral("positionX"), QStringLiteral("fx.0.contrast"),
                            QStringLiteral("fx.1.brightness") }));

    // Dropping effect 0 must retire its entry and renumber the one above it, or brightness would
    // inherit contrast's folded-away state.
    state.removeEffect(track, clip, 0);
    QCOMPARE(state.keyframeGraphHiddenProperties(),
             (QStringList { QStringLiteral("positionX"), QStringLiteral("fx.0.brightness") }));
}

void EditorStateTest::previewDragUndoEdges()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Nudge me"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const double x0 = state.propertyValueAt(track, clip, QStringLiteral("positionX"), 0.0, 0.0);

    // A press and release with no movement leaves no undo step: the next undo is the add.
    state.beginPreviewDrag(QStringLiteral("Move clip"));
    state.commitPreviewDrag();
    QVERIFY(!state.previewDragActive());

    // A keyboard nudge begins its own drag, whose "before" must predate the write, and lands as
    // one undo step once the nudges stop.
    state.previewSetClipPosition(track, clip, x0 + 10.0, 0.0);
    state.previewSetClipPosition(track, clip, x0 + 20.0, 0.0);
    QVERIFY(state.previewDragActive());
    QTRY_VERIFY_WITH_TIMEOUT(!state.previewDragActive(), 2000);
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("positionX"), 0.0, 0.0), x0 + 20.0);
    state.undo();
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("positionX"), 0.0, 0.0), x0);

    state.undo();
    QVERIFY(state.clipAt(track, clip).kind.isEmpty());
}

void EditorStateTest::previewSetTextRectResizesTheFrame()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Resize me"), 0.0);

    const int track = state.selectedTrack();
    const int clip = state.selectedClip();

    const QVariantMap before = drift::appcontroller_detail::textStyleViewToVariant(state.selectedClipData().textStyle);
    const int basePixelSize = before.value(QStringLiteral("pixelSize")).toInt();
    QVERIFY(basePixelSize > 0);

    // A box edit changes the wrap frame and the position, never the glyph size.
    state.beginPreviewDrag(QStringLiteral("Resize text"));
    state.previewSetTextRect(track, clip, 410.0, 320.0, 800.0, 600.0);
    state.commitPreviewDrag();

    const drift::Clip &after = state.project()->tracks().at(track).clips.at(clip);
    QCOMPARE(after.frameW, 800.0);
    QCOMPARE(after.frameH, 600.0);
    QCOMPARE(after.positionX.evaluateAt(0), 410.0);
    QCOMPARE(after.textStyle.pixelSize, basePixelSize);
    const ClipView data = state.selectedClipData();
    QCOMPARE(data.frameW, 800.0);

    // The frame and the position land in one undo entry, so a single undo restores both.
    state.undo();
    const drift::Clip &undone = state.project()->tracks().at(track).clips.at(clip);
    QVERIFY(undone.frameW != 800.0);
}

void EditorStateTest::fontCatalogIsExposedToQml()
{
    AssetLibrary library;
    AppController state(&library);

    const QList<drift::FontFamilyView> catalog = state.fontCatalog();
    if (catalog.isEmpty())
        QSKIP("font bundle not present — see recipes/fetch-fonts.py in drift-addons");

    // Every key the FontPicker delegate and the weight combo read must actually arrive.
    for (const drift::FontFamilyView &family : catalog) {
        QVERIFY(!family.family.isEmpty());
        QVERIFY(!family.qtFamily.isEmpty());
        QVERIFY(!family.categoryLabel.isEmpty());
        QVERIFY(!family.weights.isEmpty());
    }

    const auto findFamily = [&](const QString &name) {
        for (const drift::FontFamilyView &entry : catalog) {
            if (entry.family == name)
                return entry;
        }
        return drift::FontFamilyView{};
    };

    const drift::FontFamilyView anton = findFamily(QStringLiteral("Anton"));
    QCOMPARE(anton.weights.size(), 1);
    QCOMPARE(anton.hasItalic, false);

    const drift::FontFamilyView montserrat = findFamily(QStringLiteral("Montserrat"));
    QVERIFY(montserrat.weights.size() >= 6);
    QCOMPARE(montserrat.hasItalic, true);

    QVERIFY(!state.fontCategories().isEmpty());
}

void EditorStateTest::effectBrowserCategoriesAndApply()
{
    AssetLibrary library;
    AppController state(&library);

    // Built-in categories (color first), plus extras contributed by bundled effect packages.
    // Counting exactly would just be a tally of how many packages ship today.
    const QList<CatalogCategory> categories = state.effectCategories();
    QVERIFY(categories.size() >= 5);
    QCOMPARE(categories.first().id, QStringLiteral("color"));
    QCOMPARE(categories.first().label, QStringLiteral("Color"));

    const QList<EffectCatalogItem> catalog = state.effectCatalog();
    QVERIFY(catalog.size() >= 16);

    QSet<QString> categoryIds;
    for (const CatalogCategory &category : categories)
        categoryIds.insert(category.id);

    for (const EffectCatalogItem &preset : catalog) {
        QVERIFY(categoryIds.contains(preset.category));
        QVERIFY(!preset.categoryLabel.isEmpty());
    }

    state.addTextClip(QStringLiteral("FX"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    QVERIFY(track >= 0);
    QVERIFY(clip >= 0);

    state.addEffect(track, clip, QStringLiteral("rgb_split"));
    const QList<EffectView> effects = state.selectedClipData().effects;
    QCOMPARE(effects.size(), 1);
    QCOMPARE(state.selectedClipEffects().size(), 1);
    QCOMPARE(effects.first().catalogId, QStringLiteral("rgb_split"));
    QCOMPARE(effects.first().label, QStringLiteral("RGB Split"));
    QCOMPARE(videoEffectsOf(*state.project(),
                            state.project()->tracks()[track].clips[clip]).size(), 1);

    state.removeEffect(track, clip, 0);
    QCOMPARE(state.selectedClipData().effects.size(), 0);
    QCOMPARE(state.selectedClipEffects().size(), 0);
    QCOMPARE(videoEffectsOf(*state.project(),
                            state.project()->tracks()[track].clips[clip]).size(), 0);
}

void EditorStateTest::multiSelectClipboardGuidesAndShortcuts()
{
    AssetLibrary library;
    AppController state(&library);

    state.addTextClip(QStringLiteral("A"), 0.0);
    state.addTextClip(QStringLiteral("B"), 2.0);

    const int track = state.selectedTrack();
    QVERIFY(track >= 0);

    // Build a two-clip selection.
    state.selectClip(track, 0);
    state.addToSelection(track, 1);
    QCOMPARE(state.selection().size(), 2);
    QVERIFY(state.selectionContains(track, 0));
    QVERIFY(state.selectionContains(track, 1));

    // Copy/paste at playhead keeps both clips.
    state.setPlayheadSeconds(10.0);
    state.copySelection();
    state.pasteAtPlayhead();
    QCOMPARE(state.tracks().at(track).clips.size(), 4);

    // Nudge and cut do not crash and remain undoable.
    state.nudgeSelection(0.25);
    QVERIFY(state.undoAvailable());
    state.cutSelection();
    QVERIFY(state.tracks().at(track).clips.size() <= 2);

    // Guides state is writable.
    state.preview()->setGuidesEnabled(true);
    QCOMPARE(state.preview()->guidesEnabled(), true);
    state.setGuideSetActive(QStringLiteral("safe"), true);
    QVERIFY(!state.guideItems().isEmpty());

    // Shortcut/action layer wiring.
    state.setShortcut(QStringLiteral("nudgeRight"), QStringLiteral("Ctrl+Alt+Shift+Right"));
    QCOMPARE(state.shortcutFor(QStringLiteral("nudgeRight")), QStringLiteral("Ctrl+Alt+Shift+Right"));

    bool found = false;
    for (const drift::KeymapAction &action : state.actions()) {
        if (action.id != QStringLiteral("nudgeRight"))
            continue;
        QCOMPARE(action.shortcut, QStringLiteral("Ctrl+Alt+Shift+Right"));
        found = true;
    }
    QVERIFY(found);

    state.triggerAction(QStringLiteral("toggleGuides"));
    QCOMPARE(state.preview()->guidesEnabled(), false);
}

static void appendAdjacentShapeClips(drift::Project &project, drift::TimeUs gapUs = 0)
{
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clipA;
    clipA.id = QStringLiteral("clip-a");
    clipA.type = drift::ClipType::Shape;
    clipA.timelineStart = 0;
    clipA.timelineDuration = drift::secondsToUs(2.0);

    drift::Clip clipB;
    clipB.id = QStringLiteral("clip-b");
    clipB.type = drift::ClipType::Shape;
    clipB.timelineStart = clipA.timelineEnd() + gapUs;
    clipB.timelineDuration = drift::secondsToUs(2.0);

    project.tracks()[0].clips.append(clipA);
    project.tracks()[0].clips.append(clipB);
}

static void appendCombinedVideoClip(drift::Project &project)
{
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-video");
    asset.path = QStringLiteral("/tmp/video.mp4");
    asset.name = QStringLiteral("Video");
    asset.kind = drift::MediaKind::Video;
    asset.durationUs = drift::secondsToUs(4.0);
    asset.sampleRate = 48000;
    asset.channels = 2;
    project.assets().insert(asset.id, asset);
    project.assetOrder().append(asset.id);

    drift::Clip video;
    video.id = QStringLiteral("clip-video");
    video.assetId = asset.id;
    video.type = drift::ClipType::Video;
    video.name = asset.name;
    video.path = asset.path;
    video.timelineStart = 0;
    video.timelineDuration = drift::secondsToUs(4.0);
    video.srcIn = 0;
    video.srcOut = drift::secondsToUs(4.0);

    project.tracks()[0].clips.append(video);
}

static void appendLinkedVideoAudioPair(drift::Project &project)
{
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-video");
    asset.path = QStringLiteral("/tmp/video.mp4");
    asset.name = QStringLiteral("Video");
    asset.kind = drift::MediaKind::Video;
    asset.durationUs = drift::secondsToUs(4.0);
    asset.sampleRate = 48000;
    asset.channels = 2;
    project.assets().insert(asset.id, asset);
    project.assetOrder().append(asset.id);

    const QString linkId = QStringLiteral("link-1");

    drift::Clip video;
    video.id = QStringLiteral("clip-video");
    video.linkId = linkId;
    video.suppressEmbeddedAudio = true;
    video.assetId = asset.id;
    video.type = drift::ClipType::Video;
    video.name = asset.name;
    video.path = asset.path;
    video.timelineStart = 0;
    video.timelineDuration = drift::secondsToUs(4.0);
    video.srcIn = 0;
    video.srcOut = drift::secondsToUs(4.0);

    drift::Clip audio;
    audio.id = QStringLiteral("clip-audio");
    audio.linkId = linkId;
    audio.assetId = asset.id;
    audio.type = drift::ClipType::Audio;
    audio.name = asset.name;
    audio.path = asset.path;
    audio.timelineStart = 0;
    audio.timelineDuration = drift::secondsToUs(4.0);
    audio.srcIn = 0;
    audio.srcOut = drift::secondsToUs(4.0);

    project.tracks()[0].clips.append(video);
    project.tracks()[1].clips.append(audio);
}

// Separating audio and unlinking are two different operations: a combined clip carries its audio
// inside the video clip and has nothing to unlink, and separating it produces a linked pair that
// still moves together until the link itself is broken.
static void appendSubtitleLane(drift::Project &project)
{
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    const double starts[] = {0.0, 5.0, 12.0};
    for (int i = 0; i < 3; ++i) {
        drift::Clip clip;
        clip.id = QStringLiteral("sub-%1").arg(i);
        clip.type = drift::ClipType::Subtitle;
        clip.timelineStart = drift::secondsToUs(starts[i]);
        clip.timelineDuration = drift::secondsToUs(2.0);
        clip.srcOut = clip.timelineDuration;
        clip.textStyle.pixelSize = 40 + i;
        clip.subtitleCues = {drift::SubtitleCue{0, drift::secondsToUs(1.0), QStringLiteral("cue %1").arg(i), {}, {}, {}, {}}};
        project.tracks()[0].clips.append(clip);
    }
}

static ClipRefView clipPair(int track, int clip)
{
    return {track, clip};
}

void EditorStateTest::mergeSelectedSubtitleClips()
{
    AssetLibrary library;
    AppController state(&library);
    appendSubtitleLane(*state.project());

    state.setSelection({clipPair(0, 2), clipPair(0, 0), clipPair(0, 1)});
    QVERIFY(state.canMergeSelection());
    state.mergeSelectedClips();

    const QList<drift::Clip> &clips = state.project()->tracks().at(0).clips;
    QCOMPARE(clips.size(), 1);
    const drift::Clip &merged = clips.at(0);
    QCOMPARE(merged.id, QStringLiteral("sub-0"));
    QCOMPARE(merged.textStyle.pixelSize, 40);
    QCOMPARE(merged.timelineStart, drift::TimeUs{0});
    QCOMPARE(merged.timelineDuration, drift::secondsToUs(14.0));
    QCOMPARE(merged.subtitleCues.size(), 3);
    QCOMPARE(merged.subtitleCues.at(1).startUs, drift::secondsToUs(5.0));
    QCOMPARE(merged.subtitleCues.at(2).startUs, drift::secondsToUs(12.0));
    QCOMPARE(merged.subtitleCues.at(2).text, QStringLiteral("cue 2"));

    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 3);
}

void EditorStateTest::mergeAllSubtitlesOnTrackIgnoresSelection()
{
    AssetLibrary library;
    AppController state(&library);
    appendSubtitleLane(*state.project());

    state.selectClip(0, 1);
    QVERIFY(!state.canMergeSelection());
    QVERIFY(state.canMergeAllSubtitlesOnTrack(0));
    QVERIFY(!state.canMergeAllSubtitlesOnTrack(3));
    state.mergeAllSubtitlesOnTrack(0);

    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).subtitleCues.size(), 3);
    QVERIFY(!state.canMergeAllSubtitlesOnTrack(0));
}

void EditorStateTest::mergeTwoMediaClipsUnchanged()
{
    AssetLibrary library;
    AppController state(&library);
    appendCombinedVideoClip(*state.project());
    drift::Track &track = state.project()->tracks()[0];
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(track.clips[0], tail, drift::secondsToUs(2.0)));
    tail.id = QStringLiteral("clip-video-tail");
    track.clips.append(tail);
    drift::Clip third = tail;
    third.id = QStringLiteral("clip-video-third");
    third.timelineStart = drift::secondsToUs(10.0);
    track.clips.append(third);

    state.setSelection({clipPair(0, 0), clipPair(0, 1), clipPair(0, 2)});
    QVERIFY(!state.canMergeSelection());

    state.setSelection({clipPair(0, 0), clipPair(0, 1)});
    QVERIFY(state.canMergeSelection());
    state.mergeSelectedClips();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineDuration, drift::secondsToUs(4.0));
}

void EditorStateTest::exportSubtitleFileTimelineTimes()
{
    AssetLibrary library;
    AppController state(&library);
    appendSubtitleLane(*state.project());
    state.project()->tracks()[0].clips[2].timelineStart = drift::secondsToUs(90.0);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString local = dir.filePath(QStringLiteral("local.srt"));
    const QString absolute = dir.filePath(QStringLiteral("absolute.srt"));
    QVERIFY(state.exportSubtitleFile(0, 2, QUrl::fromLocalFile(local)));
    QVERIFY(state.exportSubtitleFile(0, 2, QUrl::fromLocalFile(absolute), true));

    auto read = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    };
    QVERIFY(read(local).contains(QStringLiteral("00:00:00,000 --> 00:00:01,000")));
    QVERIFY(read(absolute).contains(QStringLiteral("00:01:30,000 --> 00:01:31,000")));
}

static void fillCues(drift::Project &project, int count)
{
    appendSubtitleLane(project);
    drift::Clip &clip = project.tracks()[0].clips[0];
    clip.timelineDuration = drift::secondsToUs(60.0);
    clip.subtitleCues.clear();
    for (int i = 0; i < count; ++i) {
        clip.subtitleCues.append(drift::SubtitleCue{drift::secondsToUs(i * 2.0), drift::secondsToUs(i * 2.0 + 1.0),
                                                    QStringLiteral("cue %1").arg(i), {}, {}, {}, {}});
    }
}

void EditorStateTest::subtitleApplyTextIsOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    fillCues(*state.project(), 3);
    SubtitleController *subs = state.subtitles();

    const QString srt = QStringLiteral("1\n00:00:00,000 --> 00:00:01,500\nhello\n\n2\n00:00:03,000 --> 00:00:04,000\nworld\n");
    QCOMPARE(subs->detectFormat(srt), QStringLiteral("srt"));
    QCOMPARE(subs->parseText(srt, QStringLiteral("srt")).count(), 2);
    QVERIFY(subs->applyText(0, 0, srt, QStringLiteral("srt"), false));
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.size(), 2);
    QCOMPARE(subs->cues(0, 0).size(), 2);
    state.undo();
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.size(), 3);

    const QString vtt = QStringLiteral("WEBVTT\n\n00:00.000 --> 00:01.000\nonly\n");
    QCOMPARE(subs->detectFormat(QStringLiteral("\n  WEBVTT\n")), QStringLiteral("vtt"));
    QVERIFY(subs->applyText(0, 0, vtt, QStringLiteral("vtt"), false));
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.size(), 1);
    state.undo();
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.size(), 3);

    QVERIFY(!subs->applyText(0, 0, QStringLiteral("garbage"), QStringLiteral("srt"), false));
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.size(), 3);

    const QString text = subs->cuesText(0, 0, QStringLiteral("srt"), false);
    QVERIFY(subs->applyText(0, 0, text, QStringLiteral("srt"), false));
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.size(), 3);
}

void EditorStateTest::subtitleWordEditsAreUndoableAndLock()
{
    AssetLibrary library;
    AppController state(&library);
    fillCues(*state.project(), 2);
    SubtitleController *subs = state.subtitles();
    auto &cues = state.project()->tracks()[0].clips[0].subtitleCues;
    cues[0].text = QStringLiteral("alpha beta gamma delta");
    cues[0].endUs = drift::secondsToUs(4.0);
    const auto words = [&]() { return state.project()->tracks()[0].clips[0].subtitleCues.at(0).words; };
    const auto cueText = [&](int i) { return state.project()->tracks()[0].clips[0].subtitleCues.at(i).text; };
    const auto cueCount = [&]() { return state.project()->tracks()[0].clips[0].subtitleCues.size(); };

    QVERIFY(subs->setWord(0, 0, 0, 1, {{QStringLiteral("role"), 2}}));
    QCOMPARE(words().size(), 4);
    QCOMPARE(words().at(1).role, 2);
    QVERIFY(words().at(1).locked);
    QVERIFY(!words().at(0).locked);
    state.undo();
    QVERIFY(words().isEmpty());

    QVERIFY(subs->setWord(0, 0, 0, 1, {{QStringLiteral("start"), 0.0}, {QStringLiteral("end"), 99.0}}));
    QCOMPARE(words().at(1).startUs, words().at(0).endUs);
    QCOMPARE(words().at(1).endUs, words().at(2).startUs);
    QVERIFY(words().at(1).locked);

    QVERIFY(subs->setWord(0, 0, 0, 2, {{QStringLiteral("hidden"), true}, {QStringLiteral("emoji"), QStringLiteral("X")},
                                       {QStringLiteral("style"), QVariantMap{{QStringLiteral("color"), QStringLiteral("#ff0000")},
                                                                             {QStringLiteral("bold"), true}}}}));
    QVERIFY(words().at(2).hidden);
    QCOMPARE(words().at(2).emoji, QStringLiteral("X"));
    QVERIFY(words().at(2).style && words().at(2).style->bold && !words().at(2).style->italic);
    QVERIFY(subs->setWord(0, 0, 0, 2, {{QStringLiteral("style"), QVariantMap{}}}));
    QVERIFY(!words().at(2).style);
    QVERIFY(subs->setWord(0, 0, 0, 3, {{QStringLiteral("text"), QStringLiteral("omega")}}));
    QCOMPARE(cueText(0), QStringLiteral("alpha beta gamma omega"));
    QVERIFY(!subs->setWord(0, 0, 0, 9, {{QStringLiteral("role"), 1}}));

    QVERIFY(subs->toggleLineBreak(0, 0, 0, 2));
    QCOMPARE(cueText(0), QStringLiteral("alpha beta\ngamma omega"));
    QCOMPARE(words().size(), 4);
    QVERIFY(subs->toggleLineBreak(0, 0, 0, 2));
    QCOMPARE(cueText(0), QStringLiteral("alpha beta gamma omega"));

    QVERIFY(subs->removeWord(0, 0, 0, 1));
    QCOMPARE(cueText(0), QStringLiteral("alpha gamma omega"));
    QCOMPARE(words().size(), 3);
    state.undo();
    QCOMPARE(cueText(0), QStringLiteral("alpha beta gamma omega"));

    QVERIFY(subs->splitCueAtWord(0, 0, 0, 2));
    QCOMPARE(cueCount(), 3);
    QCOMPARE(cueText(0), QStringLiteral("alpha beta"));
    QCOMPARE(cueText(1), QStringLiteral("gamma omega"));
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.at(0).endUs,
             state.project()->tracks()[0].clips[0].subtitleCues.at(1).startUs);
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.at(1).words.size(), 2);
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.at(1).words.at(0).startUs, drift::TimeUs(0));
    QVERIFY(!subs->splitCueAtWord(0, 0, 0, 0));

    QVERIFY(subs->mergeCueWithNext(0, 0, 0));
    QCOMPARE(cueCount(), 3 - 1);
    QCOMPARE(cueText(0), QStringLiteral("alpha beta gamma omega"));
    QCOMPARE(words().size(), 4);
    QCOMPARE(words().at(2).text, QStringLiteral("gamma"));
    QVERIFY(words().at(2).startUs >= words().at(1).endUs);
    QVERIFY(!subs->mergeCueWithNext(0, 0, 1));
    state.undo();
    QCOMPARE(cueCount(), 3);

    state.undo();
    QCOMPARE(cueCount(), 2);
    QCOMPARE(cueText(0), QStringLiteral("alpha beta gamma omega"));

    QCOMPARE(subs->addCueAfter(0, 0, 0), 1);
    QCOMPARE(cueCount(), 3);
    QCOMPARE(cueText(1), QString());
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.at(1).startUs, drift::secondsToUs(2.0));
    state.undo();
    QCOMPARE(cueCount(), 2);
}

void EditorStateTest::subtitleApplyTextExtendsClipDuration()
{
    AssetLibrary library;
    AppController state(&library);
    fillCues(*state.project(), 2);
    const drift::TimeUs before = state.project()->tracks()[0].clips[0].timelineDuration;

    const QString srt = QStringLiteral("1\n00:00:00,000 --> 00:01:30,000\nlong\n");
    QVERIFY(state.subtitles()->applyText(0, 0, srt, QStringLiteral("srt"), false));
    QCOMPARE(state.project()->tracks()[0].clips[0].timelineDuration, drift::secondsToUs(90.0));
    QCOMPARE(state.project()->tracks()[0].clips[0].srcOut, drift::secondsToUs(90.0));
    state.undo();
    QCOMPARE(state.project()->tracks()[0].clips[0].timelineDuration, before);
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.size(), 2);
}

void EditorStateTest::subtitleApplyTextKeepsSourceWhenStartMatches()
{
    AssetLibrary library;
    AppController state(&library);
    fillCues(*state.project(), 2);
    auto &cues = state.project()->tracks()[0].clips[0].subtitleCues;
    cues[0].source = QStringLiteral("a");
    cues[1].source = QStringLiteral("b");

    const QString srt = QStringLiteral("1\n00:00:00,010 --> 00:00:01,000\nx\n\n2\n00:00:05,000 --> 00:00:06,000\ny\n");
    QVERIFY(state.subtitles()->applyText(0, 0, srt, QStringLiteral("srt"), false));
    const auto &after = state.project()->tracks()[0].clips[0].subtitleCues;
    QCOMPARE(after.at(0).source, QStringLiteral("a"));
    QVERIFY(after.at(1).source.isEmpty());
}

void EditorStateTest::subtitleToolsScopePreviewAndUndo()
{
    AssetLibrary library;
    AppController state(&library);
    fillCues(*state.project(), 4);
    SubtitleController *subs = state.subtitles();
    state.selectClip(0, 0);

    subs->setSelectedCues({1, 2});
    QCOMPARE(subs->previewShift(0, 0, 1, 0.5, 0), 2);
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.at(1).startUs, drift::secondsToUs(2.0));
    QCOMPARE(subs->applyShift(0, 0, 1, 0.5, 0), 2);
    const auto &cues = state.project()->tracks()[0].clips[0].subtitleCues;
    QCOMPARE(cues.at(0).startUs, drift::secondsToUs(0.0));
    QCOMPARE(cues.at(1).startUs, drift::secondsToUs(2.5));
    QCOMPARE(cues.at(2).startUs, drift::secondsToUs(4.5));
    state.undo();
    QCOMPARE(state.project()->tracks()[0].clips[0].subtitleCues.at(1).startUs, drift::secondsToUs(2.0));

    QCOMPARE(subs->applyShift(0, 0, 0, 0.0, 0), 0);
    QCOMPARE(subs->previewShift(0, 0, 0, 1.0, 0), 4);
    QCOMPARE(subs->previewShift(0, 0, 0, 1.0, 0), subs->applyShift(0, 0, 0, 1.0, 0));
}

void EditorStateTest::subtitleSelectionModes()
{
    AssetLibrary library;
    AppController state(&library);
    fillCues(*state.project(), 6);
    SubtitleController *subs = state.subtitles();
    state.selectClip(0, 0);

    subs->selectCue(2, 0);
    QCOMPARE(subs->selectedCues(), QList<int>{2});
    QCOMPARE(state.selectedSubtitleCue(), 2);
    subs->selectCue(4, 1);
    QCOMPARE(subs->selectedCues(), (QList<int>{2, 4}));
    subs->selectCue(2, 1);
    QCOMPARE(subs->selectedCues(), QList<int>{4});
    subs->selectCue(1, 0);
    subs->selectCue(3, 2);
    QCOMPARE(subs->selectedCues(), (QList<int>{1, 2, 3}));
    QCOMPARE(subs->anchorCue(), 1);
    subs->selectAll(0, 0);
    QCOMPARE(subs->selectedCues().size(), 6);

    state.setSelectedSubtitleCue(5);
    QCOMPARE(subs->selectedCues(), QList<int>{5});

    state.selectClip(0, 1);
    QVERIFY(subs->selectedCues().isEmpty());
    QCOMPARE(state.selectedSubtitleCue(), -1);
}

void EditorStateTest::subtitleActiveCueFollowsPlayhead()
{
    AssetLibrary library;
    AppController state(&library);
    fillCues(*state.project(), 3);
    SubtitleController *subs = state.subtitles();
    QSignalSpy changed(subs, &SubtitleController::activeCueChanged);

    QCOMPARE(subs->activeCue(), -1);
    state.selectClip(0, 0);
    state.setPlayheadSeconds(0.5);
    QCOMPARE(subs->activeCue(), 0);
    QCOMPARE(changed.count(), 1);
    state.setPlayheadSeconds(0.75);
    QCOMPARE(changed.count(), 1);
    state.setPlayheadSeconds(1.5);
    QCOMPARE(subs->activeCue(), -1);
    state.setPlayheadSeconds(2.5);
    QCOMPARE(subs->activeCue(), 1);
    state.setPlayheadSeconds(3.0);
    QCOMPARE(subs->activeCue(), -1);

    state.setPlayheadSeconds(4.5);
    QCOMPARE(subs->activeCue(), 2);
    const QString srt = QStringLiteral("1\n00:00:04,000 --> 00:00:06,000\nonly\n");
    QVERIFY(subs->applyText(0, 0, srt, QStringLiteral("srt"), false));
    QCOMPARE(subs->activeCue(), 0);

    state.clearSelection();
    QCOMPARE(subs->activeCue(), -1);
}

void EditorStateTest::subtitleCueModelNotifications()
{
    AssetLibrary library;
    AppController state(&library);
    fillCues(*state.project(), 3);
    SubtitleController *subs = state.subtitles();
    auto *model = qobject_cast<QAbstractItemModel *>(subs->cueModel());
    QVERIFY(model);
    QCOMPARE(model->rowCount(), 0);

    state.selectClip(0, 0);
    QCOMPARE(model->rowCount(), 3);
    QCOMPARE(subs->count(), 3);
    const QHash<int, QByteArray> roles = model->roleNames();
    const int textRole = roles.key("text");
    const int endRole = roles.key("end");
    QCOMPARE(model->data(model->index(1, 0), textRole).toString(), QStringLiteral("cue 1"));
    QCOMPARE(model->data(model->index(1, 0), endRole).toDouble(), 3.0);

    QSignalSpy dataChanged(model, &QAbstractItemModel::dataChanged);
    QSignalSpy reset(model, &QAbstractItemModel::modelReset);
    QSignalSpy countChanged(subs, &SubtitleController::countChanged);

    state.setPlayheadSeconds(1.0);
    emit state.tracksChanged();
    QCOMPARE(dataChanged.count(), 0);
    QCOMPARE(reset.count(), 0);

    const QString srt = QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\ncue 0\n\n2\n00:00:02,000 --> 00:00:03,000\nchanged\n\n3\n00:00:04,000 --> 00:00:05,000\ncue 2\n");
    QVERIFY(subs->applyText(0, 0, srt, QStringLiteral("srt"), false));
    QCOMPARE(reset.count(), 0);
    QCOMPARE(dataChanged.count(), 1);
    QCOMPARE(dataChanged.first().at(0).toModelIndex().row(), 1);
    QCOMPARE(model->data(model->index(1, 0), textRole).toString(), QStringLiteral("changed"));

    state.undo();
    QCOMPARE(dataChanged.count(), 2);
    QCOMPARE(reset.count(), 0);

    QVERIFY(subs->applyText(0, 0, QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\nonly\n"),
                            QStringLiteral("srt"), false));
    QCOMPARE(reset.count(), 1);
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(subs->count(), 1);
    QVERIFY(countChanged.count() >= 1);

    state.clearSelection();
    QCOMPARE(model->rowCount(), 0);
}

void EditorStateTest::subtitleCueFilterModel()
{
    AssetLibrary library;
    AppController state(&library);
    fillCues(*state.project(), 4);
    SubtitleController *subs = state.subtitles();
    auto *filtered = qobject_cast<SubtitleCueFilterModel *>(subs->filteredCueModel());
    QVERIFY(filtered);
    QCOMPARE(filtered->count(), 0);

    state.selectClip(0, 0);
    QCOMPARE(filtered->rowCount(), 4);
    QCOMPARE(filtered->count(), 4);

    const int cueIndexRole = filtered->roleNames().key("cueIndex");
    const int textRole = filtered->roleNames().key("text");
    QSignalSpy countChanged(filtered, &SubtitleCueFilterModel::countChanged);

    filtered->setFilterText(QStringLiteral("CUE 2"));
    QCOMPARE(filtered->count(), 1);
    QVERIFY(countChanged.count() >= 1);
    QCOMPARE(filtered->data(filtered->index(0, 0), cueIndexRole).toInt(), 2);
    QCOMPARE(filtered->rowForCue(2), 0);
    QCOMPARE(filtered->rowForCue(1), -1);
    QCOMPARE(filtered->cueAt(0), 2);
    QCOMPARE(filtered->cueAt(1), -1);

    filtered->setFilterText(QStringLiteral(" 3 "));
    QCOMPARE(filtered->count(), 1);
    QCOMPARE(filtered->cueAt(0), 3);

    filtered->setFilterText(QStringLiteral("nothing"));
    QCOMPARE(filtered->count(), 0);

    filtered->setFilterText(QStringLiteral("cue"));
    QCOMPARE(filtered->count(), 4);
    QCOMPARE(filtered->rowForCue(3), 3);

    const QString srt = QStringLiteral("1\n00:00:00,000 --> 00:00:01,000\ncue 0\n\n2\n00:00:02,000 --> 00:00:03,000\ncue 1\n\n3\n00:00:04,000 --> 00:00:05,000\nother\n\n4\n00:00:06,000 --> 00:00:07,000\ncue 3\n");
    QVERIFY(subs->applyText(0, 0, srt, QStringLiteral("srt"), false));
    QCOMPARE(filtered->count(), 3);
    QCOMPARE(filtered->rowForCue(2), -1);
    QCOMPARE(filtered->rowForCue(3), 2);
    QCOMPARE(filtered->cueAt(2), 3);
    QCOMPARE(filtered->data(filtered->index(2, 0), textRole).toString(), QStringLiteral("cue 3"));

    filtered->setFilterText(QStringLiteral("other"));
    QCOMPARE(filtered->count(), 1);
    QCOMPARE(filtered->cueAt(0), 2);

    filtered->setFilterText({});
    QCOMPARE(filtered->count(), 4);
}

void EditorStateTest::subtitleFileRoundTripVtt()
{
    AssetLibrary library;
    AppController state(&library);
    fillCues(*state.project(), 3);
    SubtitleController *subs = state.subtitles();

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl vtt = QUrl::fromLocalFile(dir.filePath(QStringLiteral("a.vtt")));
    QVERIFY(subs->exportFile(0, 0, vtt, false));
    QFile file(vtt.toLocalFile());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(file.readAll().startsWith("WEBVTT"));
    file.close();

    state.project()->tracks()[0].clips[0].subtitleCues.clear();
    state.project()->tracks()[0].clips[0].subtitleCues.append(drift::SubtitleCue{0, 1000, QStringLiteral("x"), {}, {}, {}, {}});
    QVERIFY(subs->importFile(0, 0, vtt));
    const auto &cues = state.project()->tracks()[0].clips[0].subtitleCues;
    QCOMPARE(cues.size(), 3);
    QCOMPARE(cues.at(2).text, QStringLiteral("cue 2"));
    QCOMPARE(cues.at(2).startUs, drift::secondsToUs(4.0));
}

void EditorStateTest::generateSubtitlesRefusesOverlappingSources()
{
    AssetLibrary library;
    AppController state(&library);
    appendCombinedVideoClip(*state.project());
    drift::Clip other = state.project()->tracks().at(0).clips.at(0);
    other.id = QStringLiteral("clip-video-2");
    other.timelineStart = drift::secondsToUs(2.0);
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks()[1].clips.append(other);

    state.setSelection({clipPair(0, 0), clipPair(1, 0)});
    QVERIFY(!state.generateSubtitlesForSelection());
    QVERIFY(!state.subtitleGenerating());
}

void EditorStateTest::editsCannotOverlapAClipCompletely()
{
    AssetLibrary library;
    AppController state(&library);
    state.setAllowClipOverlap(true);
    state.setSnapEnabled(false);

    state.addTextClip(QStringLiteral("One"), 0.0);
    state.setClipDuration(0, 0, 10.0);
    state.addTextClip(QStringLiteral("Two"), 10.0);
    state.setClipDuration(0, 1, 4.0);
    const auto clips = [&] { return state.project()->tracks().at(0).clips; };

    // Moving Two inside One is cancelled; a partial overlap is allowed.
    state.moveClip(0, 1, 3.0);
    QCOMPARE(clips().at(1).timelineStart, drift::secondsToUs(10.0));
    state.moveClip(0, 1, 7.0);
    QCOMPARE(clips().at(1).timelineStart, drift::secondsToUs(7.0));

    // Equal overlap and shortest length counts as complete.
    state.moveClip(0, 1, 6.0);
    QCOMPARE(clips().at(1).timelineStart, drift::secondsToUs(7.0));

    // Extending One's tail to Two's end, or shortening Two to inside One, is refused.
    state.trimClipRight(0, 0, 11.0);
    QCOMPARE(clips().at(0).timelineEnd(), drift::secondsToUs(10.0));
    state.trimClipRight(0, 0, 10.5);
    QCOMPARE(clips().at(0).timelineEnd(), drift::secondsToUs(10.5));
    state.setClipDuration(0, 1, 3.0);
    QCOMPARE(clips().at(1).timelineDuration, drift::secondsToUs(4.0));
}

void EditorStateTest::separateAudioFromCombinedClip()
{
    AssetLibrary library;
    AppController state(&library);
    appendCombinedVideoClip(*state.project());

    QCOMPARE(state.project()->tracks().size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);

    state.selectClip(0, 0);
    QVERIFY(state.canSeparateAudioSelection());
    QVERIFY(!state.canUnlinkSelection());
    QVERIFY(state.selectionContains(0, 0));

    state.moveClip(0, 0, 2.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(2.0));

    state.selectClip(0, 0);
    state.separateAudioFromSelection();
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(2.0));
    // The video must stop playing the audio it just handed over.
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).suppressEmbeddedAudio, true);

    const QString videoId = state.project()->tracks().at(0).clips.at(0).id;
    const QString audioId = state.project()->tracks().at(1).clips.at(0).id;
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).sourceVideoClipId, videoId);
    const QString linkId = state.project()->tracks().at(1).clips.at(0).linkId;
    QVERIFY(!linkId.isEmpty());
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).linkId, linkId);

    // The two halves come out linked: selecting and moving the video carries the audio.
    state.selectClip(0, 0);
    QVERIFY(state.canUnlinkSelection());
    QVERIFY(!state.canSeparateAudioSelection());
    QVERIFY(!state.canSeparateAudioClip(0, 0));
    QVERIFY(state.selectionContains(1, 0));
    state.moveClip(0, 0, 4.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(4.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(4.0));

    // A saved project keeps both the link and the source association.
    const auto reopenedParsed = drift::Project::fromJson(state.project()->toJson());
    QVERIFY2(reopenedParsed.has_value(), reopenedParsed ? "" : qPrintable(reopenedParsed.error()));
    const drift::Project reopened = *reopenedParsed;
    QCOMPARE(reopened.tracks().at(1).clips.at(0).sourceVideoClipId, videoId);
    QCOMPARE(reopened.tracks().at(1).clips.at(0).linkId, linkId);

    // Once unlinked, the audio moves, trims and deletes on its own.
    state.unlinkSelectedClips();
    state.selectClip(1, 0);
    QVERIFY(state.selectionContains(1, 0));
    QVERIFY(!state.selectionContains(0, 0));
    state.moveClip(1, 0, 8.0);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(8.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(4.0));
    const drift::TimeUs videoDuration = state.project()->tracks().at(0).clips.at(0).timelineDuration;
    state.setClipDuration(1, 0, 2.0);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineDuration, drift::secondsToUs(2.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineDuration, videoDuration);
    state.deleteSelectedClip();
    QVERIFY(state.project()->tracks().at(1).clips.isEmpty());
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).id, videoId);
    QVERIFY(state.project()->tracks().at(0).clips.at(0).suppressEmbeddedAudio);
    state.undo();
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).id, audioId);
}


// Delete follows the same relationship semantics as move/trim:
//
//   linked video + audio
//       deleting either side removes the complete pair.
//
//   unlinked video + audio
//       deleting one side leaves the other side untouched.
void EditorStateTest::deleteLinkedPairTogetherAndUnlinkedClipAlone()
{
    auto countClipsOfType =
        [](const drift::Project &project,
           drift::ClipType type) {

        int count = 0;

        for (const drift::Track &track : project.tracks()) {
            for (const drift::Clip &clip : track.clips) {
                if (clip.type == type)
                    ++count;
            }
        }

        return count;
    };

    AssetLibrary library;
    AppController state(&library);

    appendLinkedVideoAudioPair(
        *state.project());

    QCOMPARE(
        countClipsOfType(
            *state.project(),
            drift::ClipType::Video),
        1);

    QCOMPARE(
        countClipsOfType(
            *state.project(),
            drift::ClipType::Audio),
        1);

    // --------------------------------------------------------
    // LINKED:
    // selecting the audio and deleting it must remove BOTH.
    // --------------------------------------------------------

    state.selectClip(1, 0);

    QVERIFY(
        state.canUnlinkSelection());

    state.deleteSelectedClip();

    QCOMPARE(
        countClipsOfType(
            *state.project(),
            drift::ClipType::Video),
        0);

    QCOMPARE(
        countClipsOfType(
            *state.project(),
            drift::ClipType::Audio),
        0);

    // The pair deletion is one project edit.
    state.undo();

    QCOMPARE(
        countClipsOfType(
            *state.project(),
            drift::ClipType::Video),
        1);

    QCOMPARE(
        countClipsOfType(
            *state.project(),
            drift::ClipType::Audio),
        1);

    // --------------------------------------------------------
    // UNLINK:
    // break the relationship first.
    // --------------------------------------------------------

    state.selectClip(0, 0);

    QVERIFY(
        state.canUnlinkSelection());

    state.unlinkSelectedClips();

    QVERIFY(
        !state.canUnlinkSelection());

    // Re-select ONLY the audio after unlinking.
    //
    // The track indexes remain Video 0 / Audio 1 here.
    state.selectClip(1, 0);

    QCOMPARE(
        state.selection().size(),
        1);

    // --------------------------------------------------------
    // UNLINKED:
    // Delete must remove ONLY the audio.
    // --------------------------------------------------------

    state.deleteSelectedClip();

    QCOMPARE(
        countClipsOfType(
            *state.project(),
            drift::ClipType::Video),
        1);

    QCOMPARE(
        countClipsOfType(
            *state.project(),
            drift::ClipType::Audio),
        0);

    // Undo restores just that audio deletion.
    state.undo();

    QCOMPARE(
        countClipsOfType(
            *state.project(),
            drift::ClipType::Video),
        1);

    QCOMPARE(
        countClipsOfType(
            *state.project(),
            drift::ClipType::Audio),
        1);

    // They must remain unlinked after undoing only the deletion.
    state.selectClip(0, 0);

    QVERIFY(
        !state.canUnlinkSelection());
}

void EditorStateTest::linkedFadeCurveSyncsPartner()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());

    state.setClipFade(0, 0, 0.8, 0.4);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).fadeInUs, drift::secondsToUs(0.8));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).fadeInUs, drift::secondsToUs(0.8));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).fadeOutUs, drift::secondsToUs(0.4));

    state.setClipFadeCurve(0, 0, QStringLiteral("both"), QStringLiteral("equalPower"));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).fadeInCurve, drift::FadeCurve::EqualPower);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).fadeInCurve, drift::FadeCurve::EqualPower);

    state.beginPreviewDrag(QStringLiteral("Adjust fade"));
    state.previewSetClipFade(0, 0, 1.0, 0.5);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).fadeInUs, drift::secondsToUs(1.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).fadeOutUs, drift::secondsToUs(0.5));
    state.commitPreviewDrag();
}

void EditorStateTest::customFadeCurveSessionApplyAndCancel()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    state.setClipFade(0, 0, 1.0, 0.0);
    state.setClipFadeCurve(0, 0, QStringLiteral("both"), QStringLiteral("linear"));

    state.curves()->beginFade(0, 0, QStringLiteral("in"));
    QVERIFY(state.curves()->fadeActive());
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).fadeInCurve, drift::FadeCurve::Custom);

    state.curves()->setFadePoints(QList<FadeCurvePoint>{{0.0, 0.0}, {0.5, 0.2}, {1.0, 1.0}});
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).fadeInCurve, drift::FadeCurve::Custom);
    QVERIFY(qAbs(state.project()->tracks().at(0).clips.at(0).fadeInShape.gainAt(0.5) - 0.2) < 1e-6);

    state.curves()->endFade();
    QVERIFY(!state.curves()->fadeActive());
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).fadeInCurve, drift::FadeCurve::Linear);

    state.curves()->beginFade(0, 0, QStringLiteral("in"));
    state.curves()->setFadePoints(QList<FadeCurvePoint>{{0.0, 0.0}, {0.5, 0.75}, {1.0, 1.0}});
    state.curves()->applyFade();
    QVERIFY(!state.curves()->fadeActive());
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).fadeInCurve, drift::FadeCurve::Custom);
    QVERIFY(qAbs(state.project()->tracks().at(0).clips.at(0).fadeInShape.gainAt(0.5) - 0.75) < 1e-6);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).fadeInCurve, drift::FadeCurve::Custom);
    QVERIFY(qAbs(state.project()->tracks().at(1).clips.at(0).fadeInShape.gainAt(0.5) - 0.75) < 1e-6);
}


// Audio separation must mirror the vertical video hierarchy, regardless of the
// order in which the user performs the operation.
//
// Separate in deliberately scrambled order:
//
//     Video 3
//     Video 1
//     Video 2
//
// The final layout must still be:
//
//     Video 1
//     Video 2
//     Video 3
//     Audio 1
//     Audio 2
//     Audio 3
//
// Each audio clip knows its source video without being linked for editing.
void EditorStateTest::separatedAudioTracksMirrorVideoHierarchy()
{
    AssetLibrary library;
    AppController state(&library);

    drift::Project *project = state.project();
    project->tracks().clear();

    for (int i = 0; i < 3; ++i) {
        const QString suffix = QString::number(i + 1);
        const QString assetId =
            QStringLiteral("hierarchy-asset-%1").arg(suffix);

        drift::MediaAsset asset;
        asset.id = assetId;
        asset.name =
            QStringLiteral("video-%1.mp4").arg(suffix);
        asset.path =
            QStringLiteral("/tmp/video-%1.mp4").arg(suffix);
        asset.kind = drift::MediaKind::Video;
        asset.durationUs = drift::secondsToUs(5.0);
        asset.hasAudioKnown = true;
        asset.hasAudio = true;
        asset.channels = 2;
        asset.sampleRate = 48000;

        project->assets().insert(asset.id, asset);
        project->assetOrder().append(asset.id);

        drift::Clip clip;
        clip.id =
            QStringLiteral("hierarchy-video-%1").arg(suffix);
        clip.assetId = asset.id;
        clip.name = asset.name;
        clip.path = asset.path;
        clip.type = drift::ClipType::Video;
        clip.timelineStart = 0;
        clip.timelineDuration = drift::secondsToUs(5.0);
        clip.srcIn = 0;
        clip.srcOut = drift::secondsToUs(5.0);

        drift::Track track;
        track.type = drift::TrackType::Video;
        track.clips.append(clip);

        project->tracks().append(track);
    }

    library.syncToProject();

    QCOMPARE(project->tracks().size(), 3);

    // Intentionally separate out of visual order.
    state.selectClip(2, 0);
    state.separateAudioFromSelection();

    state.selectClip(0, 0);
    state.separateAudioFromSelection();

    state.selectClip(1, 0);
    state.separateAudioFromSelection();

    QCOMPARE(project->tracks().size(), 6);

    // Videos stay grouped at the top.
    for (int i = 0; i < 3; ++i) {
        QCOMPARE(
            project->tracks().at(i).type,
            drift::TrackType::Video);

        QCOMPARE(
            project->tracks().at(i).clips.size(),
            1);
    }

    // Audio stays grouped below the videos.
    for (int i = 0; i < 3; ++i) {
        const int audioTrackIndex = 3 + i;

        QCOMPARE(
            project->tracks().at(audioTrackIndex).type,
            drift::TrackType::Audio);

        QCOMPARE(
            project->tracks().at(audioTrackIndex).clips.size(),
            1);

        const drift::Clip &video =
            project->tracks().at(i).clips.at(0);

        const drift::Clip &audio =
            project->tracks().at(audioTrackIndex).clips.at(0);

        QCOMPARE(audio.assetId, video.assetId);

        QVERIFY(!video.linkId.isEmpty());
        QCOMPARE(audio.linkId, video.linkId);
        QCOMPARE(audio.sourceVideoClipId, video.id);

        QVERIFY(video.suppressEmbeddedAudio);
    }

    // One undo reverts only the most recent separation.
    state.undo();

    QCOMPARE(project->tracks().size(), 5);

    // Redo must reconstruct exactly the same hierarchy.
    state.redo();

    QCOMPARE(project->tracks().size(), 6);

    for (int i = 0; i < 3; ++i) {
        QCOMPARE(
            project->tracks().at(i).type,
            drift::TrackType::Video);

        QCOMPARE(
            project->tracks().at(3 + i).type,
            drift::TrackType::Audio);

        QCOMPARE(
            project->tracks().at(3 + i).clips.at(0).sourceVideoClipId,
            project->tracks().at(i).clips.at(0).id);
    }
}

void EditorStateTest::linkedAudioUnlinkAndMove()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());

    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);

    state.selectClip(0, 0);
    QVERIFY(state.canUnlinkSelection());
    QVERIFY(state.selectionContains(0, 0));

    // Linked: moving the video carries its audio along.
    state.moveClip(0, 0, 2.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(2.0));

    state.selectClip(0, 0);
    state.unlinkSelectedClips();
    QVERIFY(!state.canUnlinkSelection());

    // Unlinked: the audio stays where it was.
    state.moveClip(0, 0, 0.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(0.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(2.0));
}

// Link joins clips that did not come from the same media. They move and split together, and a
// trim moves the partner's matching edge by the same amount instead of copying the video's timing.
void EditorStateTest::linkUnrelatedClipsMoveTogetherKeepTiming()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());

    // Start from two unlinked clips of different lengths.
    drift::Clip &video = state.project()->tracks()[0].clips[0];
    drift::Clip &audio = state.project()->tracks()[1].clips[0];
    video.linkId.clear();
    audio.linkId.clear();
    audio.timelineStart = drift::secondsToUs(1.0);
    audio.timelineDuration = drift::secondsToUs(2.0);
    audio.srcIn = drift::secondsToUs(0.5);
    audio.srcOut = drift::secondsToUs(2.5);

    state.selectClip(0, 0);
    QVERIFY(!state.canLinkSelection());
    state.addToSelection(1, 0);
    QVERIFY(state.canLinkSelection());

    state.linkSelectedClips();
    QVERIFY(state.canUnlinkSelection());
    QVERIFY(!state.canLinkSelection());
    const QString linkId = state.project()->tracks().at(0).clips.at(0).linkId;
    QVERIFY(!linkId.isEmpty());
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).linkId, linkId);

    // Moving the video carries the audio by the same delta, offset preserved.
    state.selectClip(0, 0);
    state.moveClip(0, 0, 3.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(3.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(4.0));

    // Trimming the video's end pulls the audio's end in by the same second.
    state.setSnapEnabled(false);
    state.trimClipRight(0, 0, 6.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineDuration, drift::secondsToUs(3.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(4.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineDuration, drift::secondsToUs(1.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).srcIn, drift::secondsToUs(0.5));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).srcOut, drift::secondsToUs(1.5));

    // And its start, the same way: both lose half a second from the head.
    state.trimClipLeft(0, 0, 3.5);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(3.5));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(4.5));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineDuration, drift::secondsToUs(0.5));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).srcIn, drift::secondsToUs(1.0));

    // Extending the video back out extends the audio too, never past its media.
    state.trimClipLeft(0, 0, 3.0);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(4.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).srcIn, drift::secondsToUs(0.5));

    state.unlinkSelectedClips();
    QVERIFY(!state.canUnlinkSelection());
    QVERIFY(state.project()->tracks().at(1).clips.at(0).linkId.isEmpty());
    QVERIFY(!state.project()->tracks().at(1).clips.at(0).linkLoose);
    state.moveClip(0, 0, 0.0);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(4.0));
}

void EditorStateTest::pastedAndDuplicatedClipsAreNotLinkedToTheOriginal()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    const QString originalLink = state.project()->tracks().at(0).clips.at(0).linkId;
    state.project()->tracks()[1].clips[0].sourceVideoClipId = QStringLiteral("clip-video");

    // The pasted pair is linked to itself, not to the pair it was copied from.
    state.selectClip(0, 0);
    state.copySelection();
    state.setPlayheadSeconds(10.0);
    state.pasteAtPlayhead();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 2);
    const QString pastedLink = state.project()->tracks().at(0).clips.at(1).linkId;
    QVERIFY(!pastedLink.isEmpty());
    QVERIFY(pastedLink != originalLink);
    QCOMPARE(state.project()->tracks().at(1).clips.at(1).linkId, pastedLink);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).linkId, originalLink);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).linkId, originalLink);
    QCOMPARE(state.project()->tracks().at(1).clips.at(1).sourceVideoClipId,
             state.project()->tracks().at(0).clips.at(1).id);

    // A duplicate comes in on its own, and moving it leaves the original's audio alone.
    state.selectClip(0, 0);
    state.duplicateSelectedClip();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 3);
    QVERIFY(state.project()->tracks().at(0).clips.at(2).linkId.isEmpty());
    state.selectClip(1, 0);
    state.duplicateSelectedClip();
    QVERIFY(state.project()->tracks().at(1).clips.at(2).linkId.isEmpty());
    QVERIFY(state.project()->tracks().at(1).clips.at(2).sourceVideoClipId.isEmpty());
    state.moveClip(0, 2, 20.0);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, 0);
}

void EditorStateTest::copiedExtractedAudioPointsAtTheCopiedVideo()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    // An extracted pair: the audio remembers its video but the two are not A/V linked.
    for (drift::Track &track : state.project()->tracks()) {
        for (drift::Clip &clip : track.clips)
            clip.linkId.clear();
    }
    state.project()->tracks()[1].clips[0].sourceVideoClipId = QStringLiteral("clip-video");

    // Pasted together, the audio copy follows the video copy.
    state.selectClip(0, 0);
    state.addToSelection(1, 0);
    state.copySelection();
    state.setPlayheadSeconds(10.0);
    state.pasteAtPlayhead();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 2);
    const drift::Clip &videoCopy = state.project()->tracks().at(0).clips.at(1);
    const drift::Clip &audioCopy = state.project()->tracks().at(1).clips.at(1);
    QVERIFY(videoCopy.id != QStringLiteral("clip-video"));
    QCOMPARE(audioCopy.sourceVideoClipId, videoCopy.id);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).sourceVideoClipId, QStringLiteral("clip-video"));

    // Pasting the audio alone must not point it at the original video.
    state.selectClip(1, 0);
    state.copySelection();
    state.setPlayheadSeconds(20.0);
    state.pasteAtPlayhead();
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 3);
    QVERIFY(state.project()->tracks().at(1).clips.at(2).sourceVideoClipId.isEmpty());

    // Neither does duplicating it.
    state.selectClip(1, 0);
    state.duplicateSelectedClip();
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 4);
    QVERIFY(state.project()->tracks().at(1).clips.at(3).sourceVideoClipId.isEmpty());
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).sourceVideoClipId, QStringLiteral("clip-video"));
}

// The editor drives one session for two different shapes, so the mode has to survive begin/apply
// rather than being forced back to Custom the way it was before bezier existed.
void EditorStateTest::bezierFadeCurveSessionKeepsItsMode()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    state.setClipFade(0, 0, 1.0, 0.0);
    state.setClipFadeCurve(0, 0, QStringLiteral("both"), QStringLiteral("linear"));

    state.curves()->beginFade(0, 0, QStringLiteral("in"));
    QCOMPARE(state.curves()->fadeMode(), QStringLiteral("points"));

    state.curves()->setFadeHandles(0.42, 0.0, 1.0, 1.0);
    QCOMPARE(state.curves()->fadeMode(), QStringLiteral("bezier"));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).fadeInCurve, drift::FadeCurve::Bezier);
    state.curves()->applyFade();
    QVERIFY(!state.curves()->fadeActive());

    const drift::Clip &clip = state.project()->tracks().at(0).clips.at(0);
    QCOMPARE(clip.fadeInCurve, drift::FadeCurve::Bezier);
    QCOMPARE(clip.fadeInShape.handle1(), QPointF(0.42, 0.0));
    // Ease-in: the halfway gain sits below the diagonal.
    QVERIFY(clip.fadeInShape.bezierAt(0.5) < 0.5);
    // The linked audio partner follows.
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).fadeInCurve, drift::FadeCurve::Bezier);

    // Reopening lands back in bezier rather than silently converting to a polyline.
    state.curves()->beginFade(0, 0, QStringLiteral("in"));
    QCOMPARE(state.curves()->fadeMode(), QStringLiteral("bezier"));
    QCOMPARE(state.curves()->fadeHandles().at(0), 0.42);

    // Switching to points inside the same session commits the polyline instead.
    state.curves()->setFadePoints(QList<FadeCurvePoint>{{0.0, 0.0}, {0.5, 0.9}, {1.0, 1.0}});
    QCOMPARE(state.curves()->fadeMode(), QStringLiteral("points"));
    state.curves()->applyFade();
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).fadeInCurve, drift::FadeCurve::Custom);
}

void EditorStateTest::transitionCurveSessionApplyAndCancel()
{
    AssetLibrary library;
    AppController state(&library);
    appendAdjacentShapeClips(*state.project(), 500);
    state.selectClip(0, 0);
    state.addTransition(0, 0, QStringLiteral("wipe_left"), 0.5);

    const QString id = state.project()->tracks().at(0).transitions.at(0).id;
    QCOMPARE(state.project()->tracks().at(0).transitions.at(0).easingCurve,
             drift::FadeCurve::Linear);

    // Cancelling puts the previous curve back.
    state.curves()->beginTransition(0, id);
    QVERIFY(state.curves()->transitionActive());
    state.curves()->setTransitionHandles(0.0, 0.0, 0.58, 1.0);
    QCOMPARE(state.project()->tracks().at(0).transitions.at(0).easingCurve,
             drift::FadeCurve::Bezier);
    state.curves()->endTransition();
    QCOMPARE(state.project()->tracks().at(0).transitions.at(0).easingCurve,
             drift::FadeCurve::Linear);

    // Applying keeps it, and the remap actually reaches transitionProgress.
    state.curves()->beginTransition(0, id);
    state.curves()->setTransitionHandles(0.0, 0.0, 0.58, 1.0);
    state.curves()->applyTransition();
    QVERIFY(!state.curves()->transitionActive());

    const drift::Transition &t = state.project()->tracks().at(0).transitions.at(0);
    QCOMPARE(t.easingCurve, drift::FadeCurve::Bezier);
    QVERIFY(drift::transitionProgress(t, 250'000, 0, 1'000'000) > 0.25); // ease-out starts fast
    QCOMPARE(drift::transitionProgress(t, 0, 0, 1'000'000), 0.0);
    QCOMPARE(drift::transitionProgress(t, 1'000'000, 0, 1'000'000), 1.0);

    // A plain curve change is undoable and drops the handles.
    state.setTransitionEasing(0, id, QStringLiteral("smooth"));
    QCOMPARE(state.project()->tracks().at(0).transitions.at(0).easingCurve,
             drift::FadeCurve::Smooth);
}

void EditorStateTest::addTransitionBetweenAdjacentClips()
{
    AssetLibrary library;
    AppController state(&library);
    appendAdjacentShapeClips(*state.project(), 500);

    state.selectClip(0, 0);
    state.addTransition(0, 0, QStringLiteral("wipe_left"), 0.75);

    const TransitionView transition = state.transitionBetweenClips(0, 0);
    QVERIFY(!transition.id.isEmpty());
    QCOMPARE(transition.kind, QStringLiteral("wipe_left"));
    QCOMPARE(transition.duration, 0.75);
}

void EditorStateTest::addTransitionBetweenAdjacentTextClips()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("One"), 0.0);
    state.setClipDuration(0, 0, 2.0);
    state.addTextClip(QStringLiteral("Two"), 2.0);
    state.setClipDuration(0, 1, 2.0);

    QCOMPARE(state.project()->tracks().at(0).type, drift::TrackType::Text);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);

    state.addTransition(0, 0, QStringLiteral("crossfade"), 0.5);
    const TransitionView transition = state.transitionBetweenClips(0, 0);
    QVERIFY(!transition.id.isEmpty());
    QCOMPARE(transition.kind, QStringLiteral("crossfade"));
    QCOMPARE(transition.duration, 0.5);
}

void EditorStateTest::clipAnimationUndoRestoresKind()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Title"), 0.0);

    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const auto &c = [&]() -> const drift::Clip & { return state.project()->tracks().at(track).clips.at(clip); };
    QVERIFY(c().animIn.isNone());

    state.setClipAnimation(track, clip, QStringLiteral("animIn"),
                           QVariantMap{{QStringLiteral("kind"), QStringLiteral("pop")},
                                       {QStringLiteral("duration"), 0.4},
                                       {QStringLiteral("curve"), QStringLiteral("smooth")}});
    QCOMPARE(c().animIn.kindId, QStringLiteral("pop"));
    QCOMPARE(c().animIn.durationUs, drift::secondsToUs(0.4));
    QCOMPARE(c().animIn.curve, drift::FadeCurve::Smooth);
    QCOMPARE(c().fadeInUs, drift::TimeUs{0});

    state.setClipAnimation(track, clip, QStringLiteral("animIn"),
                           QVariantMap{{QStringLiteral("kind"), QStringLiteral("some.future.shader")}});
    QCOMPARE(c().animIn.kindId, QStringLiteral("some.future.shader"));

    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(c().animIn.kindId, QStringLiteral("pop"));
    state.undo();
    QVERIFY(c().animIn.isNone());
}

void EditorStateTest::animationCurveSessionIsSeparateFromFade()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Title"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const auto &c = [&]() -> const drift::Clip & { return state.project()->tracks().at(track).clips.at(clip); };
    state.applyClipAnimationPreset(track, clip, QStringLiteral("animOut"), QStringLiteral("slideUp"));
    state.setClipFadeCurve(track, clip, QStringLiteral("out"), QStringLiteral("linear"));

    const QList<FadeCurvePoint> pts{{0.0, 0.0}, {0.5, 0.1}, {1.0, 1.0}};
    state.curves()->beginFade(track, clip, QStringLiteral("out"), QStringLiteral("animation"));
    QCOMPARE(state.curves()->fadeTarget(), QStringLiteral("animation"));
    QCOMPARE(state.curves()->fadeEdge(), QStringLiteral("out"));
    state.curves()->setFadePoints(pts);
    QCOMPARE(c().animOut.curve, drift::FadeCurve::Custom);
    QCOMPARE(c().fadeOutCurve, drift::FadeCurve::Linear);

    state.curves()->endFade();
    QCOMPARE(c().animOut.curve, drift::FadeCurve::Smooth);

    state.curves()->beginFade(track, clip, QStringLiteral("out"), QStringLiteral("animation"));
    state.curves()->setFadePoints(pts);
    state.curves()->applyFade();
    QCOMPARE(c().animOut.curve, drift::FadeCurve::Custom);
    QVERIFY(qAbs(c().animOut.shape.gainAt(0.5) - 0.1) < 1e-6);
    QCOMPARE(c().fadeOutCurve, drift::FadeCurve::Linear);
    QVERIFY(c().animIn.isNone());

    // Fade session leaves the animation slot alone.
    state.curves()->beginFade(track, clip, QStringLiteral("out"));
    state.curves()->setFadeHandles(0.4, 0.0, 0.6, 1.0);
    state.curves()->applyFade();
    QCOMPARE(c().fadeOutCurve, drift::FadeCurve::Bezier);
    QCOMPARE(c().animOut.curve, drift::FadeCurve::Custom);
}

void EditorStateTest::clipAnimationKindsListsBuiltins()
{
    AssetLibrary library;
    AppController state(&library);
    const QList<drift::ClipAnimationKindView> kinds = state.clipAnimationKinds();
    QCOMPARE(kinds.size(), 10);
    QCOMPARE(kinds.first().id, QStringLiteral("slideUp"));
    QCOMPARE(kinds.last().id, QStringLiteral("bounce"));
    for (const drift::ClipAnimationKindView &kind : kinds)
        QVERIFY(!kind.label.isEmpty());
}

// A GLSL package is offered to the text slots it lists, set like a preset, and a loop-only one stays
// out of the clip-level In/Out kinds.
void EditorStateTest::textSlotsOfferShaderAnimations()
{
    reloadAnimationCatalog({QString::fromUtf8(DRIFT_TEST_ANIMATIONS_DIR)});
    const auto restore = qScopeGuard([] { reloadAnimationCatalog({}); });

    AssetLibrary library;
    AppController state(&library);
    const auto ids = [](const auto &list) {
        QStringList out;
        for (const auto &v : list)
            out.append(v.id);
        return out;
    };
    const QString rise = QStringLiteral("anim:text_glyph_rise");
    for (const QString &slot : {QStringLiteral("in"), QStringLiteral("out"), QStringLiteral("loop")}) {
        QVERIFY2(ids(state.textAnimationPresets(slot)).contains(rise), qPrintable(slot));
        QVERIFY(ids(state.textAnimationCategories(slot)).contains(QStringLiteral("shader")));
    }
    QVERIFY(!ids(state.textAnimationPresets(QStringLiteral("loop"))).contains(QStringLiteral("anim:forge_sample_dissolve")));
    QVERIFY(ids(state.textAnimationPresets(QStringLiteral("in"))).contains(QStringLiteral("anim:forge_sample_dissolve")));
    QVERIFY(ids(state.clipAnimationKinds()).contains(QStringLiteral("text_glyph_rise")));

    state.addTextClip(QStringLiteral("Title"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.patchTextAnimationSlot(track, clip, QStringLiteral("loop"),
                               QVariantMap{{QStringLiteral("preset"), rise},
                                           {QStringLiteral("params"), QVariantMap{{QStringLiteral("rise"), 0.2}}},
                                           {QStringLiteral("period"), 1.5}});
    const drift::TextAnimationSlot &slot = state.project()->tracks().at(track).clips.at(clip).textStyle.animation.loop;
    QCOMPARE(slot.presetId, rise);
    QCOMPARE(slot.params.value(QStringLiteral("rise")).scalar, 0.2);
    QCOMPARE(slot.periodUs, drift::secondsToUs(1.5));
}

void EditorStateTest::applyClipAnimationPresetCases()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Title"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const auto &c = [&]() -> const drift::Clip & { return state.project()->tracks().at(track).clips.at(clip); };
    const drift::TimeUs half = drift::secondsToUs(0.5);

    state.applyClipAnimationPreset(track, clip, QStringLiteral("animIn"), QStringLiteral("slideUp"));
    QCOMPARE(c().animIn.kindId, QStringLiteral("slideUp"));
    QCOMPARE(c().animIn.durationUs, half);
    QCOMPARE(c().fadeInUs, half);
    QVERIFY(c().animOut.isNone());
    QCOMPARE(c().fadeOutUs, drift::TimeUs{0});

    // An edge that already fades keeps its own fade.
    state.setClipFade(track, clip, 0.2, 0.0);
    state.applyClipAnimationPreset(track, clip, QStringLiteral("animIn"), QStringLiteral("zoomIn"));
    QCOMPARE(c().animIn.kindId, QStringLiteral("zoomIn"));
    QCOMPARE(c().fadeInUs, drift::secondsToUs(0.2));

    // "fade" clears the animation and keeps or creates the fade.
    state.applyClipAnimationPreset(track, clip, QStringLiteral("both"), QStringLiteral("fade"));
    QVERIFY(c().animIn.isNone());
    QVERIFY(c().animOut.isNone());
    QCOMPARE(c().fadeInUs, drift::secondsToUs(0.2));
    QCOMPARE(c().fadeOutUs, half);

    // "none" clears animation and fade.
    state.applyClipAnimationPreset(track, clip, QStringLiteral("both"), QStringLiteral("pop"));
    state.applyClipAnimationPreset(track, clip, QStringLiteral("both"), QStringLiteral("none"));
    QVERIFY(c().animIn.isNone());
    QVERIFY(c().animOut.isNone());
    QCOMPARE(c().fadeInUs, drift::TimeUs{0});
    QCOMPARE(c().fadeOutUs, drift::TimeUs{0});

    // One undo step per preset.
    state.undo();
    QCOMPARE(c().animIn.kindId, QStringLiteral("pop"));
    QCOMPARE(c().animOut.kindId, QStringLiteral("pop"));
}

void EditorStateTest::applyClipAnimationPresetAudioOnlyFades()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    const auto audio = [&]() -> const drift::Clip & { return state.project()->tracks().at(1).clips.at(0); };

    state.applyClipAnimationPreset(1, 0, QStringLiteral("both"), QStringLiteral("slideUp"));
    QVERIFY(audio().animIn.isNone());
    QCOMPARE(audio().fadeInUs, drift::TimeUs{0});

    state.applyClipAnimationPreset(1, 0, QStringLiteral("animIn"), QStringLiteral("fade"));
    QCOMPARE(audio().fadeInUs, drift::secondsToUs(0.5));
    QVERIFY(audio().animIn.isNone());
    state.applyClipAnimationPreset(1, 0, QStringLiteral("animIn"), QStringLiteral("none"));
    QCOMPARE(audio().fadeInUs, drift::TimeUs{0});
}

void EditorStateTest::fadeCurvesAreIndependentPerEdge()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    state.setClipFade(0, 0, 0.8, 0.4);
    state.setClipFadeCurve(0, 0, QStringLiteral("in"), QStringLiteral("linear"));
    state.setClipFadeCurve(0, 0, QStringLiteral("out"), QStringLiteral("equalPower"));
    const auto video = [&]() -> const drift::Clip & { return state.project()->tracks().at(0).clips.at(0); };
    QCOMPARE(video().fadeInCurve, drift::FadeCurve::Linear);
    QCOMPARE(video().fadeOutCurve, drift::FadeCurve::EqualPower);
    const auto audio = [&]() -> const drift::Clip & { return state.project()->tracks().at(1).clips.at(0); };
    QCOMPARE(audio().fadeInCurve, drift::FadeCurve::Linear);
    QCOMPARE(audio().fadeOutCurve, drift::FadeCurve::EqualPower);

    state.curves()->beginFade(0, 0, QStringLiteral("out"));
    state.curves()->setFadeHandles(0.42, 0.0, 1.0, 1.0);
    state.curves()->applyFade();
    QCOMPARE(video().fadeOutCurve, drift::FadeCurve::Bezier);
    QCOMPARE(video().fadeInCurve, drift::FadeCurve::Linear);
}

void EditorStateTest::setTransitionKindAndDurationPersist()
{
    AssetLibrary library;
    AppController state(&library);
    appendAdjacentShapeClips(*state.project());

    state.addTransition(0, 0, QStringLiteral("crossfade"), 0.5);
    const QString transitionId = state.transitionBetweenClips(0, 0).id;
    QVERIFY(!transitionId.isEmpty());

    state.setTransitionKind(0, transitionId, QStringLiteral("zoom_in"));
    state.setTransitionDuration(0, transitionId, 1.25);

    const TransitionView transition = state.transitionBetweenClips(0, 0);
    QCOMPARE(transition.kind, QStringLiteral("zoom_in"));
    QCOMPARE(transition.duration, 1.25);
}

void EditorStateTest::replaceTransitionOnDrop()
{
    AssetLibrary library;
    AppController state(&library);
    appendAdjacentShapeClips(*state.project());

    state.addTransition(0, 0, QStringLiteral("crossfade"), 0.5);
    const QString firstId = state.transitionBetweenClips(0, 0).id;
    QVERIFY(!firstId.isEmpty());

    state.addTransition(0, 0, QStringLiteral("wipe_right"), 0.5);
    const TransitionView replaced = state.transitionBetweenClips(0, 0);
    QCOMPARE(replaced.id, firstId);
    QCOMPARE(replaced.kind, QStringLiteral("wipe_right"));
    QCOMPARE(state.project()->tracks().at(0).transitions.size(), 1);
}

void EditorStateTest::overlapDoesNotAutoApplyCrossfade()
{
    AssetLibrary library;
    AppController state(&library);
    appendAdjacentShapeClips(*state.project(), -drift::secondsToUs(0.5)); // 0.5s physical overlap

    state.setAllowClipOverlap(true);
    state.moveClip(0, 1, drift::usToSeconds(state.project()->tracks().at(0).clips.at(1).timelineStart));

    QVERIFY(state.transitionBetweenClips(0, 0).id.isEmpty());
    QCOMPARE(state.project()->tracks().at(0).transitions.size(), 0);

    state.addTransition(0, 0, QStringLiteral("dip"), 0.5);
    QCOMPARE(state.transitionBetweenClips(0, 0).kind,
             QStringLiteral("dip"));
}

namespace {

// A bare one-track project with a single synthetic clip, for the trim tests below. Shape clips
// take the synthetic path through the trims, which needs no media on disk.
void buildOneClipProject(AppController &state, double startSeconds, double durationSeconds)
{
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-a");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = drift::secondsToUs(startSeconds);
    clip.timelineDuration = drift::secondsToUs(durationSeconds);
    state.project()->tracks()[0].clips.append(clip);
}

} // namespace


namespace {

QString firstShapeId(const AppController &state)
{
    const QList<drift::ShapeView> shapes = state.builtinShapes();
    return shapes.isEmpty() ? QString() : shapes.first().id;
}

} // namespace

// Dragging a shape into the new-track band inserts the track and the clip as one edit.
void EditorStateTest::dropShapeOnNewTrackIsOneUndo()
{
    AssetLibrary library;
    AppController state(&library);
    buildOneClipProject(state, 0.0, 4.0);
    const QString shape = firstShapeId(state);
    QVERIFY(!shape.isEmpty());
    const int undoBefore = state.m_undoStack.count();

    const drift::AssetDropPlan plan = state.dropAsset(QStringLiteral("shape"), shape, QString(), -1, 1.0, 0);
    QVERIFY(plan.accepted);
    QCOMPARE(plan.mode, QStringLiteral("newTrack"));

    const QList<drift::Track> &tracks = state.project()->tracks();
    QCOMPARE(tracks.size(), 2);
    QCOMPARE(tracks.at(0).type, drift::TrackType::Shape);
    QCOMPARE(tracks.at(0).clips.size(), 1);
    QCOMPARE(state.m_undoStack.count(), undoBefore + 1);

    state.undo();
    QCOMPARE(state.project()->tracks().size(), 1);
}

void EditorStateTest::dropShapeOnTrackUsesThatTrack()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    const QString shape = firstShapeId(state);

    const drift::AssetDropPlan plan = state.planAssetDrop(QStringLiteral("shape"), shape, 1, 2.0, -1);
    QCOMPARE(plan.mode, QStringLiteral("gap"));
    state.dropAsset(QStringLiteral("shape"), shape, QString(), 1, 2.0, -1);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 0);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);

    // A track that cannot take the kind is not a landing spot; the drop asks for a new track.
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    const drift::AssetDropPlan onAudio = state.planAssetDrop(QStringLiteral("shape"), shape, 2, 2.0, -1);
    QCOMPARE(onAudio.mode, QStringLiteral("newTrack"));
}

// addStickerClip used to drop its track argument on the floor.
void EditorStateTest::stickerLandsOnRequestedTrack()
{
    AssetLibrary library;
    AppController state(&library);
    const QList<drift::StickerView> stickers = state.builtinStickers();
    if (stickers.isEmpty())
        QSKIP("no built-in stickers in this build");
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    state.addStickerClip(stickers.first().id, 0.0, 1);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 0);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);
}

void EditorStateTest::dropEffectOnGapAddsAdjustmentLayer()
{
    AssetLibrary library;
    AppController state(&library);
    buildOneClipProject(state, 0.0, 4.0);

    const drift::AssetDropPlan onClip = state.planAssetDrop(QStringLiteral("effect"), QStringLiteral("x"), 0, 1.0, -1);
    QCOMPARE(onClip.mode, QStringLiteral("clip"));
    QCOMPARE(onClip.clip, 0);

    const drift::AssetDropPlan onGap = state.planAssetDrop(QStringLiteral("effect"), QStringLiteral("x"), 0, 6.0, -1);
    QCOMPARE(onGap.mode, QStringLiteral("gap"));
    state.dropAsset(QStringLiteral("effect"), QStringLiteral("x"), QString(), 0, 6.0, -1);

    bool foundAdjustment = false;
    for (const drift::Track &track : state.project()->tracks()) {
        if (track.isAdjustment() && !track.clips.isEmpty())
            foundAdjustment = true;
    }
    QVERIFY(foundAdjustment);

    // On a lower track it lands directly above that track, not over everything; a second drop
    // there reuses the same adjustment track, and each drop is one undo step.
    setUpTransformTracks(state);
    for (drift::Track &track : state.project()->tracks())
        track.type = drift::TrackType::Video;
    const int tracksBefore = state.project()->tracks().size();
    state.dropAsset(QStringLiteral("effect"), QStringLiteral("x"), QString(), 2, 6.0, -1);
    QCOMPARE(state.project()->tracks().size(), tracksBefore + 1);
    QVERIFY(state.project()->tracks().at(2).isAdjustment());
    QCOMPARE(state.project()->tracks().at(3).id, QStringLiteral("s3"));
    state.dropAsset(QStringLiteral("effect"), QStringLiteral("x"), QString(), 3, 12.0, -1);
    QCOMPARE(state.project()->tracks().size(), tracksBefore + 1);
    QCOMPARE(state.project()->tracks().at(2).clips.size(), 2);
    state.undo();
    state.undo();
    QCOMPARE(state.project()->tracks().size(), tracksBefore);
}

void EditorStateTest::dropRejectsClipKindOverEmptyNonVideoTrack()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    const drift::AssetDropPlan plan = state.planAssetDrop(QStringLiteral("template"), QStringLiteral("x"), 0, 1.0, -1);
    QVERIFY(!plan.accepted);
    QVERIFY(!plan.message.isEmpty());
}

void EditorStateTest::transitionJunctionFindsTheCut()
{
    AssetLibrary library;
    AppController state(&library);
    buildOneClipProject(state, 0.0, 4.0);
    drift::Clip second;
    second.id = QStringLiteral("clip-b");
    second.type = drift::ClipType::Shape;
    second.timelineStart = drift::secondsToUs(4.0);
    second.timelineDuration = drift::secondsToUs(4.0);
    state.project()->tracks()[0].clips.append(second);

    QCOMPARE(state.transitionJunctionAt(0, 4.1), 0);
    QCOMPARE(state.transitionJunctionAt(0, 3.9), 0);
    QCOMPARE(state.transitionJunctionAt(0, 2.0), -1);
}

// A shape dropped on the preview is centred on the drop point, and undoing once removes it.
void EditorStateTest::previewDropCentresOverlayInOneUndo()
{
    AssetLibrary library;
    AppController state(&library);
    buildOneClipProject(state, 0.0, 10.0);
    const QString shape = firstShapeId(state);
    const int undoBefore = state.m_undoStack.count();
    const int tracksBefore = state.project()->tracks().size();

    const drift::PreviewDropPlan plan = state.preview()->dropAsset(QStringLiteral("shape"), shape, QString(), 500.0, 400.0);
    QVERIFY(plan.accepted);
    QCOMPARE(state.m_undoStack.count(), undoBefore + 1);

    const drift::Clip &added = state.project()->tracks().at(state.selectedTrack()).clips.at(state.selectedClip());
    QVERIFY(qAbs(added.positionX.evaluateAt(0) - 500.0) < 0.5);
    QVERIFY(qAbs(added.positionY.evaluateAt(0) - 400.0) < 0.5);

    state.undo();
    QCOMPARE(state.project()->tracks().size(), tracksBefore);
}

void EditorStateTest::previewClipAtCanvasPointPicksTopmost()
{
    AssetLibrary library;
    AppController state(&library);
    const QString shape = firstShapeId(state);
    state.project()->tracks().clear();
    state.preview()->dropAsset(QStringLiteral("shape"), shape, QString(), 500.0, 400.0);
    state.preview()->dropAsset(QStringLiteral("shape"), shape, QString(), 520.0, 410.0);

    const drift::PreviewBox hit = state.preview()->clipAtCanvasPoint(510.0, 405.0);
    QCOMPARE(hit.track, 0);
    QCOMPARE(state.preview()->clipAtCanvasPoint(-500.0, -500.0).track, -1);
}

void EditorStateTest::canvasSelectionCyclesVisibleUnlockedClips()
{
    AssetLibrary library;
    AppController state(&library);
    const QString shape = firstShapeId(state);
    state.project()->tracks().clear();
    const QPointF overlap(510.0, 405.0);
    for (int i = 0; i < 3; ++i)
        state.preview()->dropAsset(QStringLiteral("shape"), shape, QString(), 500.0 + i * 10, 400.0);
    QCOMPARE(state.project()->tracks().size(), 3);

    const auto tap = [&](QPointF point) {
        return state.preview()->selectCanvasClip(point, 0, false, false).track;
    };
    state.clearSelection();
    QCOMPARE(tap(overlap), 0);
    QCOMPARE(tap({530, 420}), 1); // Moving the pointer within the overlap still advances.
    QCOMPARE(tap(overlap), 2);
    QCOMPARE(tap(overlap), 0);

    const double x = state.propertyValueAt(0, 0, QStringLiteral("positionX"), 0.0, 0.0);
    const double y = state.propertyValueAt(0, 0, QStringLiteral("positionY"), 0.0, 0.0);
    state.beginPreviewDrag();
    state.previewSetClipPosition(0, 0, x + 10, y);
    state.commitPreviewDrag();
    QCOMPARE(state.selectedTrack(), 0);
    QCOMPARE(tap({520, 405}), 1);

    state.selectClip(0, 0);
    state.addToSelection(1, 0);
    const QPointF empty(10.0, 10.0);
    QCOMPARE(state.preview()->selectCanvasClip(empty, 0, true, false).track, -1);
    QCOMPARE(state.selection().size(), 2);
    QCOMPARE(state.preview()->selectCanvasClip(empty, 0, false, false).track, -1);
    QVERIFY(state.selection().isEmpty());
    QCOMPARE(state.selectedTrack(), -1);
    QCOMPARE(tap(overlap), 0);

    state.setTrackLocked(0, true);
    state.setTrackHidden(1, true);
    QCOMPARE(tap(overlap), 2);
    QCOMPARE(tap(overlap), 2);
    QCOMPARE(state.selectedTrack(), 2);
}

void EditorStateTest::canvasDoubleTapEditsForegroundText()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    const QPointF canvas(state.project()->width() / 2.0, state.project()->height() / 2.0);
    state.preview()->dropAsset(QStringLiteral("shape"), firstShapeId(state), QString(),
                               canvas.x(), canvas.y());
    state.addTextClip(QStringLiteral("Front"), 0.0);
    QCOMPARE(state.preview()->clipAtCanvasPoint(canvas.x(), canvas.y()).kind, QStringLiteral("text"));
    state.clearSelection();
    QCOMPARE(state.preview()->selectCanvasClip(canvas, 0, false, false).track, 0);
    QCOMPARE(state.preview()->selectCanvasClip(canvas, 0, false, false).track, 1);
    // A double tap picks the text in front instead of cycling, so the manip can edit it.
    const drift::PreviewBox hit = state.preview()->selectCanvasClip(canvas, 0, false, true);
    QCOMPARE(hit.kind, QStringLiteral("text"));
    QCOMPARE(state.selectedTrack(), 0);
}

// The compositor used to rebuild each request from four fields and drop the rest, so proxies and
// the inline-edit skip never reached a frame. What decides "already drawn" must see every option,
// and a scrub's exact settle must never be mistaken for the approximate frame before it.
void EditorStateTest::compositorRequestDedupKeepsEveryOption()
{
    FrameCompositor::RenderOptions exact;
    exact.allowProxies = true;
    FrameCompositor::RenderOptions approx = exact;
    approx.approximateSeek = true;

    QVERIFY(CompositorService::isRedundantRequest(1000, exact, 1000, exact));
    QVERIFY(!CompositorService::isRedundantRequest(1001, exact, 1000, exact));
    QVERIFY(!CompositorService::isRedundantRequest(1000, exact, 1000, approx));
    QVERIFY(CompositorService::isRedundantRequest(1000, approx, 1000, exact));

    FrameCompositor::RenderOptions noProxies = exact;
    noProxies.allowProxies = false;
    QVERIFY(!CompositorService::isRedundantRequest(1000, noProxies, 1000, exact));
}

// One worker serves both preview streams: whichever has something to draw goes next after the
// stream served last, so neither starves, and a stream with nothing new is skipped.
void EditorStateTest::compositorStreamsTakeTurns()
{
    const bool both[kPreviewStreamCount] = {true, true};
    QCOMPARE(CompositorService::nextStreamToServe(0, both), 1);
    QCOMPARE(CompositorService::nextStreamToServe(1, both), 0);

    const bool onlyCamera[kPreviewStreamCount] = {true, false};
    QCOMPARE(CompositorService::nextStreamToServe(0, onlyCamera), 0);
    QCOMPARE(CompositorService::nextStreamToServe(1, onlyCamera), 0);

    const bool none[kPreviewStreamCount] = {false, false};
    QCOMPARE(CompositorService::nextStreamToServe(0, none), -1);

    FrameCompositor::RenderOptions camera;
    FrameCompositor::RenderOptions editor;
    editor.editor.active = true;
    editor.editor.serial = 5;
    QVERIFY(!CompositorService::isRedundantRequest(1000, editor, 1000, camera));
}

void EditorStateTest::movedClipDoesNotSnapToItsOwnEdges()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(true);
    buildOneClipProject(state, 10.0, 4.0);
    const QString id = state.project()->tracks()[0].clips[0].id;

    // Nudged well inside the 0.15s snap threshold of its own start.
    const double nudged = 10.05;
    // Without the exclusion the clip's own start is the nearest target, so it snaps home.
    QCOMPARE(state.snapTime(nudged), 10.0);
    // With it, the drag is free to land where it was put.
    QCOMPARE(state.snapTime(nudged, id), nudged);

    // Same at the far edge: 14.0 is this clip's own end.
    QCOMPARE(state.snapTime(13.97), 14.0);
    QCOMPARE(state.snapTime(13.97, id), 13.97);
}

void EditorStateTest::snapTargetsStillIncludeOtherClips()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(true);
    buildOneClipProject(state, 10.0, 4.0);

    drift::Clip neighbour;
    neighbour.id = QStringLiteral("clip-b");
    neighbour.type = drift::ClipType::Shape;
    neighbour.timelineStart = drift::secondsToUs(20.0);
    neighbour.timelineDuration = drift::secondsToUs(4.0);
    state.project()->tracks()[0].clips.append(neighbour);

    const QString dragged = state.project()->tracks()[0].clips[0].id;
    // Excluding the dragged clip must not disarm snapping generally: the neighbour's start is
    // still a target, which is the whole point of dragging up against it.
    QCOMPARE(state.snapTime(19.95, dragged), 20.0);
    QCOMPARE(state.snapTime(23.96, dragged), 24.0);
    // And the playhead stays a target too. Kept inside the project duration, which is what
    // setPlayheadUs clamps to.
    state.setPlayheadSeconds(22.0);
    QCOMPARE(state.playheadSeconds(), 22.0);
    QCOMPARE(state.snapTime(21.96, dragged), 22.0);
}


void EditorStateTest::trimmingCarriesTheLinkedAudioPartner()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(false);

    // An A/V pair as separateAudio leaves it: same linkId, no linkedClipId (that field is the
    // directional pin adjustments use, and confusing the two silently unlinks the audio).
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip video;
    video.id = QStringLiteral("v");
    video.type = drift::ClipType::Shape;
    video.linkId = QStringLiteral("pair-1");
    video.timelineStart = 0;
    video.timelineDuration = drift::secondsToUs(10.0);
    state.project()->tracks()[0].clips.append(video);

    drift::Clip audio = video;
    audio.id = QStringLiteral("a");
    audio.type = drift::ClipType::Audio;
    state.project()->tracks()[1].clips.append(audio);

    state.beginTrimGesture(0, 0, 1);
    state.trimClipRight(0, 0, 6.0);
    state.endTrimGesture();

    const drift::Clip &trimmedVideo = state.project()->tracks().at(0).clips.at(0);
    const drift::Clip &trimmedAudio = state.project()->tracks().at(1).clips.at(0);
    QCOMPARE(drift::usToSeconds(trimmedVideo.timelineDuration), 6.0);
    QCOMPARE(trimmedAudio.timelineDuration, trimmedVideo.timelineDuration);
    QCOMPARE(trimmedAudio.timelineStart, trimmedVideo.timelineStart);
}

void EditorStateTest::previewTrimMatchesTheCommittedTrim()
{
    // The whole point of the preview/commit split: the drag shows previewTrim's answer and the
    // release applies trimClip's, so if they ever disagreed the clip would jump on release.
    // They run the same computation, and this pins that down over the awkward inputs too --
    // past the source end, below the minimum duration, and onto snap targets.
    const QList<double> probes = {
        -5.0, 0.0, 0.001, 0.4, 1.0, 1.9, 2.0, 2.05, 3.0, 5.0, 9.99, 10.0, 25.0, 1000.0,
    };

    for (bool snap : {false, true}) {
        for (double probe : probes) {
            for (int side : {0, 1}) {
                AssetLibrary library;
                AppController state(&library);
                state.setSnapEnabled(snap);
                state.project()->tracks().clear();
                state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
                for (int c = 0; c < 3; ++c) {
                    drift::Clip clip;
                    clip.id = QStringLiteral("clip-%1").arg(c);
                    clip.type = drift::ClipType::Shape;
                    clip.timelineStart = drift::secondsToUs(c * 4.0);
                    clip.timelineDuration = drift::secondsToUs(2.0);
                    state.project()->tracks()[0].clips.append(clip);
                }

                const TrimPreview preview = side == 0 ? state.previewTrimLeft(0, 1, probe)
                                                      : state.previewTrimRight(0, 1, probe);
                QVERIFY(preview.ok);

                const int outcome = side == 0 ? state.trimClipLeft(0, 1, probe)
                                              : state.trimClipRight(0, 1, probe);
                const drift::Clip &after = state.project()->tracks().at(0).clips.at(1);

                const QString label = QStringLiteral("side=%1 snap=%2 probe=%3")
                                          .arg(side).arg(snap).arg(probe);
                QVERIFY2(preview.outcome == outcome,
                         qPrintable(label));
                QVERIFY2(qFuzzyCompare(preview.start + 1.0,
                                       drift::usToSeconds(after.timelineStart) + 1.0),
                         qPrintable(label));
                QVERIFY2(qFuzzyCompare(preview.duration + 1.0,
                                       drift::usToSeconds(after.timelineDuration) + 1.0),
                         qPrintable(label));
                QVERIFY2(qFuzzyCompare(preview.outPoint + 1.0,
                                       drift::usToSeconds(after.srcOut) + 1.0),
                         qPrintable(label));
            }
        }
    }
}

namespace {
// A 10 s video asset, one video clip on track 0 (source 3-6 s at 2 s on the timeline) and, with
// link 1 (strict) or 2 (loose), an audio partner of the same shape on track 1.
void buildSlipProject(AppController &state, int link = 0)
{
    drift::MediaAsset media;
    media.id = QStringLiteral("slip-media");
    media.name = QStringLiteral("shot.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(10.0);
    state.project()->addAsset(media);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    const auto make = [&](drift::ClipType type, const QString &id) {
        drift::Clip clip;
        clip.id = id;
        clip.type = type;
        clip.assetId = media.id;
        clip.path = media.path;
        clip.srcIn = drift::secondsToUs(3.0);
        clip.srcOut = drift::secondsToUs(6.0);
        clip.timelineStart = drift::secondsToUs(2.0);
        clip.timelineDuration = drift::secondsToUs(3.0);
        if (link != 0)
            clip.linkId = QStringLiteral("link-1");
        clip.linkLoose = link == 2;
        return clip;
    };
    state.project()->tracks()[0].clips.append(make(drift::ClipType::Video, QStringLiteral("v1")));
    if (link != 0)
        state.project()->tracks()[1].clips.append(make(drift::ClipType::Audio, QStringLiteral("a1")));
}
} // namespace

void EditorStateTest::previewSlipMatchesCommit()
{
    // The drag shows previewSlipClip's answer and the release applies slipClip's through
    // commitSlipClip: the same computation, so the clip must not jump when the button comes up.
    const QList<double> deltas = {-100.0, -1.0, 0.0, 0.5, 2.0, 100.0};
    for (int link : {0, 1, 2}) {
        for (double delta : deltas) {
            AssetLibrary library;
            AppController state(&library);
            buildSlipProject(state, link);
            const QString label = QStringLiteral("link=%1 delta=%2").arg(link).arg(delta);

            const SlipPreview p = state.previewSlipClip(0, 0, delta);
            QVERIFY2(p.ok, qPrintable(label));
            QCOMPARE(p.follow, link == 1);
            QCOMPARE(p.start, 2.0);
            QCOMPARE(p.duration, 3.0);
            // A preview changes nothing.
            QCOMPARE(state.project()->tracks().at(0).clips.at(0).srcIn, drift::secondsToUs(3.0));

            const int steps = state.undoHistory().size();
            const SlipOutcome r = state.commitSlipClip(0, 0, delta);
            QVERIFY2(r.ok, qPrintable(label));
            const drift::Clip &after = state.project()->tracks().at(0).clips.at(0);
            QCOMPARE(drift::usToSeconds(after.srcIn), p.inPoint);
            QCOMPARE(drift::usToSeconds(after.srcOut), p.outPoint);
            QCOMPARE(r.applied, p.applied);
            QCOMPARE(r.limit, p.limit);
            QCOMPARE(after.timelineStart, drift::secondsToUs(2.0));
            QCOMPARE(after.timelineDuration, drift::secondsToUs(3.0));
            const bool moved = p.applied != 0.0;
            QCOMPARE(state.undoHistory().size(), steps + (moved ? 1 : 0));
            if (link != 0) {
                const drift::Clip &audio = state.project()->tracks().at(1).clips.at(0);
                // Strict partners slip with the clip; a loose one stays put.
                QCOMPARE(audio.srcIn == after.srcIn, link == 1 || !moved);
            }
        }
    }
}

void EditorStateTest::slipDeltaForDragFollowsThePointer()
{
    AssetLibrary library;
    AppController state(&library);
    buildSlipProject(state);
    state.project()->setFps(30);
    drift::Clip &clip = state.project()->tracks()[0].clips[0];
    QCOMPARE(state.slipDeltaForDrag(0, 0, 1.0), -1.0);
    QCOMPARE(state.slipDeltaForDrag(0, 0, -1.0), 1.0);
    // Under half a frame of drag is no slip.
    QCOMPARE(state.slipDeltaForDrag(0, 0, 0.01), 0.0);

    // 2x: srcOut-srcIn is twice the timeline length.
    clip.speed = 2.0;
    clip.timelineDuration = drift::secondsToUs(1.5);
    QCOMPARE(state.slipDeltaForDrag(0, 0, 1.0), -2.0);

    // Reversed: the picture still follows the pointer, so the source moves the other way.
    clip.speed = 1.0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.reverse = true;
    QCOMPARE(state.slipDeltaForDrag(0, 0, 1.0), 1.0);
    clip.reverse = false;

    // Looped at 2x: the effective speed, whatever the range and length.
    clip.speed = 2.0;
    clip.timelineDuration = drift::secondsToUs(9.0);
    clip.loop = true;
    QVERIFY(clip.loops());
    QCOMPARE(state.slipDeltaForDrag(0, 0, 1.0), -2.0);

    // A ramp uses the average rate.
    clip.loop = false;
    clip.speed = 1.0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.speedCurve.setPoints({{0.0, 1.0}, {1.0, 2.0}});
    QVERIFY(clip.hasSpeedCurve());
    clip.syncDurationFromSpeedCurve();
    const double rate = drift::usToSeconds(clip.srcOut - clip.srcIn) / drift::usToSeconds(clip.timelineDuration);
    QVERIFY(qAbs(state.slipDeltaForDrag(0, 0, 1.0) + rate) < 1e-9);
}

void EditorStateTest::previewSlipRefusesWhatSlipRefuses()
{
    {
        AssetLibrary library;
        AppController state(&library);
        state.project()->tracks().clear();
        state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
        drift::Clip text;
        text.id = QStringLiteral("t1");
        text.type = drift::ClipType::Text;
        text.timelineDuration = drift::secondsToUs(2.0);
        state.project()->tracks()[0].clips.append(text);
        const SlipPreview p = state.previewSlipClip(0, 0, 1.0);
        QVERIFY(!p.ok);
        QCOMPARE(p.reason, QStringLiteral("no_media"));
        const int steps = state.undoHistory().size();
        const SlipOutcome r = state.commitSlipClip(0, 0, 1.0);
        QVERIFY(!r.ok);
        QCOMPARE(state.lastMessage(), QStringLiteral("Only video, audio and composite clips can be slipped"));
        QCOMPARE(state.undoHistory().size(), steps);
    }
    {
        AssetLibrary library;
        AppController state(&library);
        buildSlipProject(state);
        state.project()->tracks()[0].locked = true;
        const SlipPreview p = state.previewSlipClip(0, 0, 1.0);
        QVERIFY(!p.ok);
        QCOMPARE(p.reason, QStringLiteral("locked"));
        const int steps = state.undoHistory().size();
        state.commitSlipClip(0, 0, 1.0);
        QCOMPARE(state.lastMessage(), QStringLiteral("Track is locked"));
        QCOMPARE(state.undoHistory().size(), steps);
        QCOMPARE(state.project()->tracks().at(0).clips.at(0).srcIn, drift::secondsToUs(3.0));
    }
    {
        // Stopping at the media's end is a success with a message.
        AssetLibrary library;
        AppController state(&library);
        buildSlipProject(state);
        const SlipOutcome r = state.commitSlipClip(0, 0, 100.0);
        QVERIFY(r.ok);
        QCOMPARE(r.limit, 1);
        QCOMPARE(state.lastMessage(), QStringLiteral("Reached the end of the media"));
    }
}

void EditorStateTest::previewSlipFrameUrls()
{
    const QString scheme = QStringLiteral("image://slipframe/");
    AssetLibrary library;
    AppController state(&library);
    buildSlipProject(state, 1);
    state.project()->setFps(30);

    SlipPreview p = state.previewSlipClip(0, 0, 1.0);
    QVERIFY(p.ok);
    const QString first = p.firstFrameUrl;
    const QString last = p.lastFrameUrl;
    QVERIFY(first.startsWith(scheme));
    QVERIFY(last.startsWith(scheme));
    drift::SlipFrameRequest req;
    QVERIFY(drift::parseSlipFrameId(first.mid(scheme.size()), &req));
    QCOMPARE(req.sourceUs, drift::secondsToUs(4.0)); // the new srcIn
    QCOMPARE(req.path, QStringLiteral("/nonexistent/shot.mp4"));
    QVERIFY(drift::parseSlipFrameId(last.mid(scheme.size()), &req));
    QVERIFY(qAbs(req.sourceUs - drift::secondsToUs(7.0)) <= drift::secondsToUs(1.0 / 30.0) + 1);

    // Reversed, the clip starts on the source's later end.
    state.project()->tracks()[0].clips[0].reverse = true;
    p = state.previewSlipClip(0, 0, 1.0);
    QVERIFY(drift::parseSlipFrameId(p.firstFrameUrl.mid(scheme.size()), &req));
    QVERIFY(qAbs(req.sourceUs - drift::secondsToUs(7.0)) <= drift::secondsToUs(1.0 / 30.0) + 1);
    // The captions name the source time of the frame each url shows: later media first.
    QVERIFY(qAbs(p.firstFrameSourceSeconds - 7.0) <= 1.0 / 30.0 + 1e-6);
    QVERIFY(qAbs(p.lastFrameSourceSeconds - 4.0) <= 1.0 / 30.0 + 1e-6);

    // The clip's crop and straighten angle ride along.
    state.project()->tracks()[0].clips[0].sourceFrame = QRectF(0.25, 0.1, 0.5, 0.8);
    state.project()->tracks()[0].clips[0].sourceFrameAngle = 3.5;
    p = state.previewSlipClip(0, 0, 1.0);
    QVERIFY(drift::parseSlipFrameId(p.firstFrameUrl.mid(scheme.size()), &req));
    QCOMPARE(req.frame, QRectF(0.25, 0.1, 0.5, 0.8));
    QCOMPARE(req.angle, 3.5);
    state.project()->tracks()[0].clips[0].sourceFrame = QRectF(0, 0, 1, 1);
    state.project()->tracks()[0].clips[0].sourceFrameAngle = 0.0;

    // Audio has no picture.
    p = state.previewSlipClip(1, 0, 1.0);
    QVERIFY(p.ok);
    QVERIFY(p.firstFrameUrl.isEmpty());
    QVERIFY(p.lastFrameUrl.isEmpty());

    // So does a composite (it has no path).
    state.project()->tracks()[0].clips[0].type = drift::ClipType::Composite;
    state.project()->tracks()[0].clips[0].path.clear();
    p = state.previewSlipClip(0, 0, 0.0);
    QVERIFY(p.ok);
    QVERIFY(p.firstFrameUrl.isEmpty());
}

void EditorStateTest::slipFrameIdRoundTrips()
{
    const QString scheme = QStringLiteral("image://slipframe/");
    const QStringList paths = {
        QStringLiteral("/tmp/a b/clip.mp4"), QStringLiteral("/tmp/a&b.mp4"), QStringLiteral("/tmp/a#b.mp4"),
        QStringLiteral("/tmp/a?b.mp4"),      QStringLiteral("/tmp/100%25.mp4"), QStringLiteral("/tmp/a+b.mp4"),
        QStringLiteral("/tmp/niño.mp4"), QStringLiteral("/tmp/%2F.mp4"),
        QString::fromUtf8("/tmp/日本語/クリップ.mp4"),
    };
    for (const QString &path : paths) {
        const QString url = drift::slipFrameUrl(path, 1234567, 90, 1);
        QVERIFY2(url.startsWith(scheme), qPrintable(path));
        drift::SlipFrameRequest req;
        // QML hands the provider the url's path and query after QUrl has decoded it to Unicode.
        const QString id = QUrl(url).toString(QUrl::RemoveScheme | QUrl::RemoveAuthority).mid(1);
        QVERIFY2(drift::parseSlipFrameId(id, &req), qPrintable(path));
        QCOMPARE(req.path, path);
        QCOMPARE(req.sourceUs, drift::TimeUs{1234567});
        QCOMPARE(req.rotation, 90);
        QCOMPARE(req.salt, 1);
    }
    drift::SlipFrameRequest req;
    QVERIFY(!drift::parseSlipFrameId(QString(), &req));
    QVERIFY(!drift::parseSlipFrameId(QStringLiteral("f"), &req));
    QVERIFY(!drift::parseSlipFrameId(QStringLiteral("f?us=1"), &req));
    QVERIFY(!drift::parseSlipFrameId(QStringLiteral("f?path=x"), &req));
    QVERIFY(!drift::parseSlipFrameId(QStringLiteral("f?path=x&us=abc"), &req));
    QVERIFY(!drift::parseSlipFrameId(QStringLiteral("f?path=&us=1"), &req));
}

void EditorStateTest::slipToolShortcut()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestSlipTool"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("shortcuts"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });
    QSettings().remove(QStringLiteral("shortcuts"));

    AssetLibrary library;
    AppController state(&library);
    QCOMPARE(state.shortcutFor(QStringLiteral("slipTool")), QStringLiteral("Y"));
    int slipActions = 0;
    int usingY = 0;
    for (const drift::KeymapAction &action : state.actions()) {
        const QString id = action.id;
        slipActions += id == QLatin1String("slipTool") ? 1 : 0;
        usingY += state.shortcutFor(id) == QLatin1String("Y") ? 1 : 0;
    }
    QCOMPARE(slipActions, 1);
    QCOMPARE(usingY, 1);
}





void EditorStateTest::commitTrimSendsOneTimelineNotification()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(false);
    buildOneClipProject(state, 0.0, 10.0);

    // Releasing a trim used to announce the timeline three times -- once for the edit, once for
    // the undo push, once from finishEdit -- and each one rebuilt every clip in the project into
    // QVariantMaps. commitTrim batches the lot behind a single notification.
    QSignalSpy spy(&state, &AppController::tracksChanged);
    state.beginPreviewDrag(QStringLiteral("Trim clip"));
    state.beginTrimGesture(0, 0, 1);
    state.commitTrim(0, 0, 1, 6.0);

    QCOMPARE(spy.count(), 1);
    QCOMPARE(state.m_undoStack.count(), 1);
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    QCOMPARE(drift::usToSeconds(state.project()->tracks()[0].clips[0].timelineDuration), 6.0);

    // The cache must still be correct after a batched notification, not just eventually.
    const QList<TrackView> tracks = state.tracks();
    QCOMPARE(tracks.at(0).clips.at(0).duration, 6.0);

    state.undo();
    QCOMPARE(drift::usToSeconds(state.project()->tracks()[0].clips[0].timelineDuration), 10.0);
}

void EditorStateTest::commitTrimWithoutMovementLeavesNoUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(false);
    buildOneClipProject(state, 0.0, 10.0);

    // seconds < 0 is the handler saying the gesture never moved the edge.
    state.beginPreviewDrag(QStringLiteral("Trim clip"));
    state.beginTrimGesture(0, 0, 1);
    state.commitTrim(0, 0, 1, -1.0);

    QCOMPARE(state.m_undoStack.count(), 0);
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QCOMPARE(drift::usToSeconds(state.project()->tracks()[0].clips[0].timelineDuration), 10.0);
}

void EditorStateTest::trimPushesOneUndoStepAndMarksDirty()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(false);
    buildOneClipProject(state, 0.0, 10.0);

    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QVERIFY(!state.undoAvailable());

    // What a drag actually looks like: one begin, a stream of steps, one commit.
    state.beginPreviewDrag(QStringLiteral("Trim clip"));
    state.beginTrimGesture(0, 0, 1);
    for (int i = 0; i < 40; ++i)
        state.trimClipRight(0, 0, 10.0 - i * 0.1);
    QVERIFY(state.trimGestureChangedProject());
    state.endTrimGesture();
    state.commitPreviewDrag();

    const double trimmed = drift::usToSeconds(state.project()->tracks()[0].clips[0].timelineDuration);
    QVERIFY(trimmed < 10.0);

    // The whole point: forty mutations, one undo step, and the project knows it is dirty.
    QCOMPARE(state.m_undoStack.count(), 1);
    QVERIFY(state.projectFile()->hasUnsavedChanges());

    state.undo();
    QCOMPARE(drift::usToSeconds(state.project()->tracks()[0].clips[0].timelineDuration), 10.0);
}

void EditorStateTest::trimClickWithoutMovementLeavesNoUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(false);
    buildOneClipProject(state, 0.0, 10.0);

    // Press and release on the handle without moving it.
    state.beginPreviewDrag(QStringLiteral("Trim clip"));
    state.beginTrimGesture(0, 0, 1);
    state.trimClipRight(0, 0, 10.0);
    QVERIFY(!state.trimGestureChangedProject());
    state.endTrimGesture();
    state.cancelPreviewDrag();

    QCOMPARE(state.m_undoStack.count(), 0);
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
}

void EditorStateTest::trimClipRightRejectsANoOpMove()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(false);
    buildOneClipProject(state, 0.0, 10.0);

    QSignalSpy spy(&state, &AppController::tracksChanged);

    // The edge is already here, so none of these should touch the project or notify.
    state.beginTrimGesture(0, 0, 1);
    for (int i = 0; i < 10; ++i)
        state.trimClipRight(0, 0, 10.0);
    state.endTrimGesture();

    QCOMPARE(spy.count(), 0);
    QCOMPARE(drift::usToSeconds(state.project()->tracks()[0].clips[0].timelineDuration), 10.0);
}

void EditorStateTest::tracksCacheIsInvalidatedByEveryMutation()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(false);
    buildOneClipProject(state, 0.0, 10.0);

    // The guard rail for the tracks() cache: a mutation that forgets to invalidate would serve
    // QML a stale model, which looks like a rendering bug rather than a caching one.
    auto durationInTracks = [&state] {
        return state.tracks().at(0).clips.at(0).duration;
    };

    QCOMPARE(durationInTracks(), 10.0);

    state.beginTrimGesture(0, 0, 1);
    state.trimClipRight(0, 0, 6.0);
    state.endTrimGesture();
    QCOMPARE(durationInTracks(), 6.0);

    state.setClipStart(0, 0, 3.0);
    QCOMPARE(state.tracks().at(0).clips.at(0).start, 3.0);

    state.splitClipAt(0, 0, 5.0);
    QCOMPARE(state.tracks().at(0).clips.size(), 2);

    state.undo();
    QCOMPARE(state.tracks().at(0).clips.size(), 1);
}

void EditorStateTest::trimmingOverlapClampsStaleTransitionDuration()
{
    AssetLibrary library;
    AppController state(&library);
    state.setAllowClipOverlap(true);
    state.setSnapEnabled(false);

    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clipA;
    clipA.id = QStringLiteral("clip-a");
    clipA.type = drift::ClipType::Shape;
    clipA.timelineStart = 0;
    clipA.timelineDuration = drift::secondsToUs(24.0);

    drift::Clip clipB;
    clipB.id = QStringLiteral("clip-b");
    clipB.type = drift::ClipType::Shape;
    clipB.timelineStart = drift::secondsToUs(2.0);
    clipB.timelineDuration = drift::secondsToUs(20.0);

    state.project()->tracks()[0].clips.append(clipA);
    state.project()->tracks()[0].clips.append(clipB);

    state.addTransition(0, 0, QStringLiteral("crossfade"), 0.5);
    const TransitionView overlapping = state.transitionBetweenClips(0, 0);
    QVERIFY(!overlapping.id.isEmpty());
    QVERIFY(overlapping.duration > 20.0);

    state.trimClipRight(0, 0, 2.0);

    const TransitionView adjacent = state.transitionBetweenClips(0, 0);
    QVERIFY(!adjacent.id.isEmpty());
    QCOMPARE(adjacent.duration, 0.5);
    QVERIFY(adjacent.start >= 0.0);
}

void EditorStateTest::removeTransitionDoesNotMoveOverlappingClips()
{
    AssetLibrary library;
    AppController state(&library);
    state.setAllowClipOverlap(true);
    state.setSnapEnabled(false);

    state.addTextClip(QStringLiteral("One"), 0.0);
    state.setClipDuration(0, 0, 20.0);
    state.addTextClip(QStringLiteral("Two"), 20.0);
    state.setClipDuration(0, 1, 18.5);
    state.moveClip(0, 1, 15.0);

    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::TimeUs{0});
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(15.0));

    state.addTransition(0, 0, QStringLiteral("crossfade"), 0.5);
    const TransitionView transition = state.transitionBetweenClips(0, 0);
    QVERIFY(!transition.id.isEmpty());
    const QString id = transition.id;
    const double durationBefore = state.durationSeconds();

    state.removeTransition(0, id);

    QCOMPARE(state.project()->tracks().at(0).transitions.size(), 0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::TimeUs{0});
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(15.0));
    QCOMPARE(state.durationSeconds(), durationBefore);
}

void EditorStateTest::keyframeGraphPropertySelection()
{
    AssetLibrary library;
    AppController state(&library);
    // Nothing is folded away to begin with: the strip shows every animated property of the clip.
    QVERIFY(state.keyframeGraphHiddenProperties().isEmpty());

    // A chip click hides that one curve and leaves the rest alone.
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("positionY"));
    QCOMPARE(state.keyframeGraphHiddenProperties(), QStringList { QStringLiteral("positionY") });
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("opacity"));
    QCOMPARE(state.keyframeGraphHiddenProperties(),
             (QStringList { QStringLiteral("positionY"), QStringLiteral("opacity") }));

    // Clicking the same chip again brings the curve back.
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("positionY"));
    QCOMPARE(state.keyframeGraphHiddenProperties(), QStringList { QStringLiteral("opacity") });

    // Editing a property un-hides it, and is a no-op for one that was never hidden.
    state.showKeyframeGraphProperty(QStringLiteral("opacity"));
    QVERIFY(state.keyframeGraphHiddenProperties().isEmpty());
    state.showKeyframeGraphProperty(QStringLiteral("scaleX"));
    QVERIFY(state.keyframeGraphHiddenProperties().isEmpty());

    // Effect param keys are verbatim manifest identifiers and are often camelCase, so they must
    // survive normalization intact while bare transform names stay case-insensitive.
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("fx.0.u_blurRadius"));
    QCOMPARE(state.keyframeGraphHiddenProperties(),
             QStringList { QStringLiteral("fx.0.u_blurRadius") });
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("POSITIONX"));
    QCOMPARE(state.keyframeGraphHiddenProperties(),
             (QStringList { QStringLiteral("fx.0.u_blurRadius"), QStringLiteral("positionX") }));

    // Unknown and malformed keys never reach the strip.
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("bogus"));
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("fx."));
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("fx.a.b"));
    QCOMPARE(state.keyframeGraphHiddenProperties(),
             (QStringList { QStringLiteral("fx.0.u_blurRadius"), QStringLiteral("positionX") }));
}

// The inspector row's label switches a property's animation off without discarding its keys: the
// property freezes at its first key, and switching it back on restores the animation exactly.
void EditorStateTest::keyframesCanBeDisabledPerProperty()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Animate me"), 0.0);

    const int track = state.selectedTrack();
    const int clip = state.selectedClip();

    state.setClipKeyframe(track, clip, QStringLiteral("opacity"), 0.0, 0.0);
    state.setClipKeyframe(track, clip, QStringLiteral("opacity"), 2.0, 1.0);
    QCOMPARE(state.clipAnimatedProperties(track, clip), QStringList { QStringLiteral("opacity") });
    QVERIFY(state.clipPropertyKeyframesEnabled(track, clip, QStringLiteral("opacity")));
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("opacity"), 2.0, 1.0), 1.0);

    state.toggleClipPropertyKeyframesEnabled(track, clip, QStringLiteral("opacity"));
    QVERIFY(!state.clipPropertyKeyframesEnabled(track, clip, QStringLiteral("opacity")));
    // Frozen at the first key, everywhere.
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("opacity"), 2.0, 1.0), 0.0);
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("opacity"), 1.0, 1.0), 0.0);
    // The keys themselves survive, so the strip still has a curve to draw.
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("opacity")).size(), 2);
    QCOMPARE(state.clipAnimatedProperties(track, clip), QStringList { QStringLiteral("opacity") });

    state.toggleClipPropertyKeyframesEnabled(track, clip, QStringLiteral("opacity"));
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("opacity"), 2.0, 1.0), 1.0);

    // Undo takes the switch back with it.
    state.toggleClipPropertyKeyframesEnabled(track, clip, QStringLiteral("opacity"));
    state.undo();
    QVERIFY(state.clipPropertyKeyframesEnabled(track, clip, QStringLiteral("opacity")));

    // A property with no keys has no animation to switch off.
    state.toggleClipPropertyKeyframesEnabled(track, clip, QStringLiteral("rotation"));
    QVERIFY(state.clipPropertyKeyframesEnabled(track, clip, QStringLiteral("rotation")));
    QVERIFY(!state.clipAnimatedProperties(track, clip).contains(QStringLiteral("rotation")));

    // A single key is the case where switching off changes nothing on screen, so it is also the
    // one most likely to look like a dead click: it still has to toggle both ways.
    state.setClipKeyframe(track, clip, QStringLiteral("rotation"), 1.0, 45.0);
    state.toggleClipPropertyKeyframesEnabled(track, clip, QStringLiteral("rotation"));
    QVERIFY(!state.clipPropertyKeyframesEnabled(track, clip, QStringLiteral("rotation")));
    state.toggleClipPropertyKeyframesEnabled(track, clip, QStringLiteral("rotation"));
    QVERIFY(state.clipPropertyKeyframesEnabled(track, clip, QStringLiteral("rotation")));
}

void EditorStateTest::linkedScaleKeyframesUndoTogether()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Scale animation"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    QVERIFY(track >= 0);
    QVERIFY(clip >= 0);

    const auto widthBefore = state.clipKeyframes(track, clip, QStringLiteral("scaleX"));
    const auto heightBefore = state.clipKeyframes(track, clip, QStringLiteral("scaleY"));

    auto keyAt = [&](const QString &prop, double seconds) -> QVariantMap {
        for (const drift::KeyframePointView &v : state.clipKeyframes(track, clip, prop)) {
            const QVariantMap key = drift::json::toVariant(v).toMap();
            if (qAbs(key.value(QStringLiteral("seconds")).toDouble() - seconds) < 0.001)
                return key;
        }
        return {};
    };

    const QStringList scaleProps{QStringLiteral("scaleX"), QStringLiteral("scaleY")};
    const auto xBefore = state.clipKeyframes(track, clip, QStringLiteral("positionX"));
    state.keyframes()->addKeysAt(track, clip, scaleProps, 1.0);
    QVERIFY(!keyAt(QStringLiteral("scaleX"), 1.0).isEmpty());
    QVERIFY(!keyAt(QStringLiteral("scaleY"), 1.0).isEmpty());
    QVERIFY(keyAt(QStringLiteral("positionX"), 1.0).isEmpty());

    state.undo();
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("scaleX")), widthBefore);
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("scaleY")), heightBefore);
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("positionX")), xBefore);

    state.redo();
    QVERIFY(!keyAt(QStringLiteral("scaleX"), 1.0).isEmpty());
    QVERIFY(!keyAt(QStringLiteral("scaleY"), 1.0).isEmpty());

    state.keyframes()->removeKeysAt(track, clip, scaleProps, 1.0);
    QVERIFY(keyAt(QStringLiteral("scaleX"), 1.0).isEmpty());
    QVERIFY(keyAt(QStringLiteral("scaleY"), 1.0).isEmpty());

    state.undo();
    QVERIFY(!keyAt(QStringLiteral("scaleX"), 1.0).isEmpty());
    QVERIFY(!keyAt(QStringLiteral("scaleY"), 1.0).isEmpty());

    state.redo();
    QVERIFY(keyAt(QStringLiteral("scaleX"), 1.0).isEmpty());
    QVERIFY(keyAt(QStringLiteral("scaleY"), 1.0).isEmpty());

    // Clearing animation leaves the values seen at the playhead as static defaults
    // and is also a single undoable change for both dimensions.
    state.keyframes()->addKeysAt(track, clip, scaleProps, 1.0);
    state.keyframes()->addKeysAt(track, clip, scaleProps, 2.0);
    state.setPlayheadSeconds(1.0);
    state.keyframes()->clearProperties(track, clip, scaleProps);
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("scaleX")).size(), 1);
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("scaleY")).size(), 1);
    QVERIFY(!keyAt(QStringLiteral("scaleX"), 0.0).isEmpty());
    QVERIFY(!keyAt(QStringLiteral("scaleY"), 0.0).isEmpty());
    state.undo();
    QVERIFY(!keyAt(QStringLiteral("scaleX"), 2.0).isEmpty());
    QVERIFY(!keyAt(QStringLiteral("scaleY"), 2.0).isEmpty());
    state.redo();
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("scaleX")).size(), 1);
    QCOMPARE(state.clipKeyframes(track, clip, QStringLiteral("scaleY")).size(), 1);
}

void EditorStateTest::movingAKeyframeKeepsItsShapeAndRefusesCollisions()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Motion test"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.setPositionLinked(false);

    const QString prop = QStringLiteral("positionX");
    state.setClipKeyframe(track, clip, prop, 0.0, 100.0);
    state.setClipKeyframe(track, clip, prop, 1.0, 300.0);
    state.setClipKeyframe(track, clip, prop, 2.0, 500.0);
    state.setKeyframeTangents(track, clip, prop, 1.0, -0.2, -10.0, 0.3, 20.0, true);
    state.setKeyframeHold(track, clip, prop, 1.0, true);

    QVERIFY(state.previewMoveClipKeyframe(track, clip, prop, 1.0, 1.4, 320.0));
    state.commitPreviewDrag();

    const QList<drift::KeyframePointView> moved = state.clipKeyframes(track, clip, prop);
    QCOMPARE(moved.size(), 3);
    const drift::KeyframePointView &key = moved.at(1);
    QVERIFY(qAbs(key.seconds - 1.4) < 0.001);
    QCOMPARE(key.value, 320.0);
    QCOMPARE(key.inDy, -10.0);
    QCOMPARE(key.outDy, 20.0);
    QVERIFY(key.corner);
    QVERIFY(key.hold);

    QVERIFY(!state.previewMoveClipKeyframe(track, clip, prop, 1.4, 2.0, 320.0));
    const QList<drift::KeyframePointView> after = state.clipKeyframes(track, clip, prop);
    QCOMPARE(after.size(), 3);
    QVERIFY(qAbs(after.at(1).seconds - 1.4) < 0.001);
    QCOMPARE(after.at(2).value, 500.0);
}

void EditorStateTest::linkedPositionKeyframesAndTangents()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Motion test"), 0.0);

    const int track = state.selectedTrack();
    const int clip = state.selectedClip();

    QVERIFY(state.positionLinked());

    // Initially position keyframes on x and y
    state.setClipKeyframe(track, clip, QStringLiteral("positionX"), 0.0, 100.0);
    state.setClipKeyframe(track, clip, QStringLiteral("positionY"), 0.0, 200.0);
    state.setClipKeyframe(track, clip, QStringLiteral("positionX"), 2.0, 500.0); // +400 span
    state.setClipKeyframe(track, clip, QStringLiteral("positionY"), 2.0, 400.0); // +200 span

    // 1. Setting keyframe at 1.0 on x automatically generates keyframe on y
    state.setClipKeyframe(track, clip, QStringLiteral("positionX"), 1.0, 300.0);
    const QList<drift::KeyframePointView> yKeys = state.clipKeyframes(track, clip, QStringLiteral("positionY"));
    bool foundYAt1 = false;
    for (const auto &item : yKeys) {
        if (qAbs(item.seconds - 1.0) < 0.05)
            foundYAt1 = true;
    }
    QVERIFY(foundYAt1);

    // 2. Setting easing to Ease at playhead syncs both x and y
    state.setPlayheadSeconds(0.0);
    state.setKeyframeInterpolation(track, clip, QStringLiteral("positionX"), QStringLiteral("ease"));
    const QList<drift::KeyframePointView> xKeysAt0 = state.clipKeyframes(track, clip, QStringLiteral("positionX"));
    const QList<drift::KeyframePointView> yKeysAt0 = state.clipKeyframes(track, clip, QStringLiteral("positionY"));
    QCOMPARE(xKeysAt0.first().easing, QStringLiteral("ease"));
    QCOMPARE(yKeysAt0.first().easing, QStringLiteral("ease"));

    // 3. Tangents synchronization: setting tangents on x scales dy on y proportionally to deltaY / deltaX (200 / 400 = 0.5)
    // outDx = 0.5s, outDy = 50.0 on x -> on y: outDx = 0.5s, outDy = 25.0
    state.setKeyframeTangents(track, clip, QStringLiteral("positionX"), 0.0, 0.0, 0.0, 0.5, 50.0, false);
    const QList<drift::KeyframePointView> xTangents = state.clipKeyframes(track, clip, QStringLiteral("positionX"));
    const QList<drift::KeyframePointView> yTangents = state.clipKeyframes(track, clip, QStringLiteral("positionY"));
    QCOMPARE(xTangents.first().outDy, 50.0);
    QCOMPARE(yTangents.first().outDy, 25.0);

    // 4. Moving keyframe at 1.0s to 1.2s moves both
    state.previewMoveClipKeyframe(track, clip, QStringLiteral("positionX"), 1.0, 1.2, 320.0);
    state.commitPreviewDrag();
    const QList<drift::KeyframePointView> movedYKeys = state.clipKeyframes(track, clip, QStringLiteral("positionY"));
    bool foundYAt1_2 = false;
    for (const auto &item : movedYKeys) {
        if (qAbs(item.seconds - 1.2) < 0.05)
            foundYAt1_2 = true;
    }
    QVERIFY(foundYAt1_2);

    // 5. Removing keyframe at 1.2s on x removes both
    state.removeClipKeyframe(track, clip, QStringLiteral("positionX"), 1.2);
    const QList<drift::KeyframePointView> afterRemoveX = state.clipKeyframes(track, clip, QStringLiteral("positionX"));
    const QList<drift::KeyframePointView> afterRemoveY = state.clipKeyframes(track, clip, QStringLiteral("positionY"));
    for (const auto &item : afterRemoveX)
        QVERIFY(qAbs(item.seconds - 1.2) > 0.05);
    for (const auto &item : afterRemoveY)
        QVERIFY(qAbs(item.seconds - 1.2) > 0.05);

    // 6. Unlinking decoupling
    state.setPositionLinked(false);
    QVERIFY(!state.positionLinked());
    state.setClipKeyframe(track, clip, QStringLiteral("positionX"), 0.5, 150.0);
    const QList<drift::KeyframePointView> unlinkedYKeys = state.clipKeyframes(track, clip, QStringLiteral("positionY"));
    bool foundYAt0_5 = false;
    for (const auto &item : unlinkedYKeys) {
        if (qAbs(item.seconds - 0.5) < 0.05)
            foundYAt0_5 = true;
    }
    QVERIFY(!foundYAt0_5);
}

// Segment easings are written through the curve editor's entry points and read back by the same
// preset id, so these pin the whole round trip: write, classify, and undo.
void EditorStateTest::segmentEasingAppliesAndUndoes()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Easing"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.setPositionLinked(false);
    const QString prop = QStringLiteral("positionX");
    state.setClipKeyframe(track, clip, prop, 0.0, 0.0);
    state.setClipKeyframe(track, clip, prop, 2.0, 100.0);

    QCOMPARE(state.keyframeSegmentEasing(track, clip, prop, 0.0).presetId,
             QStringLiteral("linear"));

    const drift::EasingSpecView cubicOut = drift::easingSpecToView(drift::findBuiltinEasingPreset(QStringLiteral("cubicOut"))->spec);
    state.setKeyframeSegmentEasing(track, clip, prop, 0.0, cubicOut);
    const drift::KeyframeSegmentEasing segment = state.keyframeSegmentEasing(track, clip, prop, 0.0);
    QCOMPARE(segment.presetId, QStringLiteral("cubicOut"));
    QVERIFY(segment.hasSegment);
    QCOMPARE(segment.samples.size(), 25);

    state.undo();
    QCOMPARE(state.keyframeSegmentEasing(track, clip, prop, 0.0).presetId,
             QStringLiteral("linear"));
}

void EditorStateTest::segmentEasingFunctionRoundTrip()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Bounce"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.setPositionLinked(false);
    const QString prop = QStringLiteral("positionX");
    state.setClipKeyframe(track, clip, prop, 0.0, 0.0);
    state.setClipKeyframe(track, clip, prop, 2.0, 100.0);

    const drift::EasingSpecView bounce = drift::easingSpecToView(drift::findBuiltinEasingPreset(QStringLiteral("bounceOut"))->spec);
    state.setKeyframeSegmentEasing(track, clip, prop, 0.0, bounce);
    QCOMPARE(state.keyframeSegmentEasing(track, clip, prop, 0.0).presetId,
             QStringLiteral("bounceOut"));
    // Bounce Out is well ahead of the straight line at the midpoint, so the value must move.
    QVERIFY(std::abs(state.propertyValueAt(track, clip, prop, 1.0, 0.0) - 50.0) > 1.0);
    QVERIFY(std::abs(state.propertyValueAt(track, clip, prop, 0.0, 0.0)) < 1e-6);
    QVERIFY(std::abs(state.propertyValueAt(track, clip, prop, 2.0, 0.0) - 100.0) < 1e-6);
}

void EditorStateTest::segmentEasingMirrorsLinkedPosition()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Linked"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.setPositionLinked(true);
    state.setClipKeyframe(track, clip, QStringLiteral("positionX"), 0.0, 0.0);
    state.setClipKeyframe(track, clip, QStringLiteral("positionX"), 2.0, 100.0);
    state.setClipKeyframe(track, clip, QStringLiteral("positionY"), 0.0, 0.0);
    state.setClipKeyframe(track, clip, QStringLiteral("positionY"), 2.0, 50.0);

    const drift::EasingSpecView cubicOut = drift::easingSpecToView(drift::findBuiltinEasingPreset(QStringLiteral("cubicOut"))->spec);
    state.setKeyframeSegmentEasing(track, clip, QStringLiteral("positionX"), 0.0, cubicOut);
    QCOMPARE(state.keyframeSegmentEasing(track, clip, QStringLiteral("positionY"), 0.0).presetId,
             QStringLiteral("cubicOut"));
}

void EditorStateTest::easingPresetStoreSaveRenameDelete()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestEasingPresets"));
    QFile::remove(drift::EasingPresetStore::storePath());
    drift::EasingPresetStore::instance().reload();

    AssetLibrary library;
    AppController state(&library);
    auto userPresets = [&state] {
        QList<drift::EasingPresetView> out;
        for (const drift::EasingPresetView &preset : state.easingPresets()) {
            if (preset.user)
                out.append(preset);
        }
        return out;
    };
    QSignalSpy changed(&state, &AppController::easingPresetsChanged);

    const drift::EasingSpecView spec = drift::easingSpecToView(drift::findBuiltinEasingPreset(QStringLiteral("cubicOut"))->spec);
    const QString id = state.saveEasingPreset(QStringLiteral("Punchy"), spec);
    QVERIFY(!id.isEmpty());
    QCOMPARE(changed.count(), 1);
    QCOMPARE(userPresets().size(), 1);
    QCOMPARE(userPresets().first().label, QStringLiteral("Punchy"));
    QCOMPARE(userPresets().first().family, QStringLiteral("user"));

    QVERIFY(state.renameEasingPreset(id, QStringLiteral("Snappy")));
    QCOMPARE(changed.count(), 2);
    QCOMPARE(userPresets().first().label, QStringLiteral("Snappy"));

    QVERIFY(state.deleteEasingPreset(id));
    QCOMPARE(changed.count(), 3);
    QCOMPARE(userPresets().size(), 0);
    QVERIFY(!state.deleteEasingPreset(id));
    QCOMPARE(changed.count(), 3);

    QFile::remove(drift::EasingPresetStore::storePath());
    drift::EasingPresetStore::instance().reload();
    QCoreApplication::setOrganizationName(org);
    QCoreApplication::setApplicationName(app);
    QStandardPaths::setTestModeEnabled(false);
}

// End-to-end noise removal through the controller: the whole clip is rendered on a worker thread
// and the result lands on a new audio track directly above the source, as one undoable edit.
void EditorStateTest::denoiseAddsCleanedClipOnTrackAbove()
{
    const QString modelDir = QString::fromUtf8(DRIFT_TEST_DENOISE_MODEL_DIR);
    if (!QDir(modelDir).exists())
        QSKIP("DeepFilterNet3 model not installed");
    qputenv("DRIFT_DENOISE_MODEL_DIR", modelDir.toUtf8());

    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("noisy.wav"));
    QProcess proc;
    proc.start(ffmpeg, {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
                        QStringLiteral("-i"),
                        QStringLiteral("anoisesrc=d=3:c=white:r=48000:a=0.1"),
                        QStringLiteral("-ac"), QStringLiteral("2"),
                        QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"), source});
    QVERIFY(proc.waitForFinished(60000) && proc.exitCode() == 0);

    AssetLibrary library;
    AppController state(&library);

    drift::Project &project = *state.project();
    drift::Track track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Clip clip;
    clip.id = QStringLiteral("src-clip");
    clip.type = drift::ClipType::Audio;
    clip.path = source;
    clip.name = QStringLiteral("Noisy");
    clip.timelineStart = drift::secondsToUs(1.5);
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(3.0);
    track.clips.append(clip);
    // A new project comes with default tracks; drop them so the indices below are the ones set up
    // here. A video track sits above the audio one, so "directly above the clip's own track" is
    // distinguishable from "at the very top of the timeline".
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(track);
    const int sourceTrack = 1;

    QSignalSpy finished(state.denoise(), &DenoiseController::finished);
    state.denoise()->apply(sourceTrack, 0);
    QVERIFY2(finished.wait(180000), "denoise did not finish");
    QCOMPARE(finished.count(), 1);
    QVERIFY2(finished.at(0).at(0).toBool(),
             qPrintable(finished.at(0).at(1).toString()));

    QCOMPARE(project.tracks().size(), 3);
    // Inserted at the source's index, pushing it down — not at the top of the timeline.
    QCOMPARE(project.tracks().at(0).type, drift::TrackType::Video);
    QCOMPARE(project.tracks().at(sourceTrack).type, drift::TrackType::Audio);
    QCOMPARE(project.tracks().at(sourceTrack + 1).clips.at(0).id, QStringLiteral("src-clip"));

    // Value copy: state.undo() below removes this track from project.tracks().
    const drift::Clip out = project.tracks().at(sourceTrack).clips.at(0);
    QVERIFY(out.id != clip.id);
    QVERIFY(out.name.contains(QStringLiteral("denoised")));
    QCOMPARE(out.type, drift::ClipType::Audio);
    QVERIFY(out.assetId.isEmpty());
    QVERIFY2(QFileInfo::exists(out.path), qPrintable(out.path));
    QVERIFY(out.path.endsWith(QStringLiteral(".flac")));
    // Stays put on the timeline, and the source window is rebased into the new media.
    QCOMPARE(out.timelineStart, clip.timelineStart);
    QCOMPARE(out.timelineDuration, clip.timelineDuration);
    QCOMPARE(out.srcIn, drift::TimeUs(0));
    QCOMPARE(out.srcOut, clip.srcOut - clip.srcIn);

    // One undoable edit: the track and the clip go together.
    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(project.tracks().size(), 2);
    QCOMPARE(project.tracks().at(sourceTrack).clips.at(0).id, QStringLiteral("src-clip"));

    QFile::remove(out.path);
}

void EditorStateTest::audioRecordingVoiceoverWorkflow()
{
    AssetLibrary library;
    AppController state(&library);

    // Initial state
    QCOMPARE(state.isRecordingAudio(), false);
    QCOMPARE(state.isAudioRecordingPaused(), false);
    QCOMPARE(state.recordingTrackIndex(), -1);
    QCOMPARE(state.audioRecordLevel(), 0.0f);
    QCOMPARE(state.audioRecordSeconds(), 0.0);
    QCOMPARE(state.audioRecordGain(), 1.0f);
    QCOMPARE(state.audioRecordLivePeakCount(), 0);

    // Gain adjustment
    state.setAudioRecordGain(1.25f);
    QCOMPARE(state.audioRecordGain(), 1.25f);
    state.setAudioRecordGain(1.0f);

    // Set up project with a 10s audio track
    drift::Project &project = *state.project();
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip existingClip;
    existingClip.id = QStringLiteral("existing-audio");
    existingClip.type = drift::ClipType::Audio;
    existingClip.timelineStart = 0;
    existingClip.timelineDuration = drift::secondsToUs(10.0);
    project.tracks()[0].clips.append(existingClip);

    // Start recording at 2.5s
    state.setPlayheadSeconds(2.5);
    QCOMPARE(state.playheadSeconds(), 2.5);
    state.startAudioRecording(0);

    if (state.isRecordingAudio()) {
        QCOMPARE(state.recordingTrackIndex(), 0);
        QVERIFY(state.playing());
        QCOMPARE(state.isAudioRecordingPaused(), false);

        // Pause recording test
        state.pauseAudioRecording();
        QVERIFY(state.isAudioRecordingPaused());
        QVERIFY(!state.playing());

        // Resume recording test
        state.resumeAudioRecording();
        QVERIFY(!state.isAudioRecordingPaused());
        QVERIFY(state.playing());

        // Toggle pause test
        state.toggleAudioRecordingPause();
        QVERIFY(state.isAudioRecordingPaused());
        state.toggleAudioRecordingPause();
        QVERIFY(!state.isAudioRecordingPaused());

        // Cancel recording test
        state.cancelAudioRecording();
        QCOMPARE(state.isRecordingAudio(), false);
        QCOMPARE(state.isAudioRecordingPaused(), false);
        QCOMPARE(state.recordingTrackIndex(), -1);
        QCOMPARE(state.playing(), false);
        QCOMPARE(state.playheadSeconds(), 2.5);
        QCOMPARE(project.tracks().at(0).clips.size(), 1);
        QCOMPARE(state.audioRecordLivePeakCount(), 0);

        // Start recording again to test commit and undo/redo
        state.setPlayheadSeconds(3.0);
        state.startAudioRecording(0);
        QVERIFY(state.isRecordingAudio());
        // A CI runner can expose an input device that never delivers samples (macOS with
        // microphone access denied), so recording starts but its clock stays at zero.
        if (!QTest::qWaitFor([&] { return state.audioRecordSeconds() >= 0.25; }, 2000)) {
            state.cancelAudioRecording();
            QSKIP("Audio input delivers no samples");
        }
        state.stopAudioRecording();
        QCOMPARE(state.isRecordingAudio(), false);
        QCOMPARE(state.isAudioRecordingPaused(), false);
        QCOMPARE(state.playing(), false);
        QCOMPARE(project.tracks().at(0).clips.size(), 2);
        QCOMPARE(state.audioRecordLivePeakCount(), 0);

        const drift::Clip &newClip = project.tracks().at(0).clips.at(1);
        QCOMPARE(newClip.type, drift::ClipType::Audio);
        QCOMPARE(newClip.timelineStart, drift::secondsToUs(3.0));
        QVERIFY(newClip.timelineDuration > 0);
        QVERIFY(QFile::exists(newClip.path));

        // Test undo
        QVERIFY(state.undoAvailable());
        state.undo();
        QCOMPARE(project.tracks().at(0).clips.size(), 1);

        // Test redo
        QVERIFY(state.redoAvailable());
        state.redo();
        QCOMPARE(project.tracks().at(0).clips.size(), 2);

        // Record a second clip consecutively without moving playhead manually
        state.startAudioRecording(0);
        QVERIFY(state.isRecordingAudio());
        QTRY_VERIFY_WITH_TIMEOUT(state.audioRecordSeconds() >= 0.25, 2000);
        state.stopAudioRecording();
        QCOMPARE(state.isRecordingAudio(), false);
        QCOMPARE(project.tracks().at(0).clips.size(), 3);

        const drift::Clip &secondClip = project.tracks().at(0).clips.at(2);
        QCOMPARE(secondClip.type, drift::ClipType::Audio);
        QVERIFY(secondClip.timelineDuration > 0);
        QVERIFY(QFile::exists(secondClip.path));
        QVERIFY(QFileInfo(secondClip.path).size() > 0);

        // Verify seeking and playback after recording two clips
        state.setPlayheadSeconds(0.0);
        QCOMPARE(state.playheadSeconds(), 0.0);
        state.setPlaying(true);
        QVERIFY(state.playing());
        QTest::qWait(500);
        state.setPlaying(false);
        QCOMPARE(state.playing(), false);
        state.setPlayheadSeconds(1.0);
        QCOMPARE(state.playheadSeconds(), 1.0);

        QFile::remove(newClip.path);
        QFile::remove(secondClip.path);

        // NOW TEST FROM SCRATCH: Empty track with 2 consecutive recordings
        project.tracks()[0].clips.clear();
        state.setPlayheadSeconds(0.0);
        QCOMPARE(project.durationUs(), 0);

        state.startAudioRecording(0);
        QVERIFY(state.isRecordingAudio());
        QTRY_VERIFY_WITH_TIMEOUT(state.audioRecordSeconds() >= 0.25, 2000);
        state.stopAudioRecording();
        QCOMPARE(state.isRecordingAudio(), false);
        QCOMPARE(project.tracks().at(0).clips.size(), 1);
        const QString path1 = project.tracks().at(0).clips.at(0).path;
        const drift::TimeUs clip0End = project.tracks().at(0).clips.at(0).timelineEnd();
        QCOMPARE(state.playheadSeconds(), drift::usToSeconds(clip0End));

        // Second recording immediately after: must start right where clip 0 ended without overlap
        state.startAudioRecording(0);
        QVERIFY(state.isRecordingAudio());
        QCOMPARE(state.playheadSeconds(), drift::usToSeconds(clip0End));
        QTRY_VERIFY_WITH_TIMEOUT(state.audioRecordSeconds() >= 0.25, 2000);
        state.stopAudioRecording();
        QCOMPARE(state.isRecordingAudio(), false);
        QCOMPARE(project.tracks().at(0).clips.size(), 2);
        const QString path2 = project.tracks().at(0).clips.at(1).path;
        const drift::TimeUs clip1Start = project.tracks().at(0).clips.at(1).timelineStart;
        const drift::TimeUs clip1End = project.tracks().at(0).clips.at(1).timelineEnd();

        // Clips must not overlap
        QVERIFY(clip1Start >= clip0End);
        QCOMPARE(state.playheadSeconds(), drift::usToSeconds(clip1End));

        // Verify FLAC files decode properly
        std::vector<float> testBuf(2048);
        int r1 = ClipReaderPool::instance().readAudioInterleaved(path1, 101, 0, 1024, 48000, testBuf.data());
        int r2 = ClipReaderPool::instance().readAudioInterleaved(path2, 102, 0, 1024, 48000, testBuf.data());
        QVERIFY(r1 > 0);
        QVERIFY(r2 > 0);

        // Third recording: test stopping via togglePlayback() (spacebar equivalent)
        state.startAudioRecording(0);
        QVERIFY(state.isRecordingAudio());
        QTRY_VERIFY_WITH_TIMEOUT(state.audioRecordSeconds() >= 0.25, 2000);
        state.togglePlayback(); // Spacebar stops recording
        QCOMPARE(state.isRecordingAudio(), false);
        QCOMPARE(state.playing(), false);
        QCOMPARE(project.tracks().at(0).clips.size(), 3);
        const QString path3 = project.tracks().at(0).clips.at(2).path;

        // Try moving the playhead to start
        state.setPlayheadSeconds(0.0);
        QCOMPARE(state.playheadSeconds(), 0.0);

        // Try playing via togglePlayback() (spacebar equivalent)
        state.togglePlayback();
        QVERIFY(state.playing());
        QTest::qWait(400);
        state.togglePlayback();
        QCOMPARE(state.playing(), false);

        // Verify seeking anywhere on timeline
        state.setPlayheadSeconds(0.5);
        QCOMPARE(state.playheadSeconds(), 0.5);

        QFile::remove(path1);
        QFile::remove(path2);
        QFile::remove(path3);
    }
}

void EditorStateTest::lockedTrackRejectsEdits()
{
    AssetLibrary library;
    AppController state(&library);
    state.setAllowClipOverlap(true);
    state.setSnapEnabled(false);

    state.addTextClip(QStringLiteral("One"), 0.0);
    state.setClipDuration(0, 0, 4.0);
    const auto start = [&] { return state.project()->tracks().at(0).clips.at(0).timelineStart; };

    state.selectClip(0, 0);
    state.setTrackLocked(0, true);
    QCOMPARE(state.selectedTrack(), -1);
    QCOMPARE(state.trackLocked(0), true);
    QCOMPARE(state.tracks().at(0).locked, true);

    state.moveClip(0, 0, 3.0);
    QCOMPARE(start(), drift::secondsToUs(0.0));
    state.selectClip(0, 0);
    QCOMPARE(state.selectedTrack(), -1);
    state.selectAllClips();
    QCOMPARE(state.selectedTrack(), -1);
    state.setPlayheadSeconds(2.0);
    state.splitAtPlayhead();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);

    state.setTrackLocked(0, false);
    QCOMPARE(state.trackLocked(0), false);
    state.moveClip(0, 0, 3.0);
    QCOMPARE(start(), drift::secondsToUs(3.0));
}

namespace {

void appendTestClips(AppController &state, int trackCount, int clipsPerTrack)
{
    drift::Project &project = *state.project();
    project.tracks().clear();
    for (int track = 0; track < trackCount; ++track) {
        project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
        for (int i = 0; i < clipsPerTrack; ++i) {
            drift::Clip clip;
            clip.id = QStringLiteral("clip-%1-%2").arg(track).arg(i);
            clip.type = drift::ClipType::Video;
            clip.name = clip.id;
            clip.timelineStart = drift::secondsToUs(2.0 * i);
            clip.timelineDuration = drift::secondsToUs(2.0);
            clip.srcIn = 0;
            clip.srcOut = clip.timelineDuration;
            project.tracks()[track].clips.append(clip);
        }
    }
}

} // namespace

void EditorStateTest::quickActionsRunThroughTriggerAction()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(false);
    appendTestClips(state, 1, 3);
    const drift::Project &project = *state.project();

    QCOMPARE(state.shortcutFor(QStringLiteral("stop")), QStringLiteral("K"));
    QCOMPARE(state.shortcutFor(QStringLiteral("rippleDelete")), QStringLiteral("Shift+Delete"));
    QCOMPARE(state.shortcutFor(QStringLiteral("openKeymap")), QStringLiteral("F1"));

    state.triggerAction(QStringLiteral("speedUp"));
    QVERIFY(!qFuzzyCompare(state.playback()->playbackRate(), 1.0));
    state.triggerAction(QStringLiteral("stop"));
    QVERIFY(!state.playing());
    QCOMPARE(state.playback()->playbackRate(), 1.0);

    state.triggerAction(QStringLiteral("selectNextClip"));
    state.selectClip(0, 0);
    state.triggerAction(QStringLiteral("selectNextClip"));
    QCOMPARE(state.selectedClip(), 1);
    state.triggerAction(QStringLiteral("selectPreviousClip"));
    QCOMPARE(state.selectedClip(), 0);
    state.triggerAction(QStringLiteral("deselectAll"));
    QCOMPARE(state.selectedClip(), -1);

    state.setPlayheadSeconds(3.0);
    state.triggerAction(QStringLiteral("selectClipAtPlayhead"));
    QCOMPARE(state.selectedClip(), 1);

    state.triggerAction(QStringLiteral("markClip"));
    QCOMPARE(state.workAreaInSeconds(), 2.0);
    QCOMPARE(state.workAreaOutSeconds(), 4.0);
    state.triggerAction(QStringLiteral("clearOut"));
    QCOMPARE(state.workAreaOutSeconds(), -1.0);
    QCOMPARE(state.workAreaInSeconds(), 2.0);
    state.triggerAction(QStringLiteral("clearIn"));
    QCOMPARE(state.workAreaInSeconds(), -1.0);

    // Ripple off, yet the action closes the gap; the toggle itself is left alone.
    QVERIFY(!state.rippleEnabled());
    state.selectClip(0, 1);
    state.triggerAction(QStringLiteral("rippleDelete"));
    QCOMPARE(project.tracks().at(0).clips.size(), 2);
    QCOMPARE(project.tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(2.0));
    QVERIFY(!state.rippleEnabled());
    state.undo();
    state.selectClip(0, 1);
    state.triggerAction(QStringLiteral("delete"));
    QCOMPARE(project.tracks().at(0).clips.size(), 2);
    QCOMPARE(project.tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(4.0));
    state.undo();

    state.triggerAction(QStringLiteral("toggleSnapping"));
    QVERIFY(state.snapEnabled());
    state.triggerAction(QStringLiteral("toggleRipple"));
    QVERIFY(state.rippleEnabled());
    state.triggerAction(QStringLiteral("toggleRipple"));
    state.triggerAction(QStringLiteral("toggleOverlap"));
    QVERIFY(state.allowClipOverlap());

    state.selectClip(0, 0);
    state.triggerAction(QStringLiteral("toggleTrackMuted"));
    QVERIFY(state.trackMuted(0));
    state.triggerAction(QStringLiteral("toggleTrackMuted"));
    QVERIFY(!state.trackMuted(0));
    state.triggerAction(QStringLiteral("toggleTrackLocked"));
    QVERIFY(state.trackLocked(0));
    // A locked track's clips cannot be selected, so the key only locks.
    QCOMPARE(state.selectedTrack(), -1);
    state.setTrackLocked(0, false);
    state.selectClip(0, 0);
    state.triggerAction(QStringLiteral("toggleTrackSolo"));
    QVERIFY(state.trackSolo(0));

    state.triggerAction(QStringLiteral("swapWithNext"));
    QCOMPARE(drift::clipById(project.tracks().at(0), QStringLiteral("clip-0-0"))->timelineStart,
             drift::secondsToUs(2.0));

    const bool mixer = state.preferences()->audioMixerVisible();
    state.triggerAction(QStringLiteral("toggleMixerStrip"));
    QCOMPARE(state.preferences()->audioMixerVisible(), !mixer);
    state.triggerAction(QStringLiteral("toggleMixerStrip"));

    state.addBookmark(1.0, QStringLiteral("a"));
    state.addBookmark(5.0, QStringLiteral("b"));
    state.setPlayheadSeconds(1.0);
    state.triggerAction(QStringLiteral("deleteBookmark"));
    QCOMPARE(state.bookmarks().size(), 1);
    state.triggerAction(QStringLiteral("deleteAllBookmarks"));
    QCOMPARE(state.bookmarks().size(), 0);

    const int trackCount = project.tracks().size();
    state.triggerAction(QStringLiteral("addAudioTrack"));
    QCOMPARE(project.tracks().size(), trackCount + 1);
    state.triggerAction(QStringLiteral("addVideoTrack"));
    QCOMPARE(project.tracks().size(), trackCount + 2);

    // Nothing selected: target-dependent actions do nothing.
    state.clearSelection();
    state.triggerAction(QStringLiteral("toggleTrackMuted"));
    state.triggerAction(QStringLiteral("removeAllEffects"));
    state.triggerAction(QStringLiteral("swapWithPrevious"));
}

// S used to cut every track under the playhead even with one clip picked, so editing a stack of
// layers meant clearing the selection before every cut (#556).
void EditorStateTest::splitShortcutFollowsSelection()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(false);

    // Two video tracks, one 0-4s clip on each, so a cut at 2s could land on either.
    drift::Project &project = *state.project();
    project.tracks().clear();
    for (int track = 0; track < 2; ++track) {
        project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
        drift::Clip clip;
        clip.id = QStringLiteral("clip-%1").arg(track);
        clip.type = drift::ClipType::Video;
        clip.name = QStringLiteral("Shot %1").arg(track);
        clip.timelineStart = 0;
        clip.timelineDuration = drift::secondsToUs(4.0);
        clip.srcIn = 0;
        clip.srcOut = clip.timelineDuration;
        project.tracks()[track].clips.append(clip);
    }
    state.setPlayheadSeconds(2.0);

    // Nothing selected: the scope is the whole timeline, as it always was.
    state.clearSelection();
    state.splitAtPlayheadForSelection();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 2);

    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);

    // One clip selected: only that track is cut.
    state.selectClip(1, 0);
    state.splitAtPlayheadForSelection();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 2);
}

void EditorStateTest::lockedTimelineRemovalRefusedWhicheverTimelineIsOpen()
{
    for (int scenario = 0; scenario < 3; ++scenario) {
        // A: main unlocked, B: main also locked, C: T open
        AssetLibrary library;
        AppController state(&library);
        state.setSnapEnabled(false);
        QString seq;
        const QString id = setUpLockedTimeline(state, &seq);
        QVERIFY(!id.isEmpty());
        if (scenario == 1) {
            state.addTextClip(QStringLiteral("Main"), 0.0);
            state.setTrackLocked(0, true);
        }
        if (scenario == 2)
            state.openSequence(seq);
        const int count = library.count();
        const qsizetype depth = state.undoHistory().size();
        const bool undoable = state.undoAvailable();

        QVERIFY2(!state.removeAsset(library.indexOfId(id)), qPrintable(QString::number(scenario)));
        QVERIFY(state.project()->hasSequence(seq));
        QCOMPARE(library.count(), count);
        QVERIFY(library.indexOfId(id) >= 0);
        QCOMPARE(state.undoHistory().size(), depth);
        QCOMPARE(state.undoAvailable(), undoable);
        QCOMPARE(state.lastMessage(), kLockRefusal);
        const QList<drift::Track> inner = state.project()->sequenceTracks(seq);
        QVERIFY(inner.at(0).locked);
        QCOMPARE(inner.at(0).clips.size(), 1);
        if (scenario == 2) {
            QCOMPARE(state.activeSequenceId(), seq);
            QCOMPARE(state.sequenceTabs().size(), 1);
        }
        if (scenario != 2) {
            // Unlock and the same removal goes through, and undo brings the timeline back.
            state.openSequence(seq);
            state.setTrackLocked(0, false);
            state.openSequence(QString());
            if (scenario == 1)
                state.setTrackLocked(0, false);
            QVERIFY(state.removeAsset(library.indexOfId(id)));
            QVERIFY(!state.project()->hasSequence(seq));
            state.undo();
            QVERIFY(state.project()->hasSequence(seq));
            QVERIFY(!state.project()->sequenceTracks(seq).at(0).locked);
        }
    }
}

void EditorStateTest::removeAssetsRefusesLockedTimeline()
{
    AssetLibrary library;
    AppController state(&library);
    QString seq;
    const QString id = setUpLockedTimeline(state, &seq);
    drift::MediaAsset other;
    other.id = QStringLiteral("unused-1");
    other.name = QStringLiteral("unused.mp4");
    other.path = QStringLiteral("/tmp/unused.mp4");
    other.kind = drift::MediaKind::Video;
    state.project()->assets().insert(other.id, other);
    state.project()->assetOrder().append(other.id);
    library.syncToProject();
    const int count = library.count();

    QCOMPARE(state.removeAssets({id, other.id}), 0);
    QCOMPARE(library.count(), count);
    QVERIFY(library.indexOfId(id) >= 0);
    QVERIFY(library.indexOfId(other.id) >= 0);
    QVERIFY(state.project()->hasSequence(seq));

    QCOMPARE(state.removeAssetsAndClips({id}), 0);
    QCOMPARE(library.count(), count);
    QVERIFY(state.project()->hasSequence(seq));
    QCOMPARE(state.project()->sequenceTracks(seq).at(0).clips.size(), 1);
}

void EditorStateTest::dissolveLastInstanceOfLockedTimelineRefused()
{
    for (const bool withEffect : {false, true}) {
        AssetLibrary library;
        TestController state(&library);
        setUpTwoClipSelection(library, state);
        state.makeCompositeFromSelection();
        const QString seq = state.project()->tracks().at(0).clips.at(0).sequenceId;
        if (withEffect)
            state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
        // Another clip on the composite's track: a dissolve would shift the selection's indices.
        drift::Clip other;
        other.id = QStringLiteral("other-clip");
        other.type = drift::ClipType::Video;
        other.timelineStart = drift::secondsToUs(100.0);
        other.timelineDuration = drift::secondsToUs(1.0);
        other.srcOut = other.timelineDuration;
        state.project()->tracks()[0].clips.append(other);
        state.notifyTracksChanged();
        state.openCompositeClip(0, 0);
        state.setTrackLocked(0, true);
        state.openSequence(QString());
        state.setSelection({ClipRefView{0, 0}});
        QCOMPARE(state.selectionCount(), 1);

        state.dissolveComposite(0, 0);
        // The refused dissolve leaves the selection as it was: just the composite, not the clips
        // the dissolve would have released.
        QCOMPARE(state.selectionCount(), 1);
        QCOMPARE(state.selectedTrack(), 0);
        QCOMPARE(state.selectedClip(), 0);
        QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
        QCOMPARE(state.project()->tracks().at(0).clips.at(0).type, drift::ClipType::Composite);
        QVERIFY(state.project()->hasSequence(seq));
        QCOMPARE(state.lastMessage(), kLockRefusal);

        // The refusal flag doesn't leak into the next edit.
        state.setClipDuration(0, 0, 2.0);
        QVERIFY(state.lastMessage() != QStringLiteral("Track is locked"));
    }
}

// A lock inside the composite's timeline only matters when dissolving would delete that timeline:
// with another instance still placed, the dissolve goes through.
void EditorStateTest::dissolveWithOtherInstancesLeftIgnoresLockedInnerTrack()
{
    AssetLibrary library;
    TestController state(&library);
    setUpTwoClipSelection(library, state);
    state.makeCompositeFromSelection();
    const drift::Clip first = state.project()->tracks().at(0).clips.at(0);
    drift::Clip second = first;
    second.id = QStringLiteral("second-instance");
    second.timelineStart = drift::secondsToUs(100.0);
    state.project()->tracks()[0].clips.append(second);
    state.notifyTracksChanged();
    state.openCompositeClip(0, 0);
    state.setTrackLocked(0, true);
    state.openSequence(QString());

    state.dissolveComposite(0, 0);
    QVERIFY(state.lastMessage() != kLockRefusal);
    QVERIFY(state.project()->hasSequence(first.sequenceId));
    int composites = 0;
    for (const drift::Clip &clip : state.project()->tracks().at(0).clips) {
        QVERIFY(clip.id != first.id);
        if (clip.type == drift::ClipType::Composite)
            ++composites;
    }
    QCOMPARE(composites, 1);
    QVERIFY(state.project()->sequenceTracks(first.sequenceId).at(0).locked);
}

void EditorStateTest::lockInOtherTimelineLeavesUnrelatedEditsAlone()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(false);
    state.addTextClip(QStringLiteral("Main"), 0.0);
    QString seq;
    setUpLockedTimeline(state, &seq);

    state.moveClip(0, 0, 3.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(3.0));

    state.openSequence(seq);
    state.setTrackLocked(0, false);
    state.addTextClip(QStringLiteral("More"), 5.0);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
}

void EditorStateTest::audioMixerTrackControlsAndMetering()
{
    AssetLibrary library;
    AppController state(&library);

    // Initial state
    QCOMPARE(state.preferences()->audioMixerVisible(), false);
    state.preferences()->setAudioMixerVisible(true);
    QCOMPARE(state.preferences()->audioMixerVisible(), true);
    state.preferences()->setAudioMixerVisible(false);
    QCOMPARE(state.preferences()->audioMixerVisible(), false);

    // Master volume & mute
    QCOMPARE(state.masterVolume(), 1.0);
    QCOMPARE(state.masterMuted(), false);
    state.setMasterVolume(1.5);
    QCOMPARE(state.masterVolume(), 1.5);
    state.setMasterMuted(true);
    QCOMPARE(state.masterMuted(), true);
    state.setMasterMuted(false);
    state.setMasterVolume(1.0);

    // Set up project with 2 audio tracks
    drift::Project &project = *state.project();
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    // Initial track values
    QCOMPARE(state.trackSolo(0), false);
    QCOMPARE(state.trackSolo(1), false);
    QCOMPARE(state.trackVolume(0), 1.0);
    QCOMPARE(state.trackVolume(1), 1.0);
    QCOMPARE(state.trackPan(0), 0.0);
    QCOMPARE(state.trackPan(1), 0.0);

    // Track solo and undo
    state.setTrackSolo(0, true);
    QCOMPARE(state.trackSolo(0), true);
    QCOMPARE(state.trackSolo(1), false);
    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(state.trackSolo(0), false);
    state.redo();
    QCOMPARE(state.trackSolo(0), true);

    // Track volume preview and commit
    state.previewTrackVolume(0, 0.75);
    QCOMPARE(state.trackVolume(0), 0.75);
    state.setTrackVolume(0, 0.5);
    QCOMPARE(state.trackVolume(0), 0.5);
    state.undo();
    QCOMPARE(state.trackVolume(0), 1.0);
    state.redo();
    QCOMPARE(state.trackVolume(0), 0.5);

    // Track pan preview and commit
    state.previewTrackPan(0, -0.4);
    QCOMPARE(state.trackPan(0), -0.4);
    state.setTrackPan(0, -0.5);
    QCOMPARE(state.trackPan(0), -0.5);
    state.undo();
    QCOMPARE(state.trackPan(0), 0.0);
    state.redo();
    QCOMPARE(state.trackPan(0), -0.5);

    // Verify tracks() dictionary exposure
    const QList<TrackView> tracks = state.tracks();
    QCOMPARE(tracks.size(), 2);
    const TrackView &t0 = tracks.at(0);
    QCOMPARE(t0.solo, true);
    QCOMPARE(t0.volume, 0.5);
    QCOMPARE(t0.pan, -0.5);

    // Audio levels query: silent while nothing plays or records.
    QCOMPARE(state.trackAudioLevels(0), AudioLevels{});
    QCOMPARE(state.masterAudioLevels(), AudioLevels{});
}

namespace {

void addSoloTestAudioTrack(drift::Project &project, const QString &clipId)
{
    drift::Track track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Clip clip;
    clip.id = clipId;
    clip.type = drift::ClipType::Audio;
    clip.path = QStringLiteral("/tmp/%1.wav").arg(clipId);
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(5.0);
    clip.srcOut = clip.timelineDuration;
    track.clips.append(clip);
    project.tracks().append(track);
}

} // namespace

// The preview's "Audio only" message names the clip the mixer plays: solo, mute and a video
// clip's embedded audio all count.
void EditorStateTest::activeAudioClipFollowsSolo()
{
    AssetLibrary library;
    AppController state(&library);
    drift::Project &project = *state.project();
    project.tracks().clear();
    addSoloTestAudioTrack(project, QStringLiteral("a0"));
    addSoloTestAudioTrack(project, QStringLiteral("a1"));
    project.ensureTrackIds();
    state.setPlayheadSeconds(1.0);

    const auto activeId = [&] { return state.activeAudioClipAtPlayhead().id; };
    QCOMPARE(activeId(), QStringLiteral("a1"));
    state.setTrackSolo(0, true);
    QCOMPARE(activeId(), QStringLiteral("a0"));
    project.tracks()[0].muted = true;
    QVERIFY(state.activeAudioClipAtPlayhead().kind.isEmpty());
    project.tracks()[0].muted = false;
    state.setTrackSolo(0, false);

    drift::Track video{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Clip clip;
    clip.id = QStringLiteral("v0");
    clip.type = drift::ClipType::Video;
    clip.path = QStringLiteral("/tmp/v0.mp4");
    clip.timelineDuration = drift::secondsToUs(5.0);
    clip.srcOut = clip.timelineDuration;
    video.clips.append(clip);
    project.tracks().append(video);
    project.ensureTrackIds();
    state.setTrackSolo(2, true);
    QCOMPARE(activeId(), QStringLiteral("v0"));
    project.tracks()[2].clips[0].suppressEmbeddedAudio = true;
    QVERIFY(state.activeAudioClipAtPlayhead().kind.isEmpty());
}

void EditorStateTest::beatGridStaleOnSolo()
{
    AssetLibrary library;
    AppController state(&library);
    drift::Project &project = *state.project();
    project.tracks().clear();
    addSoloTestAudioTrack(project, QStringLiteral("a0"));
    addSoloTestAudioTrack(project, QStringLiteral("a1"));
    project.ensureTrackIds();

    const QByteArray base = state.audioLayoutFingerprint();
    state.setTrackSolo(1, true);
    QVERIFY(state.audioLayoutFingerprint() != base);
    state.setTrackSolo(1, false);
    QCOMPARE(state.audioLayoutFingerprint(), base);

    // Hiding a track silences it too.
    project.tracks()[1].hidden = true;
    QVERIFY(state.audioLayoutFingerprint() != base);
    project.tracks()[1].hidden = false;
    QCOMPARE(state.audioLayoutFingerprint(), base);

    // Soloing the only audible track leaves what is heard as it was.
    project.tracks()[0].muted = true;
    const QByteArray onlyOne = state.audioLayoutFingerprint();
    state.setTrackSolo(1, true);
    QCOMPARE(state.audioLayoutFingerprint(), onlyOne);
}

void EditorStateTest::shapeStylePartialUpdateAndUndo()
{
    AssetLibrary library;
    AppController state(&library);

    // "circle" is a catalog id, not a ShapeKind name — it must resolve to an ellipse in a square
    // box, since every shape now simply fills its layout rect.
    state.addShapeClip(QStringLiteral("circle"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    QVERIFY(track >= 0);
    QVERIFY(clip >= 0);

    const auto layerNamed = [&](const QString &id) {
        const QVariantList layers = drift::appdetail::shapeStyleViewToVariant(state.selectedClipData().shapeStyle)
                                        .value(QStringLiteral("layers")).toList();
        for (const QVariant &v : layers)
            if (v.toMap().value(QStringLiteral("id")).toString() == id)
                return v.toMap();
        return QVariantMap();
    };

    QVariantMap style = drift::appdetail::shapeStyleViewToVariant(state.selectedClipData().shapeStyle);
    QCOMPARE(style.value(QStringLiteral("kind")).toString(), QStringLiteral("ellipse"));
    QCOMPARE(style.value(QStringLiteral("layers")).toList().size(), 2);

    // The legacy flat keys still land on the well-known layers, touching only what they name.
    state.setShapeStyle(track, clip,
                        {{QStringLiteral("fillKind"), QStringLiteral("linear")},
                         {QStringLiteral("fill"), QStringLiteral("#ff00ff00")},
                         {QStringLiteral("strokeStyle"), QStringLiteral("dash")}});
    QVariantMap fill = layerNamed(QStringLiteral("fill"));
    QVariantMap stroke = layerNamed(QStringLiteral("stroke"));
    QCOMPARE(fill.value(QStringLiteral("paint")).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("gradient"));
    QCOMPARE(fill.value(QStringLiteral("paint")).toMap().value(QStringLiteral("color")).toString(), QStringLiteral("#ff00ff00"));
    QCOMPARE(stroke.value(QStringLiteral("dash")).toString(), QStringLiteral("dash"));
    QCOMPARE(stroke.value(QStringLiteral("width")).toDouble(), 4.0); // untouched

    // A layer patch by id merges into that layer only.
    state.setShapeStyle(track, clip,
                        {{QStringLiteral("layer"), QVariantMap{{"id", QStringLiteral("stroke")},
                                                               {"strokeAlign", QStringLiteral("center")},
                                                               {"width", 9.0},
                                                               {"paint", QVariantMap{{"color", QStringLiteral("#ff0000ff")}}}}}});
    stroke = layerNamed(QStringLiteral("stroke"));
    QCOMPARE(stroke.value(QStringLiteral("strokeAlign")).toString(), QStringLiteral("center"));
    QCOMPARE(stroke.value(QStringLiteral("width")).toDouble(), 9.0);
    QCOMPARE(stroke.value(QStringLiteral("paint")).toMap().value(QStringLiteral("color")).toString(), QStringLiteral("#ff0000ff"));
    QCOMPARE(stroke.value(QStringLiteral("dash")).toString(), QStringLiteral("dash"));
    QCOMPARE(layerNamed(QStringLiteral("fill")).value(QStringLiteral("paint")).toMap().value(QStringLiteral("kind")).toString(),
             QStringLiteral("gradient"));

    // Out-of-range values are clamped rather than stored.
    state.setShapeStyle(track, clip, {{QStringLiteral("points"), 900}, {QStringLiteral("innerRatio"), -3.0}});
    style = drift::appdetail::shapeStyleViewToVariant(state.selectedClipData().shapeStyle);
    QCOMPARE(style.value(QStringLiteral("points")).toInt(), 60);
    QCOMPARE(style.value(QStringLiteral("innerRatio")).toDouble(), 0.05);

    // Each committed change is its own undo step.
    state.undo();
    style = drift::appdetail::shapeStyleViewToVariant(state.selectedClipData().shapeStyle);
    QCOMPARE(style.value(QStringLiteral("points")).toInt(), 5);
    QCOMPARE(layerNamed(QStringLiteral("stroke")).value(QStringLiteral("width")).toDouble(), 9.0);

    state.undo();
    QCOMPARE(layerNamed(QStringLiteral("stroke")).value(QStringLiteral("width")).toDouble(), 4.0);
    QCOMPARE(layerNamed(QStringLiteral("fill")).value(QStringLiteral("paint")).toMap().value(QStringLiteral("kind")).toString(),
             QStringLiteral("gradient"));

    state.undo();
    QCOMPARE(layerNamed(QStringLiteral("fill")).value(QStringLiteral("paint")).toMap().value(QStringLiteral("kind")).toString(),
             QStringLiteral("solid"));
}

namespace {

// Where a normalized point of a clip's box lands on the canvas at clip time 0.
QPointF shapeCanvasPoint(const drift::Clip &clip, const QPointF &u, const QSizeF &canvas)
{
    const drift::ClipLayout layout = drift::clipLayoutAt(clip, 0, canvas);
    QTransform turn;
    turn.rotate(layout.rotation);
    const QPointF d = turn.map(QPointF((u.x() * layout.frameW - layout.anchorX) * layout.scaleX,
                                       (u.y() * layout.frameH - layout.anchorY) * layout.scaleY));
    return QPointF(layout.posX + d.x(), layout.posY + d.y());
}

} // namespace

void EditorStateTest::shapeConvertToPathKeepsOutlineAndUndoes()
{
    AssetLibrary library;
    AppController state(&library);
    state.addShapeClip(QStringLiteral("star"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const drift::Clip before = state.project()->tracks().at(track).clips.at(clip);

    state.convertShapeToPath(track, clip);
    const drift::Clip after = state.project()->tracks().at(track).clips.at(clip);
    QCOMPARE(after.shapeStyle.kind, drift::ShapeKind::Path);
    QCOMPARE(after.shapeStyle.layers.size(), before.shapeStyle.layers.size());
    QCOMPARE(after.frameW, before.frameW);
    QCOMPARE(after.frameH, before.frameH);
    QCOMPARE(after.shapeStyle.contours.size(), 1);
    QCOMPARE(after.shapeStyle.contours.first().vertices.size(), 10);

    const QRectF box(0, 0, after.frameW, after.frameH);
    const QPainterPath a = drift::shapePath(before.shapeStyle, box);
    const QPainterPath b = drift::shapePath(after.shapeStyle, box);
    QVERIFY((a.boundingRect().topLeft() - b.boundingRect().topLeft()).manhattanLength() < 1e-3);
    QVERIFY((a.boundingRect().bottomRight() - b.boundingRect().bottomRight()).manhattanLength() < 1e-3);

    const QVariantMap map = drift::appdetail::shapeStyleViewToVariant(state.selectedClipData().shapeStyle);
    QCOMPARE(map.value(QStringLiteral("kind")).toString(), QStringLiteral("path"));
    QCOMPARE(map.value(QStringLiteral("contours")).toList().size(), 1);
    QCOMPARE(map.value(QStringLiteral("fillRule")).toString(),
             a.fillRule() == Qt::OddEvenFill ? QStringLiteral("evenodd") : QStringLiteral("nonzero"));
    QVERIFY(!map.value(QStringLiteral("path")).toString().isEmpty());

    state.undo();
    QCOMPARE(state.project()->tracks().at(track).clips.at(clip).shapeStyle.kind, drift::ShapeKind::Star);
}

// A vertex dragged past the box grows it; every point has to stay put on the canvas, through
// rotation and scale, and the drag is one undo step.
void EditorStateTest::shapeContoursRefitKeepsVerticesOnScreen()
{
    AssetLibrary library;
    AppController state(&library);
    state.addShapeClip(QStringLiteral("rectangle"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.convertShapeToPath(track, clip);
    const drift::Clip start = state.project()->tracks().at(track).clips.at(clip);
    const QSizeF canvas(state.project()->width(), state.project()->height());
    state.project()->tracks()[track].clips[clip].rotation.setKeyframe(0, 30.0);
    state.project()->tracks()[track].clips[clip].scaleX.setKeyframe(0, 1.4);
    state.project()->tracks()[track].clips[clip].scaleY.setKeyframe(0, 0.8);
    const drift::Clip posed = state.project()->tracks().at(track).clips.at(clip);

    QList<drift::ShapeContourView> contours = state.shapeContoursAt(track, clip);
    QCOMPARE(contours.size(), 1);
    const QList<drift::ShapeVertexView> vertices = contours.first().vertices;
    QVERIFY(vertices.size() >= 4);
    const int moved = 2;
    const QPointF droppedAt(1.5, 1.3);
    const QPointF otherBefore(vertices.at(0).x, vertices.at(0).y);
    const QPointF expectedMoved = shapeCanvasPoint(posed, droppedAt, canvas);
    const QPointF expectedOther = shapeCanvasPoint(posed, otherBefore, canvas);

    // The drag: live moves that each adopt what comes back, then the release. The vertex is
    // addressed in the box as it currently stands, since every call may refit it.
    QList<drift::ShapeContourView> live = contours;
    for (int step = 1; step <= 4; ++step) {
        const drift::Clip now = state.project()->tracks().at(track).clips.at(clip);
        // Where the target is in the box as it stands now.
        const drift::ClipLayout layout = drift::clipLayoutAt(now, 0, canvas);
        QTransform inverse;
        inverse.rotate(layout.rotation);
        const QTransform back = inverse.inverted();
        const QPointF d = back.map(expectedMoved - QPointF(layout.posX, layout.posY));
        const double t = step / 4.0;
        const QPointF full((d.x() / layout.scaleX + layout.anchorX) / layout.frameW,
                           (d.y() / layout.scaleY + layout.anchorY) / layout.frameH);
        const QPointF from(live.first().vertices.at(moved).x, live.first().vertices.at(moved).y);
        const QPointF target = from + (full - from) * t;
        drift::ShapeContourView c = live.first();
        c.vertices[moved].x = target.x();
        c.vertices[moved].y = target.y();
        live = state.setShapeContours(track, clip, {c}, step == 4);
    }

    const drift::Clip end = state.project()->tracks().at(track).clips.at(clip);
    QVERIFY(end.frameW > start.frameW);
    QVERIFY(end.frameH > start.frameH);
    const QList<drift::ShapeContourView> stored = state.shapeContoursAt(track, clip);
    const QList<drift::ShapeVertexView> sv = stored.first().vertices;
    double minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
    for (const drift::ShapeVertexView &v : sv) {
        minX = qMin(minX, v.x);
        minY = qMin(minY, v.y);
        maxX = qMax(maxX, v.x);
        maxY = qMax(maxY, v.y);
    }
    QVERIFY(qAbs(minX) < 1e-6 && qAbs(minY) < 1e-6 && qAbs(maxX - 1.0) < 1e-6 && qAbs(maxY - 1.0) < 1e-6);
    const auto at = [&](int i) { return QPointF(sv.at(i).x, sv.at(i).y); };
    QVERIFY((shapeCanvasPoint(end, at(moved), canvas) - expectedMoved).manhattanLength() < 1e-4);
    QVERIFY((shapeCanvasPoint(end, at(0), canvas) - expectedOther).manhattanLength() < 1e-4);

    // Four live moves and the release are one undo step.
    state.undo();
    const drift::Clip undone = state.project()->tracks().at(track).clips.at(clip);
    QCOMPARE(undone.frameW, posed.frameW);
    QCOMPARE(undone.frameH, posed.frameH);
    QCOMPARE(undone.shapeStyle.contours, posed.shapeStyle.contours);
}

void EditorStateTest::shapePathKeysInterpolateThroughTheApi()
{
    AssetLibrary library;
    AppController state(&library);
    state.addShapeClip(QStringLiteral("rectangle"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.convertShapeToPath(track, clip);
    const auto style = [&]() { return state.project()->tracks().at(track).clips.at(clip).shapeStyle; };

    state.setShapePathKeyed(track, clip, true);
    QCOMPARE(style().pathKeys.size(), 1);
    QVERIFY(drift::appdetail::shapeStyleViewToVariant(state.selectedClipData().shapeStyle).value(QStringLiteral("pathAnimated")).toBool());

    // Keying at the end writes the edit as a key there, leaving the first key alone.
    state.setPlayheadSeconds(2.0);
    drift::ShapeContourView c = state.shapeContoursAt(track, clip).first();
    c.vertices[0].x += 0.2;
    state.setShapeContours(track, clip, {c}, true);
    QCOMPARE(style().pathKeys.size(), 2);

    // Halfway, the first vertex is halfway between the keys. The box refits to the union of every
    // key, so compare the on-screen position rather than the stored coordinate.
    const drift::Clip posed = state.project()->tracks().at(track).clips.at(clip);
    const QSizeF canvas(state.project()->width(), state.project()->height());
    const auto screenX = [&](double seconds) {
        state.setPlayheadSeconds(seconds);
        const drift::ShapeVertexView first = state.shapeContoursAt(track, clip).first().vertices.at(0);
        return shapeCanvasPoint(state.project()->tracks().at(track).clips.at(clip), QPointF(first.x, first.y), canvas)
            .x();
    };
    Q_UNUSED(posed);
    const double a = screenX(0.0);
    const double b = screenX(2.0);
    QVERIFY(b > a);
    QVERIFY(qAbs(screenX(1.0) - (a + b) / 2.0) < 1e-3);

    state.removeShapePathKey(track, clip, 2.0);
    QCOMPARE(style().pathKeys.size(), 1);
    state.setShapePathKeyed(track, clip, false);
    QVERIFY(style().pathKeys.isEmpty());
    QVERIFY(!style().contours.isEmpty());
}

void EditorStateTest::shapeUserLibraryRoundTrip()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    QDir(drift::UserShapeStore::dir()).removeRecursively();
    drift::UserShapeStore::instance().reload();

    AssetLibrary library;
    AppController state(&library);
    QSignalSpy changed(&state, &AppController::userShapesChanged);

    // "mine" is listed even when empty.
    bool hasMine = false;
    for (const drift::ShapeCategoryView &c : state.builtinShapeCategories())
        hasMine = hasMine || c.id == QStringLiteral("mine");
    QVERIFY(hasMine);

    // A line is an open path; the open flag has to survive the .svg on disk.
    state.addShapeClip(QStringLiteral("line"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString id = state.saveShapeToLibrary(track, clip, QStringLiteral("My line"));
    QVERIFY(id.startsWith(QStringLiteral("user:")));
    QCOMPARE(changed.count(), 1);
    QVERIFY(QFileInfo::exists(QDir(drift::UserShapeStore::dir()).filePath(id.mid(5) + QStringLiteral(".svg"))));

    drift::UserShapeStore::instance().reload();
    drift::ShapeView entry;
    for (const drift::ShapeView &v : state.builtinShapes()) {
        if (v.id == id)
            entry = v;
    }
    QCOMPARE(entry.label, QStringLiteral("My line"));
    QCOMPARE(entry.category, QStringLiteral("mine"));
    QCOMPARE(entry.kind, QStringLiteral("path"));
    QVERIFY(entry.user);
    QVERIFY(entry.thumbnail.startsWith(id + QStringLiteral("?r=")));

    state.addShapeClipAt(id, -1, 5.0);
    const drift::Clip added = state.project()->tracks().at(state.selectedTrack()).clips.at(state.selectedClip());
    QCOMPARE(added.shapeStyle.kind, drift::ShapeKind::Path);
    QCOMPARE(added.shapeStyle.contours.size(), 1);
    QVERIFY(!added.shapeStyle.contours.first().closed);
    QVERIFY(!drift::firstTextLayerOfKind(added.shapeStyle.layers, drift::TextLayerKind::Fill, false)->enabled);
    QCOMPARE(added.name, QStringLiteral("My line"));

    QVERIFY(state.renameUserShape(id, QStringLiteral("Renamed")));
    drift::UserShapeStore::instance().reload();
    QCOMPARE(drift::UserShapeStore::instance().find(id)->name, QStringLiteral("Renamed"));

    // An .svg dropped in becomes a library entry and a clip.
    QTemporaryDir svgDir;
    QVERIFY(svgDir.isValid());
    const QString svgPath = svgDir.filePath(QStringLiteral("drift-test-tri.svg"));
    {
        QFile f(svgPath);
        QVERIFY2(f.open(QIODevice::WriteOnly), qPrintable(f.errorString()));
        f.write("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 10 10'><path d='M0 10 L5 0 L10 10 Z'/></svg>");
    }
    const QString svgId = state.importSvgToLibrary(svgPath);
    QVERIFY(svgId.startsWith(QStringLiteral("user:")));
    const ClipRefView ref = state.importSvgAsShapeClip(svgPath, -1, 8.0);
    QVERIFY(ref.track >= 0);
    QCOMPARE(state.importSvgAsShapeClip(QStringLiteral("/nonexistent/x.svg"), -1, 0.0).track, -1);

    QVERIFY(state.deleteUserShape(id));
    QVERIFY(state.deleteUserShape(svgId));
    QVERIFY(!state.deleteUserShape(id));
    for (const drift::ShapeView &v : state.builtinShapes())
        QVERIFY(!v.user);
    QDir(drift::UserShapeStore::dir()).removeRecursively();
    drift::UserShapeStore::instance().reload();
}

// The generic layer ops work on a shape the way they do on a caption, and a shape's style
// scalars are keyframable under the "shape." prefix.
void EditorStateTest::shapeLayersAndKeyframes()
{
    AssetLibrary library;
    AppController state(&library);
    state.addShapeClip(QStringLiteral("star"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    QVERIFY(track >= 0);

    const auto layers = [&] {
        return drift::appdetail::shapeStyleViewToVariant(state.selectedClipData().shapeStyle).value(QStringLiteral("layers")).toList();
    };
    QCOMPARE(layers().size(), 2);

    const QString shadowId = state.addStyleLayer(track, clip, QStringLiteral("shadow"));
    QVERIFY(!shadowId.isEmpty());
    QCOMPARE(layers().size(), 3);
    // Shadows go behind everything.
    QCOMPARE(layers().first().toMap().value(QStringLiteral("id")).toString(), shadowId);

    QVERIFY(state.moveStyleLayer(track, clip, shadowId, 2));
    QCOMPARE(layers().last().toMap().value(QStringLiteral("id")).toString(), shadowId);
    state.undo();
    QCOMPARE(layers().first().toMap().value(QStringLiteral("id")).toString(), shadowId);

    // Keyframes: a geometry knob and a layer field, listed, labelled and evaluated.
    state.setClipKeyframe(track, clip, QStringLiteral("shape.cornerRadius"), 0.0, 0.0);
    state.setClipKeyframe(track, clip, QStringLiteral("shape.cornerRadius"), 1.0, 40.0);
    state.setClipKeyframe(track, clip, QStringLiteral("shape.layer.stroke.width"), 0.0, 2.0);
    state.setClipKeyframe(track, clip, QStringLiteral("shape.layer.stroke.width"), 1.0, 12.0);
    state.setClipKeyframe(track, clip, QStringLiteral("shape.layer.") + shadowId + QStringLiteral(".blur"), 0.5, 9.0);
    const QStringList animated = state.clipAnimatedProperties(track, clip);
    QVERIFY(animated.contains(QStringLiteral("shape.cornerRadius")));
    QVERIFY(animated.contains(QStringLiteral("shape.layer.stroke.width")));
    QVERIFY(animated.contains(QStringLiteral("shape.layer.") + shadowId + QStringLiteral(".blur")));
    QVERIFY(!animated.contains(QStringLiteral("shape.points")));
    QCOMPARE(state.keyframePropertyLabel(track, clip, QStringLiteral("shape.cornerRadius")), QStringLiteral("Corner radius"));
    QCOMPARE(state.keyframePropertyLabel(track, clip, QStringLiteral("shape.layer.stroke.width")), QStringLiteral("Stroke · Width"));
    QVERIFY(qAbs(state.propertyValueAt(track, clip, QStringLiteral("shape.cornerRadius"), 0.5, -1.0) - 20.0) < 1.0);
    const QVariantMap keyframes = drift::appdetail::shapeStyleViewToVariant(state.selectedClipData().shapeStyle)
                                      .value(QStringLiteral("keyframes")).toMap();
    QCOMPARE(keyframes.value(QStringLiteral("layer.stroke.width")).toMap().value(QStringLiteral("points")).toList().size(), 2);

    // An unknown layer field is refused rather than stored.
    QVERIFY(!state.clipAnimatedProperties(track, clip).contains(QStringLiteral("shape.layer.stroke.nope")));
    state.setClipKeyframe(track, clip, QStringLiteral("shape.layer.stroke.nope"), 0.0, 1.0);
    QVERIFY(!state.clipAnimatedProperties(track, clip).contains(QStringLiteral("shape.layer.stroke.nope")));

    // Removing a layer drops its tracks; the others stay.
    QVERIFY(state.removeStyleLayer(track, clip, shadowId));
    QCOMPARE(layers().size(), 2);
    QVERIFY(!state.clipAnimatedProperties(track, clip).contains(QStringLiteral("shape.layer.") + shadowId + QStringLiteral(".blur")));
    QVERIFY(state.clipAnimatedProperties(track, clip).contains(QStringLiteral("shape.layer.stroke.width")));

    // The text-only spelling refuses a shape; a caption goes through the generic ops too.
    QVERIFY(state.addTextLayer(track, clip, QStringLiteral("glow")).isEmpty());
    state.addTextClip(QStringLiteral("Hi"), 2.0);
    QVERIFY(!state.addStyleLayer(state.selectedTrack(), state.selectedClip(), QStringLiteral("glow")).isEmpty());
}

// A ramp on an audio clip goes through exactly the same session, apply and replace flow a video
// clip does — the only difference is that the editor has a waveform to draw instead of a filmstrip.
void EditorStateTest::speedCurveOnAudioClipRetimesAndReplaces()
{
    AssetLibrary library;
    AppController state(&library);

    drift::Project &project = *state.project();
    drift::Clip clip;
    clip.id = QStringLiteral("clip-audio");
    clip.type = drift::ClipType::Audio;
    clip.name = QStringLiteral("Tone");
    clip.path = QStringLiteral("/tmp/tone.wav");
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(4.0);
    clip.volume.setKeyframe(0, 1.0);
    clip.volume.setKeyframe(drift::secondsToUs(4.0), 0.0);

    drift::Track track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    track.clips.append(clip);
    // A video track above the audio one, so "directly above the clip's own track" is
    // distinguishable from "at the very top".
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(track);
    const int sourceTrack = 1;

    state.speedCurve()->begin(sourceTrack, 0);
    QVERIFY2(state.speedCurve()->active(), qPrintable(state.lastMessage()));
    QCOMPARE(state.speedCurve()->clipPath(), clip.path);
    // No filmstrip on an audio clip, which is what makes the editor fall back to the waveform.
    QVERIFY(state.speedCurve()->filmstripPath().isEmpty());

    // Ramp from half speed up to double, so the retimed duration is neither the source length nor
    // a simple scale of it.
    state.speedCurve()->setPoints({drift::SpeedPoint{.pos = 0.0, .speed = 0.5}, drift::SpeedPoint{.pos = 1.0, .speed = 2.0}});
    // Timeline length is the integral of 1/speed over the source, (2/3)·ln4 ≈ 0.924 of it here —
    // not the endpoint speed and not the average of the two.
    const double retimedSeconds = state.speedCurve()->retimedDuration();
    QVERIFY2(std::fabs(retimedSeconds - 3.697) < 0.12, qPrintable(QString::number(retimedSeconds)));

    state.speedCurve()->apply();

    // The retimed copy lands on a new audio track directly above the source track.
    QCOMPARE(project.tracks().size(), 3);
    QCOMPARE(project.tracks().at(1).type, drift::TrackType::Audio);
    QCOMPARE(project.tracks().at(1).clips.size(), 1);

    const drift::Clip &retimed = project.tracks().at(1).clips.at(0);
    QVERIFY(retimed.hasSpeedCurve());
    QCOMPARE(retimed.type, drift::ClipType::Audio);
    QCOMPARE(retimed.timelineStart, clip.timelineStart);
    QCOMPARE(retimed.srcIn, clip.srcIn);
    QCOMPARE(retimed.srcOut, clip.srcOut);
    QCOMPARE(retimed.timelineDuration,
             retimed.speedCurve.retimedDurationUs(retimed.srcOut - retimed.srcIn));
    // Volume automation has to follow the retime, or the fade would land at the wrong moment. The
    // key that sat at the clip's old end belongs at its new one, not at the same wall-clock offset.
    QCOMPARE(retimed.volume.keyframes().size(), clip.volume.keyframes().size());
    QCOMPARE(retimed.volume.keyframes().firstKey(), drift::TimeUs{0});
    QVERIFY2(std::llabs(retimed.volume.keyframes().lastKey() - retimed.timelineDuration) < 100'000,
             qPrintable(QString::number(retimed.volume.keyframes().lastKey())));

    // The clip it was made from is gone rather than left playing underneath at the original rate.
    QCOMPARE(project.tracks().at(2).clips.size(), 0);

    state.undo();
    QCOMPARE(project.tracks().size(), 2);
    QCOMPARE(project.tracks().at(1).clips.size(), 1);
    QVERIFY(!project.tracks().at(1).clips.at(0).hasSpeedCurve());
}

// The speed-curve editor plots its ramp over the clip's trimmed source window, so the waveform
// behind it has to cover that window and nothing else. Drawing the whole file put the audio under
// the wrong part of the curve on any clip that had been trimmed.
void EditorStateTest::waveformPeaksForSourceRangeSlicesToTheTrimmedWindow()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("half-tone.wav"));
    // Four seconds: a tone for the first two, silence for the last two. Concatenated from two
    // sources rather than gated with volume=enable, which leaves the tail audible.
    QProcess proc;
    proc.start(ffmpeg, {QStringLiteral("-y"),
                        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                        QStringLiteral("sine=frequency=440:sample_rate=48000:duration=2"),
                        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                        QStringLiteral("anullsrc=r=48000:cl=mono:d=2"),
                        QStringLiteral("-filter_complex"),
                        QStringLiteral("[0:a][1:a]concat=n=2:v=0:a=1[out]"),
                        QStringLiteral("-map"), QStringLiteral("[out]"),
                        QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"), source});
    QVERIFY(proc.waitForFinished(60000) && proc.exitCode() == 0);

    AssetLibrary library;
    AppController state(&library);

    // The first call kicks off the decode and comes back empty; the peaks land on waveformReady.
    QSignalSpy ready(&state, &AppController::waveformReady);
    QVERIFY(state.waveformPeaksForSourceRange(source, 0.0, 2.0).isEmpty());
    QVERIFY2(ready.wait(60000), "waveform decode did not finish");

    const QList<double> loud = state.waveformPeaksForSourceRange(source, 0.0, 2.0);
    const QList<double> quiet = state.waveformPeaksForSourceRange(source, 2.0, 2.0);
    QVERIFY(loud.size() > 10);
    QCOMPARE(quiet.size(), loud.size());

    // reduceDensePeaks floors silence at 0.05 so it still draws as a hairline.
    for (const double v : loud)
        QVERIFY2(v > 0.2, qPrintable(QString::number(v)));
    for (const double v : quiet)
        QVERIFY2(v <= 0.06, qPrintable(QString::number(v)));

    // The whole-file call is what the editor used to draw: it spans both halves, so it cannot be
    // standing in for either window.
    const QList<double> whole = state.waveformPeaks(source);
    QVERIFY(whole.size() > 10);
    double wholeMin = 1.0;
    double wholeMax = 0.0;
    for (const double v : whole) {
        wholeMin = qMin(wholeMin, v);
        wholeMax = qMax(wholeMax, v);
    }
    QVERIFY(wholeMax > 0.2);
    QVERIFY(wholeMin <= 0.06);
}

// The curve editor's filmstrip and waveform both span the clip's trimmed window while the strip's
// frames are sampled across the whole media file, so the session has to publish all three numbers.
// A zero media duration would silently drop the strip back to spreading the whole file across the
// clip, which is the bug this guards.
void EditorStateTest::speedCurveSessionExposesTrimmedSourceWindow()
{
    AssetLibrary library;
    AppController state(&library);

    drift::Project &project = *state.project();

    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-video");
    asset.path = QStringLiteral("/tmp/video.mp4");
    asset.name = QStringLiteral("Video");
    asset.kind = drift::MediaKind::Video;
    asset.durationUs = drift::secondsToUs(20.0);
    project.assets().insert(asset.id, asset);
    project.assetOrder().append(asset.id);

    drift::Clip clip;
    clip.id = QStringLiteral("clip-video");
    clip.assetId = asset.id;
    clip.type = drift::ClipType::Video;
    clip.name = asset.name;
    clip.path = asset.path;
    clip.filmstripPath = QStringLiteral("/tmp/video.strip.jpg");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(7.0);
    clip.srcIn = drift::secondsToUs(5.0);
    clip.srcOut = drift::secondsToUs(12.0);

    drift::Track track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    track.clips.append(clip);
    project.tracks().clear();
    project.tracks().append(track);

    state.speedCurve()->begin(0, 0);
    QVERIFY2(state.speedCurve()->active(), qPrintable(state.lastMessage()));

    QVERIFY(std::fabs(state.speedCurve()->sourceStart() - 5.0) < 1e-6);
    QVERIFY(std::fabs(state.speedCurve()->sourceDuration() - 7.0) < 1e-6);
    QVERIFY(std::fabs(state.speedCurve()->mediaDuration() - 20.0) < 1e-6);

    // What ClipFilmstrip.sourceMapped needs: a real source length and a non-empty window inside it.
    QVERIFY(state.speedCurve()->mediaDuration() > 0.0);
    QVERIFY(state.speedCurve()->sourceDuration() > 0.0);
    QVERIFY(state.speedCurve()->sourceStart() + state.speedCurve()->sourceDuration()
            <= state.speedCurve()->mediaDuration());

    // With no asset entry the length still has to come out positive, or the strip silently falls
    // back to spreading the whole file across the clip.
    project.assets().clear();
    project.assetOrder().clear();
    state.speedCurve()->end();
    state.speedCurve()->begin(0, 0);
    QVERIFY(state.speedCurve()->active());
    QVERIFY(state.speedCurve()->mediaDuration() >= state.speedCurve()->sourceStart()
                                                  + state.speedCurve()->sourceDuration());
}

namespace {

// Generates a silent test pattern of `seconds` at `path`. Returns false when ffmpeg failed.
bool renderTestVideo(const QString &ffmpeg, const QString &path, int seconds)
{
    QProcess proc;
    proc.start(ffmpeg,
               {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
                QStringLiteral("-i"),
                QStringLiteral("testsrc=d=%1:s=320x240:r=25").arg(seconds),
                QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), path});
    return proc.waitForFinished(60000) && proc.exitCode() == 0;
}

// Imports one file into the bin and blocks until its probe has landed.
bool importAndAwait(AssetLibrary &library, const QString &path)
{
    QSignalSpy probed(&library, &AssetLibrary::assetMetadataChanged);
    const int before = library.count();
    library.importUrls({QUrl::fromLocalFile(path)});
    if (library.count() != before + 1)
        return false;
    return probed.wait(60000);
}

} // namespace

// The whole point of the feature: a project set up once — music, outro, CTA — is re-pointed at
// the next video by swapping the file under its bin row, and every clip using it stays put.
void EditorStateTest::replaceSourceRebindsClipsAndClampsTrim()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString original = dir.filePath(QStringLiteral("week1.mp4"));
    const QString replacement = dir.filePath(QStringLiteral("week2.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, original, 10));
    QVERIFY(renderTestVideo(ffmpeg, replacement, 4));

    AssetLibrary library;
    AppController state(&library);
    QVERIFY(importAndAwait(library, original));

    state.addClipFromAsset(0);
    const int trackIndex = state.selectedTrack();
    const int clipIndex = state.selectedClip();
    // addClipFromAsset returns silently on several distinct conditions, and this assertion has
    // failed on a macOS runner while passing everywhere else. Report the state that decides
    // which branch was taken, so the next such failure names the cause instead of just the line.
    QVERIFY2(trackIndex >= 0 && clipIndex >= 0,
             qPrintable(QStringLiteral("no clip selected: track=%1 clip=%2 assets=%3 kind='%4' "
                                       "path='%5' tracks=%6")
                            .arg(trackIndex)
                            .arg(clipIndex)
                            .arg(library.count())
                            .arg(library.assetAt(0).kind,
                                 library.assetAt(0).path)
                            .arg(state.project()->tracks().size())));

    drift::Project &project = *state.project();
    // Trim to a window that only the 10s original can satisfy, and drop an effect on it so the
    // work that must survive the swap is represented.
    {
        drift::Clip &clip = project.tracks()[trackIndex].clips[clipIndex];
        clip.timelineStart = drift::secondsToUs(2.0);
        clip.srcIn = drift::secondsToUs(1.0);
        clip.srcOut = drift::secondsToUs(9.0);
        clip.timelineDuration = drift::secondsToUs(8.0);
        clip.effects.append(drift::Effect{.name = QStringLiteral("gblur"), .parameters = {}, .paramKeyframes = {}, .catalogId = {}, .enabled = true, .fromStyle = false});
        clip.faceTrackPath = QStringLiteral("/tmp/stale.landmarks");
        clip.depthPath = QStringLiteral("/tmp/stale.driftdepth");
        clip.faceTrackSrcOffsetUs = drift::secondsToUs(1.0);
    }
    const QString assetId = library.assetIdAt(0);
    const drift::Clip beforeSwap = project.tracks().at(trackIndex).clips.at(clipIndex);

    QSignalSpy finished(state.bin(), &MediaBinController::replaceFinished);
    QVERIFY(state.bin()->replaceSource(0, QUrl::fromLocalFile(replacement)));
    QVERIFY2(finished.wait(60000), "replace did not finish");
    QCOMPARE(finished.count(), 1);
    QVERIFY2(finished.at(0).at(0).toBool(), qPrintable(finished.at(0).at(1).toString()));
    // The 9s out-point cannot survive a 4s file, so exactly this one clip is reported adjusted.
    QCOMPARE(finished.at(0).at(2).toInt(), 1);

    // The bin row is the same row, still the same id, now pointing somewhere else.
    QCOMPARE(library.count(), 1);
    QCOMPARE(library.assetIdAt(0), assetId);
    QCOMPARE(project.asset(assetId)->path, QFileInfo(replacement).absoluteFilePath());

    const drift::Clip &after = project.tracks().at(trackIndex).clips.at(clipIndex);
    QCOMPARE(after.id, beforeSwap.id);
    QCOMPARE(after.assetId, assetId);
    QCOMPARE(after.path, QFileInfo(replacement).absoluteFilePath());
    // Position on the timeline and the editing work on the clip both carry over untouched.
    QCOMPARE(after.timelineStart, beforeSwap.timelineStart);
    QCOMPARE(videoEffectsOf(project, after).size(), 1);
    // Landmarks were baked against the old pixels; keeping them would warp to a face the new
    // footage never had.
    QVERIFY(after.faceTrackPath.isEmpty());
    QCOMPARE(after.faceTrackSrcOffsetUs, drift::TimeUs(0));
    QVERIFY(after.depthPath.isEmpty());
    // The source window is pulled inside the shorter file, and the timeline duration follows so
    // the clip never addresses frames past the end of its media.
    const drift::TimeUs mediaDuration = project.asset(assetId)->durationUs;
    QVERIFY(mediaDuration > 0);
    QVERIFY(after.srcOut <= mediaDuration);
    QCOMPARE(after.srcIn, beforeSwap.srcIn);
    QVERIFY(after.timelineDuration < beforeSwap.timelineDuration);

    // One undo puts the asset and every clip bound to it back on the old file together.
    state.undo();
    QCOMPARE(project.asset(assetId)->path, QFileInfo(original).absoluteFilePath());
    const drift::Clip &undone = project.tracks().at(trackIndex).clips.at(clipIndex);
    QCOMPARE(undone.path, beforeSwap.path);
    QCOMPARE(undone.srcOut, beforeSwap.srcOut);
    QCOMPARE(undone.timelineDuration, beforeSwap.timelineDuration);
    QCOMPARE(undone.faceTrackPath, beforeSwap.faceTrackPath);
    QCOMPARE(undone.depthPath, beforeSwap.depthPath);
}

namespace {

// Proxy sidecar state is process-wide, so each test starts and ends with none and with the
// pattern list the user would have had.
struct ProxyTestScope
{
    explicit ProxyTestScope(AppController &state) : m_state(state)
    {
        QStandardPaths::setTestModeEnabled(true);
        m_org = QCoreApplication::organizationName();
        m_app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
        QCoreApplication::setApplicationName(QStringLiteral("DriftTestProxy"));
        QSettings().remove(QStringLiteral("proxy"));
        drift::ReverseProxyCache::instance().clearSidecars();
        m_side = drift::ReverseProxyCache::previewProxyShortSide.exchange(360);
        m_state.preferences()->setProxyNamePatterns({});
    }
    ~ProxyTestScope()
    {
        m_state.preferences()->resetProxyNamePatterns();
        drift::ReverseProxyCache::previewProxyShortSide.store(m_side);
        drift::ReverseProxyCache::instance().clearSidecars();
        QSettings().remove(QStringLiteral("proxy"));
        QCoreApplication::setOrganizationName(m_org);
        QCoreApplication::setApplicationName(m_app);
        QStandardPaths::setTestModeEnabled(false);
    }
    AppController &m_state;
    QString m_org;
    QString m_app;
    int m_side = 0;
};

} // namespace

void EditorStateTest::linkProxyValidatesAndCountsMatches()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString a = dir.filePath(QStringLiteral("a.mp4"));
    const QString b = dir.filePath(QStringLiteral("b.mp4"));
    const QString c = dir.filePath(QStringLiteral("c.mp4"));
    const QString aProxy = dir.filePath(QStringLiteral("a_proxy.mp4"));
    const QString aLong = dir.filePath(QStringLiteral("a_long.mp4"));
    const QString aText = dir.filePath(QStringLiteral("a_text.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, a, 2));
    QVERIFY(QFile::copy(a, b));
    QVERIFY(QFile::copy(a, c));
    QVERIFY(QFile::copy(a, aProxy));
    QVERIFY(QFile::copy(a, dir.filePath(QStringLiteral("b_proxy.mp4"))));
    QVERIFY(renderTestVideo(ffmpeg, aLong, 5));
    {
        QFile text(aText);
        QVERIFY(text.open(QIODevice::WriteOnly));
        text.write("not a video");
    }

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, a));
    QVERIFY(importAndAwait(library, b));
    QVERIFY(importAndAwait(library, c));
    const QString idA = library.assetIdAt(0);
    const QString idB = library.assetIdAt(1);
    const QString idC = library.assetIdAt(2);
    QCOMPARE(library.proxyState(idA), QStringLiteral("none"));

    QSignalSpy probed(&library, &AssetLibrary::proxyLinkProbed);
    library.linkProxy(idA, QUrl::fromLocalFile(aLong));
    QVERIFY(probed.wait(60000));
    QVERIFY(!probed.last().at(3).toString().isEmpty());
    QVERIFY(probed.last().at(1).toString().isEmpty());

    probed.clear();
    library.linkProxy(idA, QUrl::fromLocalFile(aText));
    QVERIFY(probed.wait(60000));
    QVERIFY(!probed.last().at(3).toString().isEmpty());

    probed.clear();
    library.linkProxy(idA, QUrl::fromLocalFile(aProxy));
    QVERIFY(probed.wait(60000));
    QCOMPARE(probed.last().at(3).toString(), QString());
    QCOMPARE(probed.last().at(1).toString(), QStringLiteral("*_proxy"));
    QCOMPARE(probed.last().at(2).toInt(), 1);
    QCOMPARE(library.proxyState(idA), QStringLiteral("none"));

    library.commitProxyRule(QStringLiteral("*_proxy"));
    QCOMPARE(state.preferences()->proxyNamePatterns(), QStringList{QStringLiteral("*_proxy")});
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(idA), QStringLiteral("linked"), 30000);
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(idB), QStringLiteral("linked"), 30000);
    QCOMPARE(library.proxyState(idC), QStringLiteral("none"));
}

void EditorStateTest::proxyGenerationWritesBesideSource()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, source, 2));

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, source));
    const QString id = library.assetIdAt(0);

    QSignalSpy fallback(&library, &AssetLibrary::proxyLocationFallback);
    library.createProxies({id});
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(id), QStringLiteral("ready"), 120000);
    QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("clip_proxy_360.mp4"))));
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("clip_proxy_360.mp4.part"))));
    QCOMPARE(fallback.count(), 0);

    library.removeProxies({id});
    QCOMPARE(library.proxyState(id), QStringLiteral("none"));
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("clip_proxy_360.mp4"))));
    QVERIFY(QFileInfo::exists(source));
}

void EditorStateTest::proxyGenerationWritesToChosenFolder()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QTemporaryDir out;
    QVERIFY(dir.isValid() && out.isValid());
    const QString source = dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, source, 2));

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, source));
    const QString id = library.assetIdAt(0);

    // Folder mode needs a folder first, and a relative path or a missing one is refused.
    state.preferences()->setProxyLocation(QStringLiteral("folder"));
    QCOMPARE(state.preferences()->proxyLocation(), QStringLiteral("beside"));
    QVERIFY(!state.preferences()->setProxyFolder(QStringLiteral("relative/dir")).isEmpty());
    QVERIFY(!state.preferences()->setProxyFolder(out.filePath(QStringLiteral("nope"))).isEmpty());
    QVERIFY(state.preferences()->setProxyFolder(out.path()).isEmpty());
    state.preferences()->setProxyLocation(QStringLiteral("folder"));
    QCOMPARE(state.preferences()->proxyLocation(), QStringLiteral("folder"));

    QSignalSpy fallback(&library, &AssetLibrary::proxyLocationFallback);
    QSignalSpy unavailable(&library, &AssetLibrary::proxyFolderUnavailable);
    library.createProxies({id});
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(id), QStringLiteral("ready"), 120000);
    const QString expected = drift::folderProxyPath(QDir::cleanPath(out.path()), source, 360);
    QVERIFY(QFileInfo::exists(expected));
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("clip_proxy_360.mp4"))));
    QCOMPARE(library.proxyWhere(id), QStringLiteral("folder"));
    QCOMPARE(library.proxyPath(id), expected);
    QCOMPARE(fallback.count(), 0);
    QCOMPARE(unavailable.count(), 0);

    library.removeProxies({id});
    QCOMPARE(library.proxyState(id), QStringLiteral("none"));
    QVERIFY(!QFileInfo::exists(expected));
    QVERIFY(QFileInfo::exists(source));
}

void EditorStateTest::chosenFolderProxyIsFoundAfterReload()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QTemporaryDir out;
    QVERIFY(dir.isValid() && out.isValid());
    const QString source = dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, source, 2));

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, source));
    const QString id = library.assetIdAt(0);
    QVERIFY(state.preferences()->setProxyFolder(out.path()).isEmpty());
    state.preferences()->setProxyLocation(QStringLiteral("folder"));
    library.createProxies({id});
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(id), QStringLiteral("ready"), 120000);

    drift::ReverseProxyCache::instance().clearSidecars();
    QCOMPARE(library.proxyState(id), QStringLiteral("none"));
    library.refreshSidecars();
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(id), QStringLiteral("ready"), 30000);
    QCOMPARE(library.proxyWhere(id), QStringLiteral("folder"));

    // A source replaced since the render makes the proxy stale: it is ignored.
    {
        QFile touched(source);
        QVERIFY(touched.open(QIODevice::ReadWrite));
        QVERIFY(touched.setFileTime(QDateTime::currentDateTime().addDays(1), QFileDevice::FileModificationTime));
    }
    drift::ReverseProxyCache::instance().clearSidecars();
    QSignalSpy scanned(&library, &AssetLibrary::sidecarScanFinished);
    library.refreshSidecars();
    // The scan has run and found nothing (not "none" only because it has not run yet).
    QTRY_VERIFY_WITH_TIMEOUT(scanned.count() >= 1, 30000);
    QCOMPARE(library.proxyState(id), QStringLiteral("none"));
}

void EditorStateTest::proxiesInPreviousFolderAreNotFoundUntilChosenAgain()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QTemporaryDir folderA;
    QTemporaryDir folderB;
    QVERIFY(dir.isValid() && folderA.isValid() && folderB.isValid());
    const QString source = dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, source, 2));

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, source));
    const QString id = library.assetIdAt(0);
    QVERIFY(state.preferences()->setProxyFolder(folderA.path()).isEmpty());
    state.preferences()->setProxyLocation(QStringLiteral("folder"));
    library.createProxies({id});
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(id), QStringLiteral("ready"), 120000);
    QCOMPARE(library.proxyWhere(id), QStringLiteral("folder"));

    // One folder: after picking B, A's proxy is not found. A scan for A still in flight when
    // B is chosen must not put it back.
    QSignalSpy scanned(&library, &AssetLibrary::sidecarScanFinished);
    library.refreshSidecars();
    QVERIFY(state.preferences()->setProxyFolder(folderB.path()).isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(scanned.count() >= 1, 30000);
    QCOMPARE(library.proxyState(id), QStringLiteral("none"));
    // Every scan has finished, the stale one included: deliver what they posted back.
    QTRY_VERIFY_WITH_TIMEOUT(library.backgroundJobsIdle(), 30000);
    QCoreApplication::processEvents();
    QCOMPARE(library.proxyState(id), QStringLiteral("none"));
    QVERIFY(QFileInfo::exists(drift::folderProxyPath(QDir::cleanPath(folderA.path()), source, 360)));

    // Choosing A again finds what is still there.
    scanned.clear();
    QVERIFY(state.preferences()->setProxyFolder(folderA.path()).isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(scanned.count() >= 1, 30000);
    QCOMPARE(library.proxyState(id), QStringLiteral("ready"));
    QCOMPARE(library.proxyWhere(id), QStringLiteral("folder"));
}

void EditorStateTest::besideProxyIsStillFoundAfterSwitchingToFolder()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QTemporaryDir out;
    QVERIFY(dir.isValid() && out.isValid());
    const QString source = dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, source, 2));

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, source));
    const QString id = library.assetIdAt(0);
    library.createProxies({id});
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(id), QStringLiteral("ready"), 120000);
    QCOMPARE(library.proxyWhere(id), QStringLiteral("beside"));

    QVERIFY(state.preferences()->setProxyFolder(out.path()).isEmpty());
    state.preferences()->setProxyLocation(QStringLiteral("folder"));
    drift::ReverseProxyCache::instance().clearSidecars();
    library.refreshSidecars();
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(id), QStringLiteral("ready"), 30000);
    QCOMPARE(library.proxyWhere(id), QStringLiteral("beside"));
    QVERIFY(QDir(out.path()).entryList(QDir::Files).isEmpty()); // nothing moved or copied
}

void EditorStateTest::missingProxyFolderFallsBackToCache()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QTemporaryDir out;
    QVERIFY(dir.isValid() && out.isValid());
    const QString a = dir.filePath(QStringLiteral("a.mp4"));
    const QString b = dir.filePath(QStringLiteral("b.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, a, 2));
    QVERIFY(QFile::copy(a, b));

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, a));
    QVERIFY(importAndAwait(library, b));
    const QString idA = library.assetIdAt(0);
    const QString idB = library.assetIdAt(1);

    const QString folder = QDir::cleanPath(out.path());
    QVERIFY(state.preferences()->setProxyFolder(folder).isEmpty());
    state.preferences()->setProxyLocation(QStringLiteral("folder"));
    QVERIFY(out.remove()); // the drive was unplugged

    QSignalSpy unavailable(&library, &AssetLibrary::proxyFolderUnavailable);
    library.createProxies({idA, idB});
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(idA), QStringLiteral("ready"), 120000);
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(idB), QStringLiteral("ready"), 120000);
    QCOMPARE(unavailable.count(), 1);
    QCOMPARE(unavailable.at(0).at(0).toString(), QDir::toNativeSeparators(folder));
    QCOMPARE(library.proxyWhere(idA), QStringLiteral("cache"));
    QCOMPARE(library.proxyWhere(idB), QStringLiteral("cache"));
    QVERIFY(QDir(dir.path()).entryList({QStringLiteral("*_proxy_*")}, QDir::Files).isEmpty());
    QVERIFY(!QFileInfo::exists(folder));

    library.removeProxies({idA, idB});
}

void EditorStateTest::removingProxiesDeletesFolderAndBesideCopies()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QTemporaryDir out;
    QVERIFY(dir.isValid() && out.isValid());
    const QString source = dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, source, 2));

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, source));
    const QString id = library.assetIdAt(0);
    library.createProxies({id});
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(id), QStringLiteral("ready"), 120000);
    const int side = drift::ReverseProxyCache::previewProxyShortSide;
    const QString beside = drift::generatedProxyPath(source, side);
    QVERIFY(QFileInfo::exists(beside));

    // The chosen folder is the source's own folder: the beside proxy is still "beside".
    QVERIFY(state.preferences()->setProxyFolder(dir.path()).isEmpty());
    state.preferences()->setProxyLocation(QStringLiteral("folder"));
    drift::ReverseProxyCache::instance().clearSidecars();
    library.refreshSidecars();
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(id), QStringLiteral("ready"), 30000);
    QCOMPARE(library.proxyWhere(id), QStringLiteral("beside"));

    // Now a real folder holding a second copy: both get deleted together.
    QVERIFY(state.preferences()->setProxyFolder(out.path()).isEmpty());
    const QString inFolder = drift::folderProxyPath(QDir::cleanPath(out.path()), source, side);
    QVERIFY(QFile::copy(beside, inFolder));
    drift::ReverseProxyCache::instance().clearSidecars();
    library.refreshSidecars();
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyWhere(id), QStringLiteral("folder"), 30000);

    library.removeProxies({id});
    QCOMPARE(library.proxyState(id), QStringLiteral("none"));
    QVERIFY(!QFileInfo::exists(inFolder));
    QVERIFY(!QFileInfo::exists(beside));
    QVERIFY(QFileInfo::exists(source));
}

void EditorStateTest::reverseRenderFallsBackToCacheWhenFolderIsMissing()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QTemporaryDir out;
    QVERIFY(dir.isValid() && out.isValid());
    const QString source = dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, source, 2));

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, source));
    const QString folder = QDir::cleanPath(out.path());
    QVERIFY(state.preferences()->setProxyFolder(folder).isEmpty());
    state.preferences()->setProxyLocation(QStringLiteral("folder"));
    QVERIFY(out.remove()); // unplugged
    state.addClipFromAsset(0);
    const int track = state.selectedTrack();
    QVERIFY(track >= 0);

    QSignalSpy finished(&state, &AppController::reverseRenderFinished);
    state.applyClipReverse(track, 0);
    QVERIFY(finished.wait(120000));
    QVERIFY(finished.at(0).at(0).toBool());
    QVERIFY(state.clipHasReverseProxy(track, 0));
    QVERIFY(!QFileInfo::exists(folder));
    QVERIFY(QDir(dir.path()).entryList({QStringLiteral("*_reversed_*.mp4")}, QDir::Files).isEmpty());
}

void EditorStateTest::reverseRenderWritesToChosenFolder()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QTemporaryDir out;
    QVERIFY(dir.isValid() && out.isValid());
    const QString source = dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, source, 2));

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, source));
    QVERIFY(state.preferences()->setProxyFolder(out.path()).isEmpty());
    state.preferences()->setProxyLocation(QStringLiteral("folder"));
    state.addClipFromAsset(0);
    const int track = state.selectedTrack();
    QVERIFY(track >= 0);

    QSignalSpy finished(&state, &AppController::reverseRenderFinished);
    state.applyClipReverse(track, 0);
    QVERIFY(finished.wait(120000));
    QVERIFY(finished.at(0).at(0).toBool());

    const QStringList written = QDir(out.path()).entryList({QStringLiteral("*_reversed_*.mp4")}, QDir::Files);
    QCOMPARE(written.size(), 1);
    QVERIFY(drift::parseFolderReversedName(source, written.first()));
    QVERIFY(QDir(dir.path()).entryList({QStringLiteral("clip_reversed_*.mp4")}, QDir::Files).isEmpty());
    QVERIFY(state.clipHasReverseProxy(track, 0));

    // Still found after the in-memory index is dropped and the folder is scanned again.
    drift::ReverseProxyCache::instance().clearSidecars();
    QVERIFY(!state.clipHasReverseProxy(track, 0));
    library.refreshSidecars();
    QTRY_VERIFY_WITH_TIMEOUT(state.clipHasReverseProxy(track, 0), 30000);
}

void EditorStateTest::proxyGenerationFallsBackToCacheWhenFolderIsReadOnly()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, source, 2));

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, source));
    const QString id = library.assetIdAt(0);

    const QFileDevice::Permissions original = QFileInfo(dir.path()).permissions();
    const auto restorePermissions =
        qScopeGuard([&] { QFile::setPermissions(dir.path(), original); });
    QVERIFY(QFile::setPermissions(dir.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
#ifdef Q_OS_WIN
    // A read-only attribute does not stop new files in a directory on Windows; a deny ACE does,
    // for administrators too.
    const QString aclTarget = QDir::toNativeSeparators(dir.path());
    QCOMPARE(QProcess::execute(QStringLiteral("icacls"),
                               {aclTarget, QStringLiteral("/deny"), QStringLiteral("*S-1-1-0:(W)")}),
             0);
    const auto restoreAcl = qScopeGuard([&] {
        QProcess::execute(QStringLiteral("icacls"),
                          {aclTarget, QStringLiteral("/remove:d"), QStringLiteral("*S-1-1-0")});
    });
#endif
    {
        QFile probe(dir.filePath(QStringLiteral("probe")));
        if (probe.open(QIODevice::WriteOnly))
            QSKIP("folder stays writable (running as root?)");
    }

    QSignalSpy fallback(&library, &AssetLibrary::proxyLocationFallback);
    library.createProxies({id});
    QVERIFY(fallback.wait(120000));
    QCOMPARE(fallback.count(), 1);
    QCOMPARE(fallback.at(0).at(0).toStringList(),
             QStringList{QDir::toNativeSeparators(QFileInfo(dir.path()).absoluteFilePath())});
    QTRY_COMPARE_WITH_TIMEOUT(library.proxyState(id), QStringLiteral("ready"), 30000);
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("clip_proxy_360.mp4"))));

    library.removeProxies({id});
}

void EditorStateTest::reverseRenderWritesBesideSource()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, source, 2));

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, source));
    state.addClipFromAsset(0);
    const int track = state.selectedTrack();
    QVERIFY(track >= 0);

    QSignalSpy fallback(&library, &AssetLibrary::proxyLocationFallback);
    QSignalSpy finished(&state, &AppController::reverseRenderFinished);
    state.applyClipReverse(track, 0);
    QVERIFY(finished.wait(120000));
    QVERIFY(finished.at(0).at(0).toBool());

    const QStringList written =
        QDir(dir.path()).entryList({QStringLiteral("clip_reversed_*.mp4")}, QDir::Files);
    QCOMPARE(written.size(), 1);
    QVERIFY(drift::parseReversedSidecarName(source, written.first()));
    QVERIFY(QDir(dir.path()).entryList({QStringLiteral("*.part")}, QDir::Files).isEmpty());
    QVERIFY(state.clipHasReverseProxy(track, 0));
    QCOMPARE(fallback.count(), 0);
}

void EditorStateTest::reverseRenderFallsBackToCacheWhenFolderIsReadOnly()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, source, 2));

    AssetLibrary library;
    AppController state(&library);
    ProxyTestScope scope(state);
    QVERIFY(importAndAwait(library, source));
    state.addClipFromAsset(0);
    const int track = state.selectedTrack();
    QVERIFY(track >= 0);

    const QFileDevice::Permissions original = QFileInfo(dir.path()).permissions();
    const auto restorePermissions =
        qScopeGuard([&] { QFile::setPermissions(dir.path(), original); });
    QVERIFY(QFile::setPermissions(dir.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
#ifdef Q_OS_WIN
    // A read-only attribute does not stop new files in a directory on Windows; a deny ACE does,
    // for administrators too.
    const QString aclTarget = QDir::toNativeSeparators(dir.path());
    QCOMPARE(QProcess::execute(QStringLiteral("icacls"),
                               {aclTarget, QStringLiteral("/deny"), QStringLiteral("*S-1-1-0:(W)")}),
             0);
    const auto restoreAcl = qScopeGuard([&] {
        QProcess::execute(QStringLiteral("icacls"),
                          {aclTarget, QStringLiteral("/remove:d"), QStringLiteral("*S-1-1-0")});
    });
#endif
    {
        QFile probe(dir.filePath(QStringLiteral("probe")));
        if (probe.open(QIODevice::WriteOnly))
            QSKIP("folder stays writable (running as root?)");
    }

    QSignalSpy fallback(&library, &AssetLibrary::proxyLocationFallback);
    QSignalSpy finished(&state, &AppController::reverseRenderFinished);
    state.applyClipReverse(track, 0);
    QVERIFY(finished.wait(120000));
    QVERIFY(finished.at(0).at(0).toBool());

    QCOMPARE(fallback.count(), 1);
    QCOMPARE(fallback.at(0).at(0).toStringList(),
             QStringList{QDir::toNativeSeparators(QFileInfo(dir.path()).absoluteFilePath())});
    QVERIFY(QDir(dir.path()).entryList({QStringLiteral("clip_reversed_*")}, QDir::Files).isEmpty());
    QVERIFY(state.clipHasReverseProxy(track, 0));

    // The cache entry is the only thing keeping the lookup alive; drop it so later tests start clean.
    const auto &clip = state.project()->tracks().at(track).clips.at(0);
    drift::TimeUs coverEnd = 0;
    const QString cached =
        drift::ReverseProxyCache::instance().lookup(source, clip.srcIn, clip.srcOut, &coverEnd);
    QVERIFY(!cached.isEmpty());
    QFile::remove(cached);
}

// A clip's type is fixed at creation and decides which track it may sit on, so audio cannot slot
// into a video row. The refusal has to leave the project exactly as it was.
void EditorStateTest::replaceSourceRefusesADifferentKind()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString video = dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, video, 4));

    const QString audio = dir.filePath(QStringLiteral("tone.wav"));
    QProcess proc;
    proc.start(ffmpeg, {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
                        QStringLiteral("-i"), QStringLiteral("sine=f=440:d=4:r=48000"),
                        QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"), audio});
    QVERIFY(proc.waitForFinished(60000) && proc.exitCode() == 0);

    AssetLibrary library;
    AppController state(&library);
    QVERIFY(importAndAwait(library, video));

    state.addClipFromAsset(0);
    // Asserted rather than assumed: both are dereferenced unguarded below, so a regression in
    // addClipFromAsset would segfault here and take the rest of the suite with it.
    const int trackIndex = state.selectedTrack();
    QVERIFY(trackIndex >= 0);
    drift::Project &project = *state.project();
    const QString assetId = library.assetIdAt(0);
    QVERIFY(project.asset(assetId));
    const QString originalPath = project.asset(assetId)->path;

    QSignalSpy undoStack(&state, &AppController::undoStackChanged);
    QSignalSpy finished(state.bin(), &MediaBinController::replaceFinished);
    QVERIFY(state.bin()->replaceSource(0, QUrl::fromLocalFile(audio)));
    QVERIFY2(finished.wait(60000), "replace did not finish");
    QVERIFY(!finished.at(0).at(0).toBool());
    QVERIFY(!finished.at(0).at(1).toString().isEmpty());

    QCOMPARE(project.asset(assetId)->path, originalPath);
    QCOMPARE(project.tracks().at(trackIndex).clips.at(0).path, originalPath);
    // A refused swap must not leave an empty step on the stack for the user to undo.
    QCOMPARE(undoStack.count(), 0);
}

// The way a freeze frame leaves the project: a PNG destination copies the bytes through
// untouched, while a .jpg destination re-encodes at the same size.
void EditorStateTest::exportImageWritesPngAndJpeg()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QImage source(64, 48, QImage::Format_ARGB32);
    source.fill(Qt::red);
    const QString sourcePath = dir.filePath(QStringLiteral("freeze.png"));
    QVERIFY(source.save(sourcePath, "PNG"));

    AssetLibrary library;
    AppController state(&library);

    drift::MediaAsset asset;
    asset.name = QStringLiteral("Freeze frame");
    asset.path = sourcePath;
    asset.kind = drift::MediaKind::Image;
    asset.width = source.width();
    asset.height = source.height();
    QVERIFY(!library.addGeneratedAsset(asset).isEmpty());

    const QString pngOut = dir.filePath(QStringLiteral("out.png"));
    QVERIFY(state.bin()->exportImage(0, QUrl::fromLocalFile(pngOut)));
    QCOMPARE(QFileInfo(pngOut).size(), QFileInfo(sourcePath).size());

    const QString jpegOut = dir.filePath(QStringLiteral("out.jpg"));
    QVERIFY(state.bin()->exportImage(0, QUrl::fromLocalFile(jpegOut)));
    const QImage written(jpegOut);
    QVERIFY(!written.isNull());
    QCOMPARE(written.size(), source.size());

    QVERIFY(!state.bin()->exportImage(1, QUrl::fromLocalFile(dir.filePath(QStringLiteral("no.png")))));
}

void EditorStateTest::startupProjectUrlFromArguments()
{
    QCOMPARE(ProjectFileController::startupProjectUrlFromArguments({QStringLiteral("drift")}), QUrl());
    QCOMPARE(ProjectFileController::startupProjectUrlFromArguments(
                 {QStringLiteral("drift"), QStringLiteral("--verbose")}),
             QUrl());

    const QString spaced = QDir::temp().filePath(QStringLiteral("Untitled Project.drift"));
    const QUrl fromPath = ProjectFileController::startupProjectUrlFromArguments(
        {QStringLiteral("drift"), QStringLiteral("--verbose"), spaced});
    QCOMPARE(fromPath, QUrl::fromLocalFile(spaced));

    const QUrl fileUrl = QUrl::fromLocalFile(spaced);
    const QUrl fromFileUrl = ProjectFileController::startupProjectUrlFromArguments(
        {QStringLiteral("drift"), fileUrl.toString()});
    QCOMPARE(fromFileUrl.toLocalFile(), spaced);
}

// --- Multicam ------------------------------------------------------------------------------

namespace {

// Three stacked cameras, no empty program track. Camera 2's media is offset 100 s from
// timeline zero so a source time taken from the wrong clip is impossible to mistake.
void appendStackedCameras(drift::Project &project)
{
    project.tracks().clear();

    auto addAsset = [&project](const QString &id, const QString &path, double durationSeconds) {
        drift::MediaAsset asset;
        asset.id = id;
        asset.path = path;
        asset.name = id;
        asset.kind = drift::MediaKind::Video;
        asset.durationUs = drift::secondsToUs(durationSeconds);
        project.assets().insert(asset.id, asset);
        project.assetOrder().append(asset.id);
    };

    auto addClip = [](drift::Track &track, const QString &id, const QString &assetId,
                      const QString &path, double startSeconds, double durationSeconds,
                      double srcInSeconds) {
        drift::Clip clip;
        clip.id = id;
        clip.assetId = assetId;
        clip.path = path;
        clip.name = id;
        clip.type = drift::ClipType::Video;
        clip.timelineStart = drift::secondsToUs(startSeconds);
        clip.timelineDuration = drift::secondsToUs(durationSeconds);
        clip.srcIn = drift::secondsToUs(srcInSeconds);
        clip.srcOut = drift::secondsToUs(srcInSeconds + durationSeconds);
        track.clips.append(clip);
    };

    addAsset(QStringLiteral("asset-cam1"), QStringLiteral("/tmp/cam1.mp4"), 60.0);
    addAsset(QStringLiteral("asset-cam2"), QStringLiteral("/tmp/cam2.mp4"), 200.0);
    addAsset(QStringLiteral("asset-cam3"), QStringLiteral("/tmp/cam3.mp4"), 60.0);

    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    addClip(project.tracks()[0], QStringLiteral("cam1"), QStringLiteral("asset-cam1"),
            QStringLiteral("/tmp/cam1.mp4"), 0.0, 10.0, 0.0);

    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    addClip(project.tracks()[1], QStringLiteral("cam2"), QStringLiteral("asset-cam2"),
            QStringLiteral("/tmp/cam2.mp4"), 0.0, 10.0, 100.0);

    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    addClip(project.tracks()[2], QStringLiteral("cam3"), QStringLiteral("asset-cam3"),
            QStringLiteral("/tmp/cam3.mp4"), 0.0, 10.0, 50.0);
}

void selectStackedCameras(AppController &state)
{
    state.selectClip(0, 0);
    state.addToSelection(1, 0);
    state.addToSelection(2, 0);
}

drift::TimeUs frameSnapped(int fps, double seconds)
{
    const drift::TimeUs step = drift::frameDurationUs(fps);
    return ((drift::secondsToUs(seconds) + step / 2) / step) * step;
}

} // namespace

void EditorStateTest::multicamSessionDoesNotMutateTheProject()
{
    AssetLibrary library;
    AppController state(&library);
    appendStackedCameras(*state.project());
    selectStackedCameras(state);

    const drift::Project before = state.project()->detachedCopy();
    QVERIFY(state.beginMulticamSession());
    QCOMPARE(state.multicamAngles().size(), 3);
    QCOMPARE(state.multicamActiveAngle(), 0);

    state.setPlayheadSeconds(4.0);
    state.switchMulticamAngle(1);

    QCOMPARE(state.multicamActiveAngle(), 1);
    QCOMPARE(state.project()->toJson(), before.toJson());
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(2).clips.size(), 1);

    const QList<MulticamProgramClip> lane = state.multicamProgramClips();
    QCOMPARE(lane.size(), 2);
    QCOMPARE(lane.at(0).angle, 0);
    QCOMPARE(lane.at(1).angle, 1);
}

void EditorStateTest::multicamRecutSplitsAnInterval()
{
    AssetLibrary library;
    AppController state(&library);
    appendStackedCameras(*state.project());
    selectStackedCameras(state);
    QVERIFY(state.beginMulticamSession());

    state.setPlayheadSeconds(4.0);
    state.switchMulticamAngle(1);

    const QList<MulticamProgramClip> lane = state.multicamProgramClips();
    QCOMPARE(lane.size(), 2);
    QCOMPARE(lane.at(0).angle, 0);
    QCOMPARE(lane.at(1).angle, 1);

    state.setPlayheadSeconds(2.0);
    state.switchMulticamAngle(2);
    const QList<MulticamProgramClip> recut = state.multicamProgramClips();
    QCOMPARE(recut.size(), 3);
    QCOMPARE(recut.at(0).angle, 0);
    QCOMPARE(recut.at(1).angle, 2);
    QCOMPARE(recut.at(2).angle, 1);
}

void EditorStateTest::multicamCancelIsIdentity()
{
    AssetLibrary library;
    AppController state(&library);
    appendStackedCameras(*state.project());
    selectStackedCameras(state);
    const drift::Project before = state.project()->detachedCopy();

    QVERIFY(state.beginMulticamSession());
    state.setPlayheadSeconds(4.0);
    state.switchMulticamAngle(1);
    state.endMulticamSession();

    QVERIFY(!state.multicamActive());
    QCOMPARE(state.project()->toJson(), before.toJson());
}

void EditorStateTest::multicamSaveSeparateWritesGappedClips()
{
    AssetLibrary library;
    AppController state(&library);
    appendStackedCameras(*state.project());
    selectStackedCameras(state);
    QVERIFY(state.beginMulticamSession());

    const drift::TimeUs cutUs = frameSnapped(state.projectFile()->projectFps(), 4.0);
    state.setPlayheadSeconds(4.0);
    state.switchMulticamAngle(1);
    state.saveMulticamAsSeparateTracks();

    QVERIFY(!state.multicamActive());
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineEnd(), cutUs);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).path, QStringLiteral("/tmp/cam1.mp4"));

    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);
    const drift::Clip &cam2 = state.project()->tracks().at(1).clips.at(0);
    QCOMPARE(cam2.timelineStart, cutUs);
    QCOMPARE(cam2.timelineEnd(), drift::secondsToUs(10.0));
    QCOMPARE(cam2.path, QStringLiteral("/tmp/cam2.mp4"));
    QCOMPARE(cam2.srcIn, drift::secondsToUs(100.0) + cutUs);

    QCOMPARE(state.project()->tracks().at(2).clips.size(), 0);

    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(2).clips.size(), 1);
}

void EditorStateTest::multicamSaveCombinedFlattensOntoTopmost()
{
    AssetLibrary library;
    AppController state(&library);
    appendStackedCameras(*state.project());
    selectStackedCameras(state);
    QVERIFY(state.beginMulticamSession());

    const drift::TimeUs cutUs = frameSnapped(state.projectFile()->projectFps(), 4.0);
    state.setPlayheadSeconds(4.0);
    state.switchMulticamAngle(1);
    state.saveMulticamCombined();

    QVERIFY(!state.multicamActive());
    const drift::Track &top = state.project()->tracks().at(0);
    QCOMPARE(top.clips.size(), 2);
    QCOMPARE(top.clips.at(0).path, QStringLiteral("/tmp/cam1.mp4"));
    QCOMPARE(top.clips.at(0).timelineEnd(), cutUs);
    QCOMPARE(top.clips.at(1).path, QStringLiteral("/tmp/cam2.mp4"));
    QCOMPARE(top.clips.at(1).timelineStart, cutUs);
    QCOMPARE(top.clips.at(1).srcIn, drift::secondsToUs(100.0) + cutUs);

    QCOMPARE(state.project()->tracks().at(1).clips.size(), 0);
    QCOMPARE(state.project()->tracks().at(2).clips.size(), 0);
}

void EditorStateTest::multicamSlicesOfOneAngleGetDistinctNames()
{
    AssetLibrary library;
    AppController state(&library);
    appendStackedCameras(*state.project());
    selectStackedCameras(state);
    QVERIFY(state.beginMulticamSession());

    // cam1 -> cam2 at 3s -> back to cam1 at 6s: cam1 is cut into two slices.
    state.setPlayheadSeconds(3.0);
    state.switchMulticamAngle(1);
    state.setPlayheadSeconds(6.0);
    state.switchMulticamAngle(0);
    state.saveMulticamCombined();

    const drift::Track &top = state.project()->tracks().at(0);
    QCOMPARE(top.clips.size(), 3);
    const QString first = top.clips.at(0).name;
    QVERIFY(!first.isEmpty());
    QCOMPARE(top.clips.at(2).path, top.clips.at(0).path);
    QCOMPARE(top.clips.at(2).name, first + QStringLiteral(" (2)"));
    QVERIFY(top.clips.at(1).name != first);
}

void EditorStateTest::multicamSessionEndsWithTheProject()
{
    AssetLibrary library;
    AppController state(&library);
    appendStackedCameras(*state.project());
    selectStackedCameras(state);
    QVERIFY(state.beginMulticamSession());
    QVERIFY(state.multicamActive());

    state.projectFile()->newProject();
    QVERIFY(!state.multicamActive());
}

void EditorStateTest::multicamSessionPublishesADecodedTilePerAngle()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate test clips");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString camA = dir.filePath(QStringLiteral("camA.mp4"));
    const QString camB = dir.filePath(QStringLiteral("camB.mp4"));
    QVERIFY(renderTestVideo(ffmpeg, camA, 5));
    QVERIFY(renderTestVideo(ffmpeg, camB, 5));

    AssetLibrary library;
    AppController state(&library);
    appendStackedCameras(*state.project());
    state.project()->tracks()[0].clips[0].path = camA;
    state.project()->tracks()[1].clips[0].path = camB;
    state.project()->tracks()[1].clips[0].srcIn = 0;
    state.project()->tracks()[1].clips[0].srcOut = drift::secondsToUs(5.0);
    selectStackedCameras(state);

    MulticamImageStore::clear();
    QVERIFY(MulticamImageStore::tile(0).isNull());

    QSignalSpy frames(&state, &AppController::multicamFramesChanged);
    state.setPlayheadSeconds(2.0);
    QVERIFY(state.beginMulticamSession());

    QVERIFY(frames.wait(60000));

    const QImage first = MulticamImageStore::tile(0);
    const QImage second = MulticamImageStore::tile(1);
    QVERIFY(!first.isNull());
    QVERIFY(!second.isNull());
    QCOMPARE(first.size(), QSize(320, 240));

    state.endMulticamSession();
    QVERIFY(!state.multicamActive());
    QVERIFY(MulticamImageStore::tile(0).isNull());
}

void EditorStateTest::multicamProviderServesTilesByAngleIdWithRevisionQuery()
{
    MulticamImageStore::clear();

    QImage stored(4, 3, QImage::Format_RGB32);
    stored.fill(Qt::green);
    MulticamImageStore::setTile(1, stored);

    MulticamImageProvider provider;
    QSize size;

    const QImage served = provider.requestImage(QStringLiteral("1?rev=7"), &size, QSize());
    QVERIFY(!served.isNull());
    QCOMPARE(served.size(), QSize(4, 3));
    QCOMPARE(size, QSize(4, 3));

    QCOMPARE(provider.requestImage(QStringLiteral("1"), &size, QSize()).size(), QSize(4, 3));
    QVERIFY(provider.requestImage(QStringLiteral("0?rev=7"), &size, QSize()).isNull());
    QVERIFY(provider.requestImage(QStringLiteral("bogus?rev=7"), &size, QSize()).isNull());

    MulticamImageStore::clear();
}

void EditorStateTest::multicamSetUpBuildsAWorkingRigFromTheBin()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate test clips");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QStringList cams = {dir.filePath(QStringLiteral("cam1.mp4")),
                              dir.filePath(QStringLiteral("cam2.mp4")),
                              dir.filePath(QStringLiteral("cam3.mp4"))};
    for (const QString &cam : cams)
        QVERIFY(renderTestVideo(ffmpeg, cam, 4));

    AssetLibrary library;
    AppController state(&library);
    for (const QString &cam : cams)
        QVERIFY(importAndAwait(library, cam));

    QVERIFY(state.multicamCanSetUp());
    QVERIFY(state.beginMulticamSession());
    state.setUpMulticamFromAssets();

    const QList<drift::Track> &tracks = state.project()->tracks();
    QCOMPARE(tracks.size(), 3);
    for (int i = 0; i < 3; ++i) {
        QCOMPARE(tracks.at(i).type, drift::TrackType::Video);
        QCOMPARE(tracks.at(i).clips.size(), 1);
        QCOMPARE(tracks.at(i).clips.at(0).timelineStart, drift::TimeUs{0});
        QVERIFY(tracks.at(i).clips.at(0).timelineDuration > 0);
    }
    QCOMPARE(tracks.at(0).muted, false);
    QCOMPARE(tracks.at(1).muted, true);
    QCOMPARE(tracks.at(2).muted, true);

    QCOMPARE(state.multicamAngles().size(), 3);
    QVERIFY(!state.multicamCanSetUp());

    state.undo();
    QVERIFY(!state.multicamActive());
    QVERIFY(state.multicamCanSetUp());
}

namespace {

// Two video clips on one track, the second twice as long, so a paste between them has to rescale.
void appendTwoVideoClips(drift::Project &project)
{
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    for (int i = 0; i < 2; ++i) {
        drift::Clip clip;
        clip.id = QStringLiteral("clip-%1").arg(i);
        clip.type = drift::ClipType::Video;
        clip.name = QStringLiteral("Shot %1").arg(i);
        clip.timelineStart = i == 0 ? 0 : drift::secondsToUs(2.0);
        clip.timelineDuration = drift::secondsToUs(i == 0 ? 2.0 : 4.0);
        clip.srcIn = 0;
        clip.srcOut = clip.timelineDuration;
        project.tracks()[0].clips.append(clip);
    }
}

QList<drift::TimeUs> keyTimes(const drift::Effect &effect, const QString &param)
{
    return effect.paramKeyframes.value(param).keyframes().keys();
}

} // namespace

// Retiming carries each key across through the moment of source it sat on, but it used to rebuild
// the track from scratch and lose the enabled flag with it — silently switching an animation the
// user had turned off back on.
void EditorStateTest::retimeKeepsDisabledKeyframeTrackDisabled()
{
    AssetLibrary library;
    AppController state(&library);

    drift::Clip clip;
    clip.id = QStringLiteral("clip-retime");
    clip.type = drift::ClipType::Video;
    clip.name = QStringLiteral("Shot");
    clip.path = QStringLiteral("/tmp/does-not-need-to-exist.mp4");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(4.0);

    drift::Track track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    track.clips.append(clip);
    state.project()->tracks().clear();
    state.project()->tracks().append(track);

    state.selectClip(0, 0);
    state.setClipKeyframe(0, 0, QStringLiteral("opacity"), 0.0, 1.0);
    state.setClipKeyframe(0, 0, QStringLiteral("opacity"), 4.0, 0.0);
    state.setClipPropertyKeyframesEnabled(0, 0, QStringLiteral("opacity"), false);
    QVERIFY(!state.clipPropertyKeyframesEnabled(0, 0, QStringLiteral("opacity")));

    state.speedCurve()->begin(0, 0);
    QVERIFY2(state.speedCurve()->active(), qPrintable(state.lastMessage()));
    state.speedCurve()->setPoints({drift::SpeedPoint{.pos = 0.0, .speed = 0.5}, drift::SpeedPoint{.pos = 1.0, .speed = 0.5}});
    state.speedCurve()->apply();

    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    state.selectClip(0, 0);
    QVERIFY(!state.clipPropertyKeyframesEnabled(0, 0, QStringLiteral("opacity")));
}

// The headline behaviour: a copied stack lands on top of what the target already has, and its
// animation is stretched to the target's length rather than sliding against the picture.
void EditorStateTest::effectStackCopyPasteAppendsAndRescales()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.setClipKeyframe(0, 0, QStringLiteral("fx.0.contrast"), 0.0, 1.0);
    state.setClipKeyframe(0, 0, QStringLiteral("fx.0.contrast"), 2.0, 2.0);
    QCOMPARE(keyTimes(videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 0)).at(0),
                      QStringLiteral("contrast")).size(), 2);

    state.copyClipEffectsToClipboard(0, 0);
    QVERIFY(state.clipboardHasEffects());

    state.selectClip(0, 1);
    state.addEffect(0, 1, QStringLiteral("adjust.brightness"));
    state.pasteEffectsFromClipboard(0, 1);

    const QList<drift::Effect> target =
        videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 1));
    QCOMPARE(target.size(), 2);
    // Appended, not prepended and not replacing.
    QCOMPARE(target.at(0).catalogId, QStringLiteral("adjust.brightness"));
    QCOMPARE(target.at(1).catalogId, QStringLiteral("adjust.contrast"));
    // 2s of source stretched over a 4s clip.
    QCOMPARE(keyTimes(target.at(1), QStringLiteral("contrast")),
             (QList<drift::TimeUs>{0, drift::secondsToUs(4.0)}));
    // The clip it was copied from is untouched.
    QCOMPARE(videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 0)).size(), 1);

    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 1)).size(), 1);
}

// Chroma key's backdrop is picked with a swatch in the Effects card. The swatch shows only for
// params effectToView flags as a hue, and it writes degrees through the same fx.<n>.<key> path as
// the slider — so the flag has to land on u_keyHue and nowhere else.
void EditorStateTest::chromaKeyHueIsFlaggedForTheColourSwatch()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("key.chroma"));
    const QList<EffectView> effects = state.selectedClipEffects();
    QCOMPARE(effects.size(), 1);
    const QList<EffectParamRow> params = effects.first().params;
    QVERIFY(!params.isEmpty());
    for (const EffectParamRow &param : params)
        QCOMPARE(param.hue, param.key == QStringLiteral("u_keyHue"));

    // Picking blue in the swatch lands as 240 degrees on the effect — as a plain value, not a key.
    // The swatch writes like the slider's drag; setClipKeyframe would force a key at the playhead
    // and a second pick elsewhere would animate the key colour.
    const auto pick = [&state](double atSeconds, double hue) {
        state.beginPreviewDrag(QStringLiteral("Edit Key Colour"));
        state.previewSetClipKeyframe(0, 0, QStringLiteral("fx.0.u_keyHue"), atSeconds, hue);
        state.commitPreviewDrag();
    };
    pick(1.0, 240.0);
    pick(3.0, 200.0);
    QList<drift::Effect> stack = videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 0));
    QCOMPARE(stack.size(), 1);
    QCOMPARE(stack.first().parameters.value(QStringLiteral("u_keyHue")).toDouble(), 200.0);
    QVERIFY(stack.first().paramKeyframes.value(QStringLiteral("u_keyHue")).isEmpty());

    // Each pick is one undo step.
    state.undo();
    stack = videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 0));
    QCOMPARE(stack.first().parameters.value(QStringLiteral("u_keyHue")).toDouble(), 240.0);

    // Black has no hue (#605): the swatch switches to a brightness key and sets its level in
    // the same drag, so the switch is one undo step and leaves the hue alone.
    state.beginPreviewDrag(QStringLiteral("Edit Key Colour"));
    state.previewSetClipKeyframe(0, 0, QStringLiteral("fx.0.u_keyMode"), 1.0, 1.0);
    state.previewSetClipKeyframe(0, 0, QStringLiteral("fx.0.u_keyLuma"), 1.0, 0.0);
    state.commitPreviewDrag();
    stack = videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 0));
    QCOMPARE(stack.first().parameters.value(QStringLiteral("u_keyMode")).toDouble(), 1.0);
    QCOMPARE(stack.first().parameters.value(QStringLiteral("u_keyLuma")).toDouble(), 0.0);
    QCOMPARE(stack.first().parameters.value(QStringLiteral("u_keyHue")).toDouble(), 240.0);
    state.undo();
    stack = videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 0));
    QCOMPARE(stack.first().parameters.value(QStringLiteral("u_keyMode")).toDouble(), 0.0);

    // Ordinary float params stay unflagged.
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    const EffectView contrast = state.selectedClipEffects().last();
    for (const EffectParamRow &param : contrast.params)
        QVERIFY(!param.hue);
}

// The executable form of "appending never shifts an existing effect index": keyframe-graph
// properties are addressed "fx.<n>.<key>", so a paste that prepended or replaced would silently
// repoint every one of them.
void EditorStateTest::pastedEffectsKeepTheKeyframeGraphSelection()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.copyClipEffectsToClipboard(0, 0);

    state.selectClip(0, 1);
    state.addEffect(0, 1, QStringLiteral("adjust.brightness"));
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("fx.0.brightness"));
    const QStringList before = state.keyframeGraphHiddenProperties();
    QVERIFY(before.contains(QStringLiteral("fx.0.brightness")));

    state.pasteEffectsFromClipboard(0, 1);
    QCOMPARE(state.keyframeGraphHiddenProperties(), before);
}

void EditorStateTest::copiedSingleEffectRoutesToTheRightList()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.addAudioEffect(0, 0, QStringLiteral("space.autopan"));
    QCOMPARE(audioEffectsOf(*state.project(), mediaClip(*state.project(), 0, 0)).size(), 1);

    // One video effect: video side only.
    state.copyEffectToClipboard(0, 0, 0);
    state.pasteEffectsFromClipboard(0, 1);
    QCOMPARE(videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 1)).size(), 1);
    QCOMPARE(audioEffectsOf(*state.project(), mediaClip(*state.project(), 0, 1)).size(), 0);

    // One audio effect: audio side only.
    state.copyAudioEffectToClipboard(0, 0, 0);
    state.pasteEffectsFromClipboard(0, 1);
    QCOMPARE(videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 1)).size(), 1);
    QCOMPARE(audioEffectsOf(*state.project(), mediaClip(*state.project(), 0, 1)).size(), 1);
    QCOMPARE(audioEffectsOf(*state.project(), mediaClip(*state.project(), 0, 1)).at(0).catalogId,
             QStringLiteral("space.autopan"));
}

// "afx.<i>.<key>" reaches the audio stack on the linked adjustment through the same keyframe
// invokables the video inspector uses, and the inspector map reports the track back.
void EditorStateTest::audioEffectParamsKeyframeThroughTheGenericApi()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    state.addAudioEffect(0, 0, QStringLiteral("space.autopan"));
    const int track = mediaTrackIndex(*state.project(), 0);
    state.selectClip(track, 0);
    const QString prop = QStringLiteral("afx.0.rate");
    state.setClipKeyframe(track, 0, prop, 0.0, 0.5);
    state.setClipKeyframe(track, 0, prop, 2.0, 4.0);

    const drift::Effect effect = audioEffectsOf(*state.project(), mediaClip(*state.project(), 0, 0)).at(0);
    QCOMPARE(effect.paramKeyframes.value(QStringLiteral("rate")).keyframes().size(), 2);
    const double mid = state.propertyValueAt(track, 0, prop, 1.0, 0.0);
    QVERIFY2(mid > 0.5 && mid < 4.0, qPrintable(QString::number(mid)));
    QVERIFY(state.clipAnimatedProperties(track, 0).contains(prop));

    const EffectView first = state.selectedClipAudioEffects().value(0);
    bool found = false;
    for (const EffectParamRow &param : first.params) {
        if (param.key != QLatin1String("rate"))
            continue;
        found = true;
        QCOMPARE(param.prop, prop);
        QCOMPARE(param.keyframes.points.size(), 2);
    }
    QVERIFY(found);
}

// Audio effects run in the mixer and the audio inspector is hidden for clips with no audio, so
// pasting them onto a title would leave them invisible and inert.
void EditorStateTest::pastedAudioEffectsAreDroppedOnClipsWithNoAudio()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.addAudioEffect(0, 0, QStringLiteral("space.autopan"));
    state.copyClipEffectsToClipboard(0, 0);

    state.addTextClip(QStringLiteral("Title"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    QCOMPARE(state.project()->tracks().at(track).clips.at(clip).type, drift::ClipType::Text);

    state.pasteEffectsFromClipboard(track, clip);
    const drift::Clip &pasteTarget = state.project()->tracks().at(track).clips.at(clip);
    QCOMPARE(videoEffectsOf(*state.project(), pasteTarget).size(), 1);
    QVERIFY(audioEffectsOf(*state.project(), pasteTarget).isEmpty());
}

// An effect from an addon the user has not installed is kept, exactly as project load keeps it, so
// the stack survives the round-trip and starts working once the pack is installed.
void EditorStateTest::pastedUnknownEffectIsKeptAndReported()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    drift::EffectStackPreset stack;
    stack.sourceDurationUs = drift::secondsToUs(2.0);
    drift::Effect known;
    known.catalogId = QStringLiteral("adjust.contrast");
    stack.effects.append(known);
    drift::Effect unknown;
    unknown.catalogId = QStringLiteral("nope.not_installed");
    stack.effects.append(unknown);

    QGuiApplication::clipboard()->setText(QString::fromUtf8(
        QJsonDocument(drift::effectStackToJson(stack)).toJson(QJsonDocument::Compact)));

    state.selectClip(0, 1);
    state.pasteEffectsFromClipboard(0, 1);

    const QList<drift::Effect> target =
        videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 1));
    QCOMPARE(target.size(), 2);
    QCOMPARE(target.at(1).catalogId, QStringLiteral("nope.not_installed"));
    // finishEdit() clears lastMessage, so the warning has to survive being emitted after it.
    QVERIFY(state.lastMessage().contains(QStringLiteral("nope.not_installed")));
}

// The toast's Copy button (#574).
void EditorStateTest::copyTextPutsTextOnClipboard()
{
    AssetLibrary library;
    AppController state(&library);
    const QString message = QStringLiteral("Export failed: /tmp/a b/clip.mp4");
    QGuiApplication::clipboard()->setText(QStringLiteral("before"));
    state.copyText(message);
    QCOMPARE(QGuiApplication::clipboard()->text(), message);
    state.copyText(QString());
    QCOMPARE(QGuiApplication::clipboard()->text(), message);
}

void EditorStateTest::clipboardHasEffectsIgnoresOrdinaryText()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    QGuiApplication::clipboard()->setText(QStringLiteral("just some prose about \"drift\" wood"));
    QVERIFY(!state.clipboardHasEffects());

    state.selectClip(0, 1);
    state.pasteEffectsFromClipboard(0, 1);
    QVERIFY(videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 1)).isEmpty());

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.copyClipEffectsToClipboard(0, 0);
    QVERIFY(state.clipboardHasEffects());
}

void EditorStateTest::savedEffectPresetAppliesToAnotherClip()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestEffectPresetApply"));
    QFile::remove(drift::EffectStackStore::storePath());
    drift::EffectStackStore::instance().reload();

    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.setClipKeyframe(0, 0, QStringLiteral("fx.0.contrast"), 0.0, 1.0);
    state.setClipKeyframe(0, 0, QStringLiteral("fx.0.contrast"), 2.0, 2.0);

    const QString id = state.saveClipEffectsAsPreset(0, 0, QStringLiteral("Grade"));
    QVERIFY(!id.isEmpty());
    QCOMPARE(state.userEffectPresets().size(), 1);

    state.selectClip(0, 1);
    state.addEffect(0, 1, QStringLiteral("adjust.brightness"));
    state.applyEffectPreset(0, 1, id);

    const QList<drift::Effect> target =
        videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 1));
    QCOMPARE(target.size(), 2);
    QCOMPARE(target.at(0).catalogId, QStringLiteral("adjust.brightness"));
    QCOMPARE(keyTimes(target.at(1), QStringLiteral("contrast")),
             (QList<drift::TimeUs>{0, drift::secondsToUs(4.0)}));

    QVERIFY(state.deleteUserEffectPreset(id));
    QFile::remove(drift::EffectStackStore::storePath());
    drift::EffectStackStore::instance().reload();
    QCoreApplication::setOrganizationName(org);
    QCoreApplication::setApplicationName(app);
    QStandardPaths::setTestModeEnabled(false);
}

void EditorStateTest::multiTrackAudioSelectionAndExtraction()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a multi-track test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString multiTrack = dir.filePath(QStringLiteral("obs_multitrack.mkv"));
    QProcess make;
    make.start(ffmpeg,
               {QStringLiteral("-y"),
                QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("color=c=blue:s=64x32:r=25:d=2"),
                QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("sine=frequency=440:d=2"),
                QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("sine=frequency=880:d=2"),
                QStringLiteral("-map"), QStringLiteral("0:v"),
                QStringLiteral("-map"), QStringLiteral("1:a"),
                QStringLiteral("-map"), QStringLiteral("2:a"),
                QStringLiteral("-metadata:s:a:0"), QStringLiteral("title=Desktop"),
                QStringLiteral("-metadata:s:a:1"), QStringLiteral("title=Mic"),
                QStringLiteral("-c:v"), QStringLiteral("libx264"),
                QStringLiteral("-c:a"), QStringLiteral("aac"),
                multiTrack});
    QVERIFY(make.waitForFinished(30000));
    QCOMPARE(make.exitCode(), 0);

    AssetLibrary library;
    AppController state(&library);

    drift::Clip clip;
    clip.id = QStringLiteral("clip-obs");
    clip.type = drift::ClipType::Video;
    clip.name = QStringLiteral("OBS Recording");
    clip.path = multiTrack;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcIn = 0;
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks()[0].clips.append(clip);
    state.selectClip(0, 0);

    // Check clip audio streams
    const QList<AudioStreamView> streams = state.clipAudioStreams(0, 0);
    QCOMPARE(streams.size(), 2);
    QCOMPARE(streams[0].title, QStringLiteral("Desktop"));
    QCOMPARE(streams[1].title, QStringLiteral("Mic"));
    QCOMPARE(state.clipAudioStreamCount(0, 0), 2);

    // Initial audioStreamIndex should be 0
    QCOMPARE(state.clipAt(0, 0).audioStreamIndex, 0);

    // Select second audio stream
    state.setClipAudioStreamIndex(0, 0, 1);
    QCOMPARE(state.clipAt(0, 0).audioStreamIndex, 1);

    // Undo should restore audioStreamIndex to 0
    state.undo();
    QCOMPARE(state.clipAt(0, 0).audioStreamIndex, 0);

    state.redo();
    QCOMPARE(state.clipAt(0, 0).audioStreamIndex, 1);

    // Extract all audio tracks
    state.separateAllAudioTracks(0, 0);
    // Video clip should now have suppressEmbeddedAudio = true
    const drift::Clip &videoClip = state.project()->tracks().at(0).clips.at(0);
    QVERIFY(videoClip.suppressEmbeddedAudio);
    QVERIFY(!videoClip.linkId.isEmpty());

    // Should have created audio tracks with companion clips
    bool hasAudioTrack1 = false;
    bool hasAudioTrack2 = false;
    for (const drift::Track &track : state.project()->tracks()) {
        if (track.type != drift::TrackType::Audio)
            continue;
        for (const drift::Clip &audioClip : track.clips) {
            if (audioClip.sourceVideoClipId == videoClip.id && audioClip.linkId == videoClip.linkId) {
                if (audioClip.audioStreamIndex == 0)
                    hasAudioTrack1 = true;
                else if (audioClip.audioStreamIndex == 1)
                    hasAudioTrack2 = true;
            }
        }
    }
    QVERIFY(hasAudioTrack1);
    QVERIFY(hasAudioTrack2);
}

// Pan is a plain scalar rather than a keyframe track, so it has its own save/load and undo
// path; showChannelWaveforms is view-only and takes no undo entry at all, which is the same
// split showWaveform already has.
void EditorStateTest::panAndChannelWaveformsPersistAndUndo()
{
    AssetLibrary library;
    AppController state(&library);

    drift::Clip clip;
    clip.id = QStringLiteral("clip-pan");
    clip.type = drift::ClipType::Audio;
    clip.path = QStringLiteral("/nonexistent/tone.wav");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcIn = 0;
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks()[0].clips.append(clip);
    state.selectClip(0, 0);

    QCOMPARE(state.clipAt(0, 0).pan, 0.0);

    state.setClipPan(0, 0, -0.6);
    QCOMPARE(state.clipAt(0, 0).pan, -0.6);

    // Out of range is clamped rather than rejected, the way McpController::setClipVolume clamps.
    state.setClipPan(0, 0, -4.0);
    QCOMPARE(state.clipAt(0, 0).pan, -1.0);

    state.undo();
    QCOMPARE(state.clipAt(0, 0).pan, -0.6);
    state.undo();
    QCOMPARE(state.clipAt(0, 0).pan, 0.0);
    state.redo();
    QCOMPARE(state.clipAt(0, 0).pan, -0.6);

    // View-only: no undo entry, so undoing after it must not switch it back off.
    QVERIFY(!state.trackShowChannelWaveforms(0));
    state.setTrackShowChannelWaveforms(0, true);
    QVERIFY(state.trackShowChannelWaveforms(0));

    const auto loadedParsed = drift::Project::fromJson(state.project()->toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks().size(), 1);
    QVERIFY(loaded.tracks().at(0).showChannelWaveforms);
    QCOMPARE(loaded.tracks().at(0).clips.at(0).pan, -0.6);
}

// Every one of these edit paths binds a `Clip &` or `Track &` before snapshotting the project
// for undo. Project's tracks deep-detach on copy so that the snapshot cannot alias the live
// project — without that, the write through the already-bound reference goes into the snapshot
// too, the "before" state becomes the "after" state, and undo restores the value just set.
// This asserts the whole class at once, since a regression would be silent and reach every one
// of them at the same time.
void EditorStateTest::undoRevertsClipPropertyEdits()
{
    const auto fresh = [](AppController &state, drift::ClipType type) {
        drift::Clip clip;
        clip.id = QStringLiteral("c1");
        clip.type = type;
        clip.path = QStringLiteral("/nonexistent/v.mp4");
        clip.name = QStringLiteral("orig");
        clip.timelineStart = 0;
        clip.timelineDuration = drift::secondsToUs(4.0);
        clip.srcIn = 0;
        clip.srcOut = clip.timelineDuration;
        state.project()->tracks().clear();
        state.project()->tracks().append(drift::Track{
            .id = {}, .type = type == drift::ClipType::Audio ? drift::TrackType::Audio
                                                   : drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
        state.project()->tracks()[0].clips.append(clip);
        state.selectClip(0, 0);
    };
    const auto clip0 = [](AppController &s) { return s.project()->tracks().at(0).clips.at(0); };

    {
        AssetLibrary l; AppController s(&l); fresh(s, drift::ClipType::Video);
        s.setClipSpeed(0, 0, 2.0);
        QCOMPARE(clip0(s).speed, 2.0);
        s.undo();
        QCOMPARE(clip0(s).speed, 1.0);
    }
    {
        AssetLibrary l; AppController s(&l); fresh(s, drift::ClipType::Image);
        QVERIFY(!s.setClipSpeed(0, 0, 2.0));
        QCOMPARE(clip0(s).speed, 1.0);
    }
    {
        AssetLibrary l; AppController s(&l); fresh(s, drift::ClipType::Audio);
        s.setClipFade(0, 0, 1.0, 0.5);
        QCOMPARE(clip0(s).fadeInUs, drift::secondsToUs(1.0));
        s.undo();
        QCOMPARE(clip0(s).fadeInUs, 0);
    }
    {
        AssetLibrary l; AppController s(&l); fresh(s, drift::ClipType::Video);
        s.setClipBlendMode(0, 0, QStringLiteral("multiply"));
        QCOMPARE(clip0(s).blendMode, drift::BlendMode::Multiply);
        s.undo();
        QCOMPARE(clip0(s).blendMode, drift::BlendMode::Normal);
    }
    {
        AssetLibrary l; AppController s(&l); fresh(s, drift::ClipType::Video);
        s.setClipStart(0, 0, 3.0);
        QCOMPARE(clip0(s).timelineStart, drift::secondsToUs(3.0));
        s.undo();
        QCOMPARE(clip0(s).timelineStart, 0);
    }
    {
        AssetLibrary l; AppController s(&l); fresh(s, drift::ClipType::Video);
        s.setClipFlip(0, 0, true, false);
        QVERIFY(clip0(s).flipH);
        s.undo();
        QVERIFY(!clip0(s).flipH);
    }
    {
        AssetLibrary l; AppController s(&l); fresh(s, drift::ClipType::Video);
        s.setClipReverse(0, 0, true);
        QVERIFY(clip0(s).reverse);
        s.undo();
        QVERIFY(!clip0(s).reverse);
    }
    {
        AssetLibrary l; AppController s(&l); fresh(s, drift::ClipType::Video);
        s.setClipTrim(0, 0, 1.0, 3.0);
        QCOMPARE(clip0(s).timelineDuration, drift::secondsToUs(2.0));
        s.undo();
        QCOMPARE(clip0(s).timelineDuration, drift::secondsToUs(4.0));
    }
    {
        AssetLibrary l; AppController s(&l); fresh(s, drift::ClipType::Video);
        s.stabilize()->setMode(0, 0, QStringLiteral("keyframes"));
        QCOMPARE(clip0(s).stabilizeMode, drift::StabilizeMode::Keyframes);
        s.undo();
        QCOMPARE(clip0(s).stabilizeMode, drift::StabilizeMode::Bake);
    }
}

// Audio effects live on an adjustment pinned to the clip, sitting on a lane of the clip's own
// track, and a lane's effects reach the mix through that track's clips. Separating audio sets
// suppressEmbeddedAudio, so the video clip stops contributing audio entirely — the adjustment
// has to move to the new audio track's lane or it silently applies to nothing. The speed curve
// has to come across for the same "still describes the same audio" reason.
void EditorStateTest::separateAudioCarriesAudioEffectsAndSpeedCurve()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("av.mkv"));
    QProcess make;
    make.start(ffmpeg, {QStringLiteral("-y"),
                        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                        QStringLiteral("color=c=blue:s=64x32:r=25:d=2"),
                        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                        QStringLiteral("sine=frequency=440:d=2"),
                        QStringLiteral("-c:v"), QStringLiteral("libx264"),
                        QStringLiteral("-c:a"), QStringLiteral("aac"), path});
    QVERIFY(make.waitForFinished(30000));
    QCOMPARE(make.exitCode(), 0);

    AssetLibrary library;
    AppController state(&library);

    drift::Clip clip;
    clip.id = QStringLiteral("clip-av");
    clip.type = drift::ClipType::Video;
    clip.name = QStringLiteral("AV");
    clip.path = path;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcIn = 0;
    clip.srcOut = clip.timelineDuration;
    clip.speedCurve = drift::SpeedCurve::flat(0.5);
    clip.syncDurationFromSpeedCurve();
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks()[0].clips.append(clip);
    state.selectClip(0, 0);

    // Lands on an audio-kind adjustment pinned to the clip, on a lane of the video track.
    const QList<AudioEffectItem> catalog = state.audioEffectCatalog();
    QVERIFY(!catalog.isEmpty());
    const QString effectId = catalog.first().id;
    QVERIFY(!effectId.isEmpty());
    state.addAudioEffect(0, 0, effectId);

    const auto audioEffectAdjustments = [](const drift::Project &p) {
        QList<QPair<QString, QString>> found; // parentTrackId, linkedClipId
        for (const drift::Track &t : p.tracks()) {
            if (!t.isAdjustmentLane())
                continue;
            for (const drift::Clip &c : t.clips) {
                if (c.adjustmentKind == drift::AdjustmentKind::AudioEffects
                    && !c.audioEffects.isEmpty())
                    found.append({t.parentTrackId, c.linkedClipId});
            }
        }
        return found;
    };

    QCOMPARE(audioEffectAdjustments(*state.project()).size(), 1);

    int videoTrack = -1;
    for (int t = 0; t < state.project()->tracks().size(); ++t) {
        if (state.project()->tracks().at(t).type == drift::TrackType::Video)
            videoTrack = t;
    }
    QVERIFY(videoTrack >= 0);
    state.selectClip(videoTrack, 0);
    state.separateAudioFromSelection();

    // The companion exists and mirrors the whole retiming, curve included.
    const drift::Clip *companion = nullptr;
    QString audioTrackId;
    for (const drift::Track &t : state.project()->tracks()) {
        if (t.type != drift::TrackType::Audio)
            continue;
        for (const drift::Clip &c : t.clips) {
            if (c.type == drift::ClipType::Audio) {
                companion = &c;
                audioTrackId = t.id;
            }
        }
    }
    QVERIFY(companion != nullptr);
    QVERIFY(!companion->speedCurve.isEmpty());
    QCOMPARE(companion->timelineDuration, clip.timelineDuration);

    // Exactly one audio-effect adjustment, now hanging off the audio track and pinned to the
    // companion — not left behind on the video track's lane.
    const auto after = audioEffectAdjustments(*state.project());
    QCOMPARE(after.size(), 1);
    QVERIFY(!audioTrackId.isEmpty());
    QCOMPARE(after.first().first, audioTrackId);
    QCOMPARE(after.first().second, companion->id);
}

// The timeline's keyframe lane is populated from clipAnimatedProperties, and only opens when
// that list is non-empty. Volume has to appear there for an audio clip or the lane stays shut on
// the Audio tab no matter what the visibility gate allows.
void EditorStateTest::volumeIsAnAnimatedPropertyOnAudioClips()
{
    AssetLibrary library;
    AppController state(&library);

    drift::Clip clip;
    clip.id = QStringLiteral("clip-vol");
    clip.type = drift::ClipType::Audio;
    clip.path = QStringLiteral("/nonexistent/tone.wav");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcIn = 0;
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks()[0].clips.append(clip);
    state.selectClip(0, 0);

    // Unkeyed, and a lone key at the origin, both read as "not animated" — that is the base
    // value, not a curve, and it is the same rule every other property follows.
    QVERIFY(!state.clipAnimatedProperties(0, 0).contains(QStringLiteral("volume")));
    state.setClipKeyframe(0, 0, QStringLiteral("volume"), 0.0, 1.0);
    QVERIFY(!state.clipAnimatedProperties(0, 0).contains(QStringLiteral("volume")));

    // A second key is a real ramp, so the lane has something to draw.
    state.setClipKeyframe(0, 0, QStringLiteral("volume"), 2.0, 0.25);
    QVERIFY(state.clipAnimatedProperties(0, 0).contains(QStringLiteral("volume")));

    const QList<drift::KeyframePointView> points = state.clipKeyframes(0, 0, QStringLiteral("volume"));
    QCOMPARE(points.size(), 2);
    QCOMPARE(state.propertyValueAt(0, 0, QStringLiteral("volume"), 0.0, 1.0), 1.0);
    QCOMPARE(state.propertyValueAt(0, 0, QStringLiteral("volume"), 2.0, 1.0), 0.25);
}

// The track header's per-channel toggle is bound to trackMaxChannelCount, and bindings in the
// header re-evaluate on tracksChanged. Peak decoding reports through waveformRangeReady instead,
// so anything sourcing the channel count from the decode cache is unavailable at the moment the
// header is first built and only appears after some unrelated edit — which is exactly what a
// mute/unmute is. The count therefore has to come from the container metadata, available with no
// decode at all.
void EditorStateTest::channelCountIsKnownBeforeAnythingDecodes()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a multi-channel test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("surround.wav"));
    QProcess make;
    make.start(ffmpeg, {QStringLiteral("-y"),
                        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                        QStringLiteral("sine=frequency=440:sample_rate=48000:duration=1"),
                        QStringLiteral("-af"), QStringLiteral("pan=6c|c0=c0|c1=c0|c2=c0"
                                                              "|c3=c0|c4=c0|c5=c0"),
                        QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"), path});
    QVERIFY(make.waitForFinished(30000));
    QCOMPARE(make.exitCode(), 0);

    AssetLibrary library;
    AppController state(&library);

    drift::Clip clip;
    clip.id = QStringLiteral("clip-surround");
    clip.type = drift::ClipType::Audio;
    clip.path = path;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.srcIn = 0;
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks()[0].clips.append(clip);

    // No peaks have been requested, so nothing has decoded — the toggle's condition must hold
    // anyway. waveformChannelCount is the decode-backed one and is expected to be 0 here.
    QCOMPARE(state.waveformChannelCount(path, 0), 0);
    QCOMPARE(state.trackMaxChannelCount(0), 6);

    // Mono and missing sources give it nothing to split, so the toggle stays hidden.
    state.project()->tracks()[0].clips[0].path = QStringLiteral("/nonexistent/none.wav");
    QCOMPARE(state.trackMaxChannelCount(0), 0);
}

void EditorStateTest::adjustmentLayerCreationAndCompositing()
{
    AssetLibrary library;
    AppController state(&library);

    // Initial state: 1 default video track with 0 clips
    QCOMPARE(state.project()->tracks().size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 0);

    // Add an adjustment clip at 0 with duration 5.0 seconds
    state.addAdjustmentClip(0.0, 5.0);

    // An adjustment is no longer a clip squatting on a video track: it gets a track of its own,
    // prepended so it composites over everything below it.
    QCOMPARE(state.project()->tracks().size(), 2);
    const drift::Track &track = state.project()->tracks().at(0);
    QCOMPARE(track.type, drift::TrackType::Adjustment);
    QCOMPARE(track.adjustmentScope, drift::AdjustmentScope::AllBelow);
    QVERIFY(!track.isAdjustmentLane());
    QCOMPARE(track.clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(1).type, drift::TrackType::Video);

    const drift::Clip &adjClip = track.clips.at(0);
    QCOMPARE(adjClip.type, drift::ClipType::Adjustment);
    QCOMPARE(adjClip.adjustmentKind, drift::AdjustmentKind::VideoEffects);
    QVERIFY(adjClip.linkedClipId.isEmpty());
    QCOMPARE(adjClip.timelineStart, 0);
    QCOMPARE(adjClip.timelineDuration, drift::secondsToUs(5.0));

    // Exposed to QML as "adjustment"
    const ClipView clipMap = state.clipAt(0, 0);
    QCOMPARE(clipMap.kind, QStringLiteral("adjustment"));
    QCOMPARE(clipMap.duration, 5.0);

    // Selection should be on the new clip
    QCOMPARE(state.selectedTrack(), 0);
    QCOMPARE(state.selectedClip(), 0);

    // An adjustment hosts its own stack, so an effect added to it lands on the clip itself
    // rather than being hoisted onto a lane.
    state.addEffect(0, 0, QStringLiteral("builtin.effects.gaussian_blur"));
    const drift::Clip &withEffect = state.project()->tracks().at(0).clips.at(0);
    QCOMPARE(withEffect.effects.size(), 1);
    QCOMPARE(withEffect.effects.at(0).catalogId, QStringLiteral("builtin.effects.gaussian_blur"));

    // The timeline labels an adjustment with the effects it carries and tints it by kind, so
    // both have to reach QML: a display label per effect, and the kind on the clip.
    const ClipView withEffectMap = state.clipAt(0, 0);
    QCOMPARE(withEffectMap.adjustmentKind,
             QStringLiteral("videoEffects"));
    QCOMPARE(withEffectMap.effects.size(), 1);
    QVERIFY(!withEffectMap.effects.at(0).label.isEmpty());

    // Test addAdjustmentClipWithEffect
    state.addAdjustmentClipWithEffect(QStringLiteral("builtin.effects.gaussian_blur"), -1, 6.0, 3.0);
    // Reuses the existing adjustment track (starts at 6.0, no overlap with 0..5.0)
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    const drift::Clip &secondAdj = state.project()->tracks().at(0).clips.at(1);
    QCOMPARE(secondAdj.type, drift::ClipType::Adjustment);
    QCOMPARE(secondAdj.effects.size(), 1);
    QCOMPARE(secondAdj.timelineDuration, drift::secondsToUs(3.0));

    // Test project JSON serialization roundtrip for Adjustment tracks and clips
    const QJsonObject json = state.project()->toJson();
    const auto reloadedParsed = drift::Project::fromJson(json);
    QVERIFY2(reloadedParsed.has_value(), reloadedParsed ? "" : qPrintable(reloadedParsed.error()));
    drift::Project reloaded = *reloadedParsed;
    QCOMPARE(reloaded.tracks().size(), 2);
    QCOMPARE(reloaded.tracks().at(0).type, drift::TrackType::Adjustment);
    QCOMPARE(reloaded.tracks().at(0).id, state.project()->tracks().at(0).id);
    QCOMPARE(reloaded.tracks().at(0).clips.size(), 2);
    QCOMPARE(reloaded.tracks().at(0).clips.at(0).type, drift::ClipType::Adjustment);
    QCOMPARE(reloaded.tracks().at(0).clips.at(0).effects.size(), 1);

    // Test Undo/Redo
    state.undo(); // undo second adjustment clip
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    state.redo();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);

    // A standalone adjustment still emits its own canvas-snapshot item.
    FrameCompositor compositor;
    compositor.setProject(state.project());
    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(2.0), {}, &scene));
    QVERIFY(scene.items.size() > 0);
    bool foundAdjustment = false;
    for (const GpuItem &item : scene.items) {
        if (item.isAdjustment) {
            foundAdjustment = true;
            QCOMPARE(item.layer.effects.size(), 1);
            QCOMPARE(item.layer.effects.at(0).catalogId, QStringLiteral("builtin.effects.gaussian_blur"));
        }
    }
    QVERIFY(foundAdjustment);

    // Test trimming adjustment layer length (right edge): extend from 3.0s to 10.0s
    state.trimClipRight(0, 1, 16.0); // starts at 6.0, end dragged to 16.0 => duration 10.0s
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineDuration, drift::secondsToUs(10.0));

    // Test trimming adjustment layer left edge: trim start from 6.0s to 8.0s => duration 8.0s
    state.trimClipLeft(0, 1, 8.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(8.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineDuration, drift::secondsToUs(8.0));

    // Test setClipDuration on adjustment layer
    state.setClipDuration(0, 1, 25.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineDuration, drift::secondsToUs(25.0));

    // Test splitting adjustment layer at 15.0s (offset 7.0s into clip)
    state.splitClipAt(0, 1, 15.0);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 3);
    const drift::Clip &head = state.project()->tracks().at(0).clips.at(1);
    const drift::Clip &tail = state.project()->tracks().at(0).clips.at(2);
    QCOMPARE(head.type, drift::ClipType::Adjustment);
    QCOMPARE(tail.type, drift::ClipType::Adjustment);
    QCOMPARE(head.timelineStart, drift::secondsToUs(8.0));
    QCOMPARE(head.timelineDuration, drift::secondsToUs(7.0));
    QCOMPARE(tail.timelineStart, drift::secondsToUs(15.0));
    QCOMPARE(tail.timelineDuration, drift::secondsToUs(18.0));
    QCOMPARE(head.effects.size(), 1);
    QCOMPARE(tail.effects.size(), 1);
}

// Adding an effect to a media clip no longer writes it onto the clip: it creates a nested lane on
// that clip's track holding an adjustment pinned to it. The clip still reports the stack as its
// own, so the inspector and the MCP tools see no difference.
// The stack lives on an adjustment pinned by linkedClipId, and split only ever handled the linkId
// that pairs audio with video — so the tail of a split came back ungraded and the grade had to be
// rebuilt by hand. The existing split test above covers a *standalone* adjustment clip, which was
// never broken; this is the linked case.
// "The next clip" means the one starting nearest the cut. Eligibility accepts anything starting
// between this clip's own start and just past its end, so with overlap on a clip that covers almost
// all of it also qualifies — and picking the earliest of them bound the transition to that one.
void EditorStateTest::transitionPartnerIsTheNearestClipNotTheEarliest()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    const auto addClip = [&](const QString &id, double start, double duration) {
        drift::Clip clip;
        clip.id = id;
        clip.type = drift::ClipType::Video;
        clip.timelineStart = drift::secondsToUs(start);
        clip.timelineDuration = drift::secondsToUs(duration);
        clip.srcIn = 0;
        clip.srcOut = clip.timelineDuration;
        state.project()->tracks()[0].clips.append(clip);
    };
    // A runs 0-10. B sits almost entirely on top of it, C abuts its end — C is the neighbour.
    addClip(QStringLiteral("a"), 0.0, 10.0);
    addClip(QStringLiteral("b"), 1.0, 10.0);
    addClip(QStringLiteral("c"), 9.5, 5.0);
    state.project()->ensureTrackIds();

    state.addTransition(0, 0, QStringLiteral("crossfade"), 1.0);

    QCOMPARE(state.project()->tracks().at(0).transitions.size(), 1);
    const drift::Transition &transition = state.project()->tracks().at(0).transitions.first();
    QCOMPARE(transition.fromClipId, QStringLiteral("a"));
    QCOMPARE(transition.toClipId, QStringLiteral("c"));
}

// The host and its adjustment selected together (select all, then delete with effects): the
// adjustment is still removed as a pinned one, so with ripple on it doesn't shift its lane, and
// the lane it leaves empty is dropped rather than left as a dead row.
void EditorStateTest::deletingWithEffectsAlsoHandlesASelectedAdjustment()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.project()->ensureTrackIds();

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.selectClip(0, 1);
    state.addEffect(0, 1, QStringLiteral("adjust.contrast"));
    QCOMPARE(state.project()->tracks().size(), 2);

    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("positionX"));
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("fx.0.contrast"));
    QCOMPARE(state.keyframeGraphHiddenProperties().size(), 2);

    state.setRippleEnabled(true);
    state.selectAllClips();
    state.deleteSelectedClipWithEffects();

    QCOMPARE(state.project()->tracks().size(), 1);
    QVERIFY(state.project()->tracks().at(0).clips.isEmpty());
    // Hidden graph entries address effects by stack index; the deleted stacks take theirs along.
    QCOMPARE(state.keyframeGraphHiddenProperties(), QStringList{QStringLiteral("positionX")});
}

// With ripple on, the host's track closes up, but a selected pinned adjustment is not a free clip:
// removing it must not ripple its lane, which would drag a later unlinked adjustment out from
// over the footage it was placed on.
void EditorStateTest::deletingWithEffectsDoesNotRippleTheLane()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project()); // clip-0 at 0-2s, clip-1 at 2-6s
    state.project()->ensureTrackIds();

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.selectClip(0, 1);
    state.addEffect(0, 1, QStringLiteral("adjust.contrast"));
    QCOMPARE(state.project()->tracks().size(), 2);

    const auto laneIndexOf = [&](const QString &linkedId) {
        const QList<drift::Clip> &clips = state.project()->tracks().at(1).clips;
        for (int i = 0; i < clips.size(); ++i)
            if (clips.at(i).linkedClipId == linkedId)
                return i;
        return -1;
    };
    // clip-1's grade becomes a free adjustment the user placed at 2-6s.
    state.unlinkAdjustment(1, laneIndexOf(QStringLiteral("clip-1")));
    const int freeIndex = laneIndexOf(QString());
    QVERIFY(freeIndex >= 0);
    const QString freeId = state.project()->tracks().at(1).clips.at(freeIndex).id;

    state.setRippleEnabled(true);
    state.selectClip(0, 0);
    state.addToSelection(1, laneIndexOf(QStringLiteral("clip-0")));
    state.deleteSelectedClipWithEffects();

    // The media track rippled: clip-1 now starts at 0.
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::TimeUs(0));
    // The lane kept the free adjustment where it was.
    QCOMPARE(state.project()->tracks().size(), 2);
    const QList<drift::Clip> &lane = state.project()->tracks().at(1).clips;
    QCOMPARE(lane.size(), 1);
    QCOMPARE(lane.at(0).id, freeId);
    QCOMPARE(lane.at(0).timelineStart, drift::secondsToUs(2.0));
}

// The opt-in path the MCP uses: the clip's pinned adjustments go with it, in one undo step, and a
// nested lane left empty by that is dropped. Other clips' grades on the same lane are untouched.
// "Delete with effects" is offered (context menu, Android sheet) when the selection has anything
// pinned to it -- an effect stack or a mask -- and its action can be bound to a key.
void EditorStateTest::deleteWithEffectsIsOfferedForWhatItWouldRemove()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    QVERIFY(!state.selectionHasPinnedAdjustments());
    state.addMaskToClip(0, 0, QStringLiteral("ellipse"));
    state.selectClip(0, 0);
    QVERIFY(state.selectionHasPinnedAdjustments()); // a mask alone counts
    state.selectClip(0, 1);
    QVERIFY(!state.selectionHasPinnedAdjustments());

    const QString saved = state.shortcutFor(QStringLiteral("deleteWithEffects"));
    QVERIFY(state.setShortcut(QStringLiteral("deleteWithEffects"), QStringLiteral("Ctrl+Alt+Shift+D")).isEmpty());
    QCOMPARE(state.shortcutFor(QStringLiteral("deleteWithEffects")), QStringLiteral("Ctrl+Alt+Shift+D"));
    state.setShortcut(QStringLiteral("deleteWithEffects"), saved);
}

void EditorStateTest::deletingAGradedClipWithEffectsRemovesThem()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.project()->ensureTrackIds();

    // Grade both clips, so the lane survives the first delete.
    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.selectClip(0, 1);
    state.addEffect(0, 1, QStringLiteral("adjust.contrast"));
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 2);
    const QString keptId = state.project()->tracks().at(0).clips.at(0).id;

    state.selectClip(0, 1);
    state.deleteSelectedClipWithEffects();

    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).linkedClipId, keptId);

    // Undo brings the clip and its grade back together.
    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 2);

    // Deleting the last graded clip empties the lane, which goes with it. The second goes through
    // the "deleteWithEffects" action the UI and keymap use.
    state.selectClip(0, 1);
    QVERIFY(state.selectionHasPinnedAdjustments());
    state.deleteSelectedClipWithEffects();
    state.selectClip(0, 0);
    state.triggerAction(QStringLiteral("deleteWithEffects"));
    QCOMPARE(state.project()->tracks().size(), 1);
    QVERIFY(state.project()->tracks().at(0).clips.isEmpty());
}

void EditorStateTest::splittingAGradedClipKeepsEffectsOnBothHalves()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.project()->ensureTrackIds();

    // Grade the 4-second clip and animate a parameter across it.
    state.selectClip(0, 1);
    state.addEffect(0, 1, QStringLiteral("adjust.contrast"));
    const QString headId = state.project()->tracks().at(0).clips.at(1).id;
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);
    state.setClipKeyframe(0, 1, QStringLiteral("fx.0.contrast"), 3.0, 0.5);

    // Cut it in half: clip runs 2.0-6.0, so 4.0 is the midpoint.
    state.splitClipAt(0, 1, 4.0);

    const drift::Track &media = state.project()->tracks().at(0);
    QCOMPARE(media.clips.size(), 3);
    const drift::Clip &head = media.clips.at(1);
    const drift::Clip &tail = media.clips.at(2);
    QCOMPARE(head.id, headId);
    QVERIFY(tail.id != headId);

    // One adjustment per half, each pinned to its own clip and spanning it.
    const drift::Track &lane = state.project()->tracks().at(1);
    QCOMPARE(lane.clips.size(), 2);
    QHash<QString, drift::Clip> byLink;
    for (const drift::Clip &adjustment : lane.clips)
        byLink.insert(adjustment.linkedClipId, adjustment);
    QVERIFY2(byLink.contains(head.id), "head lost its adjustment");
    QVERIFY2(byLink.contains(tail.id), "tail came back with no adjustment");
    QCOMPARE(byLink.value(head.id).effects.size(), 1);
    QCOMPARE(byLink.value(tail.id).effects.size(), 1);
    QCOMPARE(byLink.value(tail.id).timelineStart, tail.timelineStart);
    QCOMPARE(byLink.value(tail.id).timelineDuration, tail.timelineDuration);

    // The keyframe sat 1s into the original clip, which is 1s into the head and therefore before
    // the tail starts: the head keeps it, and the tail's copy is rebased off its front rather than
    // replaying the animation a second time.
    const drift::Effect &headEffect = byLink.value(head.id).effects.at(0);
    const drift::Effect &tailEffect = byLink.value(tail.id).effects.at(0);
    QVERIFY(headEffect.paramKeyframes.contains(QStringLiteral("contrast")));
    QCOMPARE(headEffect.paramKeyframes.value(QStringLiteral("contrast")).keyframes().firstKey(),
             drift::secondsToUs(1.0));
    QVERIFY(tailEffect.paramKeyframes.value(QStringLiteral("contrast")).keyframes().isEmpty());

    // And the clips themselves still report the stack, which is what the inspector and MCP read.
    QCOMPARE(state.clipAt(0, 1).effects.size(), 1);
    QCOMPARE(state.clipAt(0, 2).effects.size(), 1);
}

void EditorStateTest::settingsExportImportKeepsTheFileShape()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestSettingsFile"));
    QSettings().clear();
    const auto restore = qScopeGuard([org, app] {
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });

    QSettings().setValue(QStringLiteral("text/recentFonts"), QStringList{QStringLiteral("A"), QStringLiteral("B")});
    QSettings().setValue(QStringLiteral("ui/scale"), 1.5);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("settings.json"));

    PreferencesController prefs;
    QVERIFY2(prefs.exportSettings(QUrl::fromLocalFile(path)).isEmpty(), "export failed");
    QFile exported(path);
    QVERIFY(exported.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(exported.readAll()).object();
    QCOMPARE(root.value(QStringLiteral("drift_settings")).toInt(), 1);
    const QJsonObject values = root.value(QStringLiteral("values")).toObject();
    QCOMPARE(values.value(QStringLiteral("ui/scale")).toVariant().toDouble(), 1.5);
    QCOMPARE(values.value(QStringLiteral("text/recentFonts")).toVariant().toStringList().size(), 2);

    QFile hand(dir.filePath(QStringLiteral("hand.json")));
    QVERIFY(hand.open(QIODevice::WriteOnly));
    hand.write(R"({"drift_settings":1,"values":{"ui/scale":2,"text/recentFonts":["Z"]},"later":true})");
    hand.close();
    QVERIFY2(prefs.importSettings(QUrl::fromLocalFile(hand.fileName())).isEmpty(), "import failed");
    QCOMPARE(QSettings().value(QStringLiteral("ui/scale")).toDouble(), 2.0);
    QCOMPARE(QSettings().value(QStringLiteral("text/recentFonts")).toStringList(), QStringList{QStringLiteral("Z")});

    QVERIFY(!prefs.importSettings(QUrl::fromLocalFile(dir.filePath(QStringLiteral("missing.json")))).isEmpty());
}

// While an agent's MCP call runs, its notifications reach the screen as the preference allows;
// errors always do, and the user's own actions are never filtered.
void EditorStateTest::agentCallNotificationsFollowThePreference()
{
    AssetLibrary library;
    AppController state(&library);
    PreferencesController *prefs = state.preferences();
    const QString saved = prefs->agentNotifications();
    const auto restore = qScopeGuard([&] { prefs->setAgentNotifications(saved); });

    // Shown = stored and not marked quiet. A quiet message is still stored (MCP replies read it).
    const auto shown = [&](const QString &severity) {
        state.setLastMessage(QString());
        state.setLastMessage(QStringLiteral("hello %1").arg(severity), severity);
        if (state.lastMessage() != QStringLiteral("hello %1").arg(severity))
            return false;
        return !state.lastMessageQuiet();
    };

    // Outside an agent call nothing is filtered.
    prefs->setAgentNotifications(QStringLiteral("none"));
    QVERIFY(shown(QStringLiteral("success")));

    state.mcp()->beginAgentCall();
    prefs->setAgentNotifications(QStringLiteral("all"));
    QVERIFY(shown(QStringLiteral("success")));
    QVERIFY(shown(QStringLiteral("warning")));
    prefs->setAgentNotifications(QStringLiteral("problems"));
    QVERIFY(!shown(QStringLiteral("success")));
    QVERIFY(!shown(QStringLiteral("info")));
    QVERIFY(shown(QStringLiteral("warning")));
    QVERIFY(shown(QStringLiteral("error")));
    prefs->setAgentNotifications(QStringLiteral("none"));
    QVERIFY(!shown(QStringLiteral("warning")));
    QVERIFY(shown(QStringLiteral("error")));
    // The text of a quiet message is still there for whoever reads it back.
    state.setLastMessage(QStringLiteral("The caption range is empty"), QStringLiteral("warning"));
    QCOMPARE(state.lastMessage(), QStringLiteral("The caption range is empty"));
    QVERIFY(state.lastMessageQuiet());

    // A nested event loop the agent's call waits in delivers the user's own actions: those are
    // not filtered.
    bool userShown = false;
    QEventLoop loop;
    QTimer::singleShot(0, &loop, [&] {
        state.setLastMessage(QString());
        state.setLastMessage(QStringLiteral("user action"), QStringLiteral("info"));
        userShown = state.lastMessage() == QStringLiteral("user action") && !state.lastMessageQuiet();
        loop.quit();
    });
    loop.exec();
    QVERIFY(userShown);
    // Nor through a manual event pump (waitForBrushSaves' processEvents), which keeps the loop
    // level: it pauses the agent scope.
    state.mcp()->pauseAgentCalls();
    QVERIFY(shown(QStringLiteral("info")));
    state.mcp()->resumeAgentCalls();
    QVERIFY(!shown(QStringLiteral("info")));
    // An agent call that starts inside a paused pump is still filtered.
    state.mcp()->pauseAgentCalls();
    state.mcp()->beginAgentCall();
    QVERIFY(!shown(QStringLiteral("info")));
    state.mcp()->endAgentCall();
    QVERIFY(shown(QStringLiteral("info")));
    state.mcp()->resumeAgentCalls();
    state.mcp()->endAgentCall();
    QVERIFY(shown(QStringLiteral("success")));

    // Unknown levels are ignored.
    prefs->setAgentNotifications(QStringLiteral("loud"));
    QCOMPARE(prefs->agentNotifications(), QStringLiteral("none"));
}

// remove_all_effects: the clip's video effects go, its mask stays unless asked for, the
// neighbour's grade on the same lane is untouched, and the whole thing is one undo step.
void EditorStateTest::removeAllEffectsStripsTheClipAndKeepsMasks()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.selectClip(0, 1);
    state.addEffect(0, 1, QStringLiteral("adjust.contrast"));
    state.addEffect(0, 1, QStringLiteral("adjust.contrast"));
    state.addMaskToClip(0, 1, QStringLiteral("ellipse"));
    state.addAudioEffect(0, 1, QStringLiteral("space.autopan"));
    const QString keptId = mediaClip(*state.project(), 0, 0).id;
    const QString strippedId = mediaClip(*state.project(), 0, 1).id;
    QCOMPARE(videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 1)).size(), 2);
    QVERIFY(adjustmentFor(*state.project(), strippedId, drift::AdjustmentKind::Mask));
    const int tracksBefore = state.project()->tracks().size();
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("positionX"));
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("fx.1.contrast"));
    state.toggleKeyframeGraphPropertyVisible(QStringLiteral("afx.0.amount"));
    QCOMPARE(state.keyframeGraphHiddenProperties().size(), 3);

    QCOMPARE(state.removeAllEffects(0, 1), 2);
    // Hidden graph entries address effects by stack index; with both stacks gone they go too.
    QCOMPARE(state.keyframeGraphHiddenProperties(), QStringList{QStringLiteral("positionX")});
    QVERIFY(!adjustmentFor(*state.project(), strippedId, drift::AdjustmentKind::VideoEffects));
    QVERIFY(!adjustmentFor(*state.project(), strippedId, drift::AdjustmentKind::AudioEffects));
    QVERIFY(adjustmentFor(*state.project(), strippedId, drift::AdjustmentKind::Mask));
    QVERIFY(adjustmentFor(*state.project(), keptId, drift::AdjustmentKind::VideoEffects));
    // The audio-effects lane held only this clip's stack, so it goes; the video lane keeps the
    // neighbour's grade and the mask lane keeps the mask.
    QCOMPARE(state.project()->tracks().size(), tracksBefore - 1);

    // Nothing left to strip: no change, no undo step.
    QCOMPARE(state.removeAllEffects(0, 1), 0);

    state.undo();
    QCOMPARE(videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 1)).size(), 2);

    // With masks, and on the other clip too, every lane ends up empty and is dropped.
    QCOMPARE(state.removeAllEffects(0, 1, /*includeMasks=*/true), 3);
    QCOMPARE(state.removeAllEffects(0, 0), 1);
    QCOMPARE(state.project()->tracks().size(), 1);
}

// Removing adjustments and a lane shifts clip and track indices; the selection has to stay on the
// same clips rather than on the same numbers.
void EditorStateTest::removeAllEffectsKeepsTheSelectionOnItsClips()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    drift::Track second{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Clip other;
    other.id = QStringLiteral("other");
    other.type = drift::ClipType::Video;
    other.timelineDuration = drift::secondsToUs(2.0);
    other.srcOut = other.timelineDuration;
    second.clips.append(other);
    state.project()->tracks().append(second);

    // A selected clip on a track below the lane that goes away.
    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    QCOMPARE(state.project()->tracks().size(), 3);
    state.selectClip(2, 0);
    QCOMPARE(state.removeAllEffects(0, 0), 1);
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.selectedTrack(), 1);
    QCOMPARE(state.selectedClip(), 0);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).id, QStringLiteral("other"));

    // A selected adjustment later in the same lane, behind the one that goes away.
    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.selectClip(0, 1);
    state.addEffect(0, 1, QStringLiteral("adjust.contrast"));
    const QString keptHost = mediaClip(*state.project(), 0, 1).id;
    const drift::Clip *kept = adjustmentFor(*state.project(), keptHost, drift::AdjustmentKind::VideoEffects);
    QVERIFY(kept);
    const QString keptId = kept->id;
    int lane = -1, index = -1;
    for (int t = 0; t < state.project()->tracks().size() && lane < 0; ++t)
        for (int c = 0; c < state.project()->tracks().at(t).clips.size(); ++c)
            if (state.project()->tracks().at(t).clips.at(c).id == keptId) {
                lane = t;
                index = c;
            }
    QCOMPARE(index, 1);
    state.selectClip(lane, index);
    QCOMPARE(state.removeAllEffects(0, 0), 1);
    QVERIFY(state.selectedTrack() >= 0);
    QCOMPARE(state.project()->tracks().at(state.selectedTrack()).clips.at(state.selectedClip()).id, keptId);

    // The stripped clip's own adjustment selected (where addEffect leaves the selection): it must
    // not slide onto the neighbour's grade that takes its index.
    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    const drift::Clip *own = adjustmentFor(*state.project(), mediaClip(*state.project(), 0, 0).id,
                                           drift::AdjustmentKind::VideoEffects);
    QVERIFY(own);
    const QString ownId = own->id;
    // The lane is now [clip-1's grade, clip-0's grade]. Select clip-1's (index 0) and strip clip-1:
    // by index, the selection would slide onto clip-0's grade.
    state.selectClip(lane, 0);
    QCOMPARE(state.project()->tracks().at(lane).clips.at(0).id, keptId);
    QCOMPARE(state.removeAllEffects(0, 1), 1);
    QVERIFY(state.selectedTrack() < 0
            || state.project()->tracks().at(state.selectedTrack()).clips.at(state.selectedClip()).id != ownId);
}

// Splitting used to give both halves the same name, so anything matching clips by name (an
// agent, a script) could not tell them apart.
void EditorStateTest::splitPiecesGetDistinctNames()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project()); // "Shot 1" runs 2-6s

    state.splitClipAt(0, 1, 4.0);
    const QList<drift::Clip> &clips = state.project()->tracks().at(0).clips;
    QCOMPARE(clips.size(), 3);
    QCOMPARE(clips.at(1).name, QStringLiteral("Shot 1"));
    QCOMPARE(clips.at(2).name, QStringLiteral("Shot 1 (2)"));

    // Split the head again at the playhead: the new piece takes the next number.
    state.setPlayheadSeconds(3.0);
    state.splitAtPlayhead();
    const QList<drift::Clip> &again = state.project()->tracks().at(0).clips;
    QCOMPARE(again.size(), 4);
    QCOMPARE(again.at(1).name, QStringLiteral("Shot 1"));
    QCOMPARE(again.at(2).name, QStringLiteral("Shot 1 (3)"));
    QCOMPARE(again.at(3).name, QStringLiteral("Shot 1 (2)"));

    // Subtitle halves keep the names the split derives from their own cues.
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    const int subs = state.project()->tracks().size() - 1;
    drift::Clip sub;
    sub.id = QStringLiteral("subs");
    sub.type = drift::ClipType::Subtitle;
    sub.timelineDuration = drift::secondsToUs(5.0);
    sub.srcOut = sub.timelineDuration;
    for (int i = 0; i < 5; ++i)
        sub.subtitleCues.append(drift::SubtitleCue{drift::secondsToUs(i), drift::secondsToUs(i + 0.9),
                                                   QStringLiteral("cue %1").arg(i), {}, {}, {}, {}});
    sub.name = drift::subtitleClipName(sub.subtitleCues);
    state.project()->tracks()[subs].clips.append(sub);
    state.splitClipAt(subs, 0, 1.0); // one cue | four cues
    const QList<drift::Clip> &halves = state.project()->tracks().at(subs).clips;
    QCOMPARE(halves.size(), 2);
    QCOMPARE(halves.at(0).name, drift::subtitleClipName(halves.at(0).subtitleCues));
    QCOMPARE(halves.at(1).name, drift::subtitleClipName(halves.at(1).subtitleCues));
    QVERIFY(halves.at(0).name != halves.at(1).name);
}

// Undo/redo carries the selection by clip id. When none of the selected clips exists after the
// step, the old indices used to stay, pointing at whatever clip now sits there.
void EditorStateTest::redoDoesNotLeaveTheSelectionOnANeighbour()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project()); // clip-0, clip-1

    state.selectClip(0, 0);
    state.deleteSelectedClip();
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).id, QStringLiteral("clip-1"));

    state.undo();
    state.selectClip(0, 0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).id, QStringLiteral("clip-0"));
    state.redo();

    // clip-0 is gone again; clip-1 now sits at index 0 and must not have inherited the selection.
    QCOMPARE(state.selectedTrack(), -1);
    QCOMPARE(state.selectedClip(), -1);
    QCOMPARE(state.selectionCount(), 0);
}

// A selected transition is carried by track and clip id, so a track inserted or removed above it
// by undo/redo doesn't drop it (normalizeSelection used to judge it by the old indices).
void EditorStateTest::undoRedoKeepsASelectedTransition()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.addTransition(0, 0, QStringLiteral("crossfade"), 0.5);
    QCOMPARE(state.project()->tracks().at(0).transitions.size(), 1);

    state.addTrack(QStringLiteral("video")); // prepends: the clips' track is now 1
    state.selectTransition(1, 0);
    QCOMPARE(state.selectedTransitionTrack(), 1);

    state.undo(); // the added track goes; the clips' track is 0 again
    QCOMPARE(state.selectedTransitionTrack(), 0);
    QCOMPARE(state.selectedTransitionLeftClip(), 0);

    state.redo();
    QCOMPARE(state.selectedTransitionTrack(), 1);
    QCOMPARE(state.selectedTransitionLeftClip(), 0);
}

// A pinned adjustment's span follows its clip, but the sync used to run after the undo snapshot
// was taken: redoing a ripple delete restored the surviving clip's grade at its old position.
void EditorStateTest::redoKeepsPinnedAdjustmentsOnTheirClips()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project()); // clip-0 at 0-2s, clip-1 at 2-6s

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.selectClip(0, 1);
    state.addEffect(0, 1, QStringLiteral("adjust.contrast"));

    const auto checkGradeFollowsClip1 = [&]() {
        const drift::Clip *host = nullptr;
        for (const drift::Clip &clip : state.project()->tracks().at(0).clips)
            if (clip.id == QStringLiteral("clip-1"))
                host = &clip;
        QVERIFY(host);
        const drift::Clip *grade =
            adjustmentFor(*state.project(), host->id, drift::AdjustmentKind::VideoEffects);
        QVERIFY(grade);
        QCOMPARE(grade->timelineStart, host->timelineStart);
        QCOMPARE(grade->timelineDuration, host->timelineDuration);
    };

    state.setRippleEnabled(true);
    state.selectClip(0, 0);
    state.deleteSelectedClip();
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::TimeUs(0));
    checkGradeFollowsClip1();

    state.undo();
    checkGradeFollowsClip1();
    state.redo();
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::TimeUs(0));
    checkGradeFollowsClip1();
}

// The same, through a preview drag: dragging the speed changes the clip's length, and the drag's
// commit pushes its own snapshot rather than going through pushProjectEdit.
void EditorStateTest::redoAfterASpeedDragKeepsTheGradeOnTheClip()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project()); // clip-1 at 2-6s

    state.selectClip(0, 1);
    state.addEffect(0, 1, QStringLiteral("adjust.contrast"));

    state.selectClip(0, 1);
    state.beginPreviewDrag(QStringLiteral("Speed"));
    state.previewSetClipSpeed(0, 1, 2.0);
    state.commitPreviewDrag();
    const drift::TimeUs dragged = state.project()->tracks().at(0).clips.at(1).timelineDuration;
    QVERIFY(dragged != drift::secondsToUs(4.0));

    state.undo();
    state.redo();
    const drift::Clip &host = state.project()->tracks().at(0).clips.at(1);
    QCOMPARE(host.timelineDuration, dragged);
    const drift::Clip *grade =
        adjustmentFor(*state.project(), host.id, drift::AdjustmentKind::VideoEffects);
    QVERIFY(grade);
    QCOMPARE(grade->timelineStart, host.timelineStart);
    QCOMPARE(grade->timelineDuration, host.timelineDuration);
}

void EditorStateTest::addedEffectsGetALaneAndTheClipStaysSelected()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.selectClip(0, 0);
    const QString clipId = state.project()->tracks().at(0).clips.at(0).id;

    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));

    QCOMPARE(state.project()->tracks().at(state.selectedTrack()).clips.at(state.selectedClip()).id, clipId);
    QCOMPARE(state.selectedClipEffects().size(), 1);
    QVERIFY(state.selectedClipData().caps
                .contains(QStringLiteral("effectable")));

    // The effects live on a lane pinned to the clip, and that lane always shows.
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).linkedClipId, clipId);
    QCOMPARE(state.adjustmentLaneCount(0), 1);
}

void EditorStateTest::clipEffectsLiveOnALinkedAdjustmentLane()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.project()->ensureTrackIds();
    const QString videoTrackId = state.project()->tracks().at(0).id;

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));

    // A lane appeared, stored below its parent so the parent's index did not move.
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(0).id, videoTrackId);
    const drift::Track &lane = state.project()->tracks().at(1);
    QVERIFY(lane.isAdjustmentLane());
    QCOMPARE(lane.adjustmentScope, drift::AdjustmentScope::ParentTrack);
    QCOMPARE(lane.parentTrackId, videoTrackId);
    QCOMPARE(drift::adjustmentLaneParentIndex(*state.project(), 1), 0);

    // Nothing is left on the clip itself.
    const drift::Clip &clip = state.project()->tracks().at(0).clips.at(0);
    QVERIFY(clip.effects.isEmpty());

    // The adjustment is pinned to the clip: same span, and it says which clip it follows.
    QCOMPARE(lane.clips.size(), 1);
    const drift::Clip &adjustment = lane.clips.at(0);
    QCOMPARE(adjustment.linkedClipId, clip.id);
    QCOMPARE(adjustment.adjustmentKind, drift::AdjustmentKind::VideoEffects);
    QCOMPARE(adjustment.timelineStart, clip.timelineStart);
    QCOMPARE(adjustment.timelineDuration, clip.timelineDuration);

    // The clip still reports the stack as its own.
    QCOMPARE(state.clipAt(0, 0).effects.size(), 1);
    QCOMPARE(state.selectedClipEffects().size(), 1);

    // A second effect reuses the lane rather than stacking up rows.
    state.addEffect(0, 0, QStringLiteral("adjust.brightness"));
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);
    QCOMPARE(state.clipAt(0, 0).effects.size(), 2);

    // A lane contributes to its parent's clips inside their own layer pass, so it emits no item
    // of its own — unlike a standalone adjustment track.
    //
    // A text clip, because the clips appendTwoVideoClips() makes have no media behind them:
    // buildGpuLayer drops a layer with no pixels, so there would be nothing to inspect.
    AppController scened(&library);
    scened.addTextClip(QStringLiteral("Lane"), 0.0);
    const int textTrack = scened.selectedTrack();
    const int textClip = scened.selectedClip();
    scened.addEffect(textTrack, textClip, QStringLiteral("adjust.contrast"));
    scened.addEffect(textTrack, textClip, QStringLiteral("adjust.brightness"));

#ifndef DRIFT_WITH_SKIA
    QSKIP("text clips in compositor need DRIFT_WITH_SKIA");
#else
    FrameCompositor compositor;
    compositor.setProject(scened.project());
    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.0), {}, &scene));
    int adjustmentItems = 0;
    int layersCarryingTheStack = 0;
    for (const GpuItem &item : scene.items) {
        if (item.isAdjustment)
            ++adjustmentItems;
        else if (item.layer.effects.size() == 2)
            ++layersCarryingTheStack;
    }
    QCOMPARE(adjustmentItems, 0);
    QCOMPARE(layersCarryingTheStack, 1);
#endif
}

// The pin is enforced centrally, so every path that moves or trims a clip keeps it true without
// knowing adjustments exist.
void EditorStateTest::linkedAdjustmentFollowsItsClip()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));

    const auto adjustmentSpan = [&state]() {
        const drift::Clip &a = state.project()->tracks().at(1).clips.at(0);
        return QPair<drift::TimeUs, drift::TimeUs>{a.timelineStart, a.timelineDuration};
    };

    // Trimming the clip drags the adjustment with it.
    state.trimClipRight(0, 0, 1.5);
    const drift::Clip &trimmed = state.project()->tracks().at(0).clips.at(0);
    QCOMPARE(adjustmentSpan().first, trimmed.timelineStart);
    QCOMPARE(adjustmentSpan().second, trimmed.timelineDuration);

    // Unlinking leaves it where it is but stops it following.
    state.unlinkAdjustment(1, 0);
    QVERIFY(state.project()->tracks().at(1).clips.at(0).linkedClipId.isEmpty());
    const QPair<drift::TimeUs, drift::TimeUs> frozen = adjustmentSpan();
    state.trimClipRight(0, 0, 1.9);
    QCOMPARE(adjustmentSpan(), frozen);

    // Once unlinked the stack is no longer reported as the clip's own — it is an independent
    // adjustment the user edits by selecting it.
    QCOMPARE(state.clipAt(0, 0).effects.size(), 0);
}

// The cutout feature: running segmentation adds one mask layer inside the clip's own track and
// leaves the clip and the track list otherwise alone. It used to prepend two derived video
// tracks, leaving the timeline holding three copies of one shot.
void EditorStateTest::cutoutLandsAsAMaskLayerOnTheClipsOwnLane()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    const int tracksBefore = state.project()->tracks().size();
    const drift::Clip source = state.project()->tracks().at(0).clips.at(0);

    state.segmentation()->finalizeSegmentation(source.id, QStringLiteral("/tmp/mattes/subject.mkv"),
                               QStringLiteral("/tmp/mattes/subject.fgr.mkv"),
                               drift::secondsToUs(0.5), QStringLiteral("adjustment"));

    // Exactly one track added — the lane — and the original clip is byte-for-byte untouched.
    QCOMPARE(state.project()->tracks().size(), tracksBefore + 1);
    const drift::Clip &after = state.project()->tracks().at(0).clips.at(0);
    QCOMPARE(after.id, source.id);
    QCOMPARE(after.timelineStart, source.timelineStart);
    QCOMPARE(after.timelineDuration, source.timelineDuration);
    QCOMPARE(after.path, source.path);

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const drift::Track &lane = state.project()->tracks().at(pinned.constFirst().trackIndex);
    QVERIFY2(lane.isAdjustmentLane(), "a cutout must not become a canvas-wide adjustment track");

    const drift::Clip &adjustment = lane.clips.at(pinned.constFirst().clipIndex);
    QCOMPARE(adjustment.adjustmentKind, drift::AdjustmentKind::Mask);
    QCOMPARE(adjustment.linkedClipId, source.id);
    QCOMPARE(adjustment.mask.shape, drift::MaskShape::Media);
    QCOMPARE(adjustment.mask.mediaPath, QStringLiteral("/tmp/mattes/subject.mkv"));
    QCOMPARE(adjustment.mask.mediaFgrPath, QStringLiteral("/tmp/mattes/subject.fgr.mkv"));
    QCOMPARE(adjustment.mask.mediaSrcOffsetUs, drift::secondsToUs(0.5));
    // Full-frame, or the matte would be scaled to the parametric default and crop the subject.
    QCOMPARE(adjustment.mask.w, 1.0);
    QCOMPARE(adjustment.mask.h, 1.0);

    // Pinned, so it tracks the clip through a trim like any other linked adjustment.
    state.trimClipRight(0, 0, 1.5);
    const QList<drift::ClipRef> stillPinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(stillPinned.size(), 1);
    const drift::Clip &trimmedClip = state.project()->tracks().at(0).clips.at(0);
    const drift::Clip &trimmedMask = state.project()
                                         ->tracks()
                                         .at(stillPinned.constFirst().trackIndex)
                                         .clips.at(stillPinned.constFirst().clipIndex);
    QCOMPARE(trimmedMask.timelineStart, trimmedClip.timelineStart);
    QCOMPARE(trimmedMask.timelineDuration, trimmedClip.timelineDuration);
}

// A re-prompt on frame 10 of 30 replaces only what the direction reaches; the matte still spans the
// whole clip because the compositor clamps media time to the first and last matte frame.
void EditorStateTest::objectMaskPlanSpansTheWholeClip()
{
    using namespace drift::segplan;
    const drift::TimeUs step = drift::kUsPerSecond / 30;
    const drift::TimeUs srcIn = drift::secondsToUs(2.0);
    const int total = frameCount(srcIn, srcIn + 30 * step, step);
    QCOMPARE(total, 30);
    QCOMPARE(frameCount(srcIn, srcIn, step), 0);

    QCOMPARE(frameIndexAt(srcIn, step, total, srcIn + 10 * step), 10);
    QCOMPARE(frameIndexAt(srcIn, step, total, srcIn - step), 0);
    QCOMPARE(frameIndexAt(srcIn, step, total, srcIn + 99 * step), 29);

    const Range fwd = propagationRange(total, 10, QStringLiteral("forward"));
    QCOMPARE(fwd.first, 10);
    QCOMPARE(fwd.last, 29);
    const Range back = propagationRange(total, 10, QStringLiteral("backward"));
    QCOMPARE(back.first, 0);
    QCOMPARE(back.last, 10);
    const Range both = propagationRange(total, 10, QStringLiteral("both"));
    QCOMPARE(both.size(), 30);

    const QList<FrameSource> padded = matteLayout(total, fwd, false);
    QCOMPARE(padded.size(), total);
    QCOMPARE(padded.at(9), FrameSource::Pad);
    QCOMPARE(padded.at(10), FrameSource::New);
    QCOMPARE(padded.at(29), FrameSource::New);

    const QList<FrameSource> spliced = matteLayout(total, back, true);
    QCOMPARE(spliced.at(0), FrameSource::New);
    QCOMPARE(spliced.at(10), FrameSource::New);
    QCOMPARE(spliced.at(11), FrameSource::Old);
    QCOMPARE(spliced.at(29), FrameSource::Old);
}

void EditorStateTest::objectMaskReverseDecodeOrder()
{
    using namespace drift::segplan;
    const QList<Chunk> chunks = reverseChunks(0, 9, 4);
    QCOMPARE(chunks.size(), 3);
    QCOMPARE(chunks.at(0).first, 6);
    QCOMPARE(chunks.at(0).last, 9);
    QCOMPARE(chunks.at(2).first, 0);
    QCOMPARE(chunks.at(2).last, 1);
    QCOMPARE(reverseDecodeOrder(0, 9, 4), (QList<int>{6, 7, 8, 9, 2, 3, 4, 5, 0, 1}));
    QCOMPARE(reverseDecodeOrder(3, 3, 8), (QList<int>{3}));
    QVERIFY(reverseDecodeOrder(5, 4, 8).isEmpty());
}

void EditorStateTest::refiningAnObjectMaskSwapsItsMatteInOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    const drift::Clip source = state.project()->tracks().at(0).clips.at(0);
    state.segmentation()->finalizeSegmentation(source.id, QStringLiteral("/tmp/mattes/old.mp4"), {},
                                               source.srcIn, QStringLiteral("adjustment"));
    const drift::ClipRef ref = drift::linkedMaskAdjustments(*state.project(), 0, 0).constFirst();
    const QString adjustmentId =
        state.project()->tracks().at(ref.trackIndex).clips.at(ref.clipIndex).id;

    state.segmentation()->finalizeRefine(source.id, adjustmentId, QStringLiteral("/tmp/mattes/old.mp4"),
                                         QStringLiteral("/tmp/mattes/new.mp4"), source.srcIn);
    const auto maskPath = [&] {
        const drift::ClipRef r = drift::linkedMaskAdjustments(*state.project(), 0, 0).constFirst();
        return state.project()->tracks().at(r.trackIndex).clips.at(r.clipIndex).mask.mediaPath;
    };
    QCOMPARE(maskPath(), QStringLiteral("/tmp/mattes/new.mp4"));
    QCOMPARE(drift::linkedMaskAdjustments(*state.project(), 0, 0).size(), 1);

    // A refine whose source matte has since changed is dropped rather than applied.
    state.segmentation()->finalizeRefine(source.id, adjustmentId, QStringLiteral("/tmp/mattes/old.mp4"),
                                         QStringLiteral("/tmp/mattes/stale.mp4"), source.srcIn);
    QCOMPARE(maskPath(), QStringLiteral("/tmp/mattes/new.mp4"));

    state.undo();
    QCOMPARE(maskPath(), QStringLiteral("/tmp/mattes/old.mp4"));
}

// The inspector edits a mask by copying the map clipAt() reports, changing one key and handing it
// back. Anything the map drops is silently reset — which is how toggling Invert on a cutout used
// to erase its media path and leave a mask pointing at nothing.
void EditorStateTest::maskRoundTripsThroughTheInspectorMap()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    const drift::Clip source = state.project()->tracks().at(0).clips.at(0);
    state.segmentation()->finalizeSegmentation(source.id, QStringLiteral("/tmp/mattes/subject.mkv"),
                               QStringLiteral("/tmp/mattes/subject.fgr.mkv"),
                               drift::secondsToUs(0.5), QStringLiteral("adjustment"));

    // The media clip reports the mask pinned to it, the way the Masks tab reads it.
    drift::MaskView mask = state.clipMaskView(0, 0);
    QCOMPARE(mask.shape, QStringLiteral("media"));
    QCOMPARE(mask.mediaPath, QStringLiteral("/tmp/mattes/subject.mkv"));
    QCOMPARE(mask.invert, false);

    // Exactly what MasksInspector's Invert switch does.
    mask.invert = true;
    state.setClipMask(0, 0, mask);

    const drift::MaskView after = state.clipMaskView(0, 0);
    QCOMPARE(after.invert, true);
    QVERIFY2(after.mediaPath == QStringLiteral("/tmp/mattes/subject.mkv"),
             "toggling invert must not discard the cutout's media");
    QCOMPARE(after.mediaFgrPath, QStringLiteral("/tmp/mattes/subject.fgr.mkv"));
    QCOMPARE(drift::TimeUs(after.mediaSrcOffsetUs), drift::secondsToUs(0.5));

    // And it wrote through to the adjustment rather than onto the media clip.
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).mask.shape, drift::MaskShape::None);
    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    QVERIFY(state.project()
                ->tracks()
                .at(pinned.constFirst().trackIndex)
                .clips.at(pinned.constFirst().clipIndex)
                .mask.invert);

    // Removing it takes the adjustment away rather than leaving an inert row behind.
    drift::MaskView cleared = after;
    cleared.shape = QStringLiteral("none");
    state.setClipMask(0, 0, cleared);
    QVERIFY(drift::linkedMaskAdjustments(*state.project(), 0, 0).isEmpty());
}

void EditorStateTest::resetMaskRestoresDefaultsInOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.addMaskToClip(0, 0, QStringLiteral("ellipse"));
    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const int track = pinned.constFirst().trackIndex;
    const int clip = pinned.constFirst().clipIndex;
    const QString maskId = state.project()->tracks().at(track).clips.at(clip).id;

    drift::Mask edited = state.project()->tracks().at(track).clips.at(clip).mask;
    edited.name = QStringLiteral("My ellipse");
    edited.x = 0.2;
    edited.y = 0.3;
    edited.w = 0.4;
    edited.h = 0.5;
    edited.rotation = 45.0;
    edited.feather = 12.0;
    edited.roundness = 0.5;
    edited.invert = true;
    edited.lockAspect = true;
    edited.op = drift::MaskOp::Subtract;
    edited.enabled = false;
    edited.keyframes[QStringLiteral("x")].setKeyframe(0, 0.2);
    edited.pathKeys.insert(0, drift::cornerVertices({QPointF(0.1, 0.1), QPointF(0.9, 0.1), QPointF(0.5, 0.9)}));
    state.project()->tracks()[track].clips[clip].mask = edited;

    state.masking()->resetMask(track, clip);

    const drift::Clip &after = state.project()->tracks().at(track).clips.at(clip);
    QCOMPARE(after.id, maskId);
    QCOMPARE(after.mask.shape, drift::MaskShape::Ellipse);
    QCOMPARE(after.mask.name, QStringLiteral("My ellipse"));
    QCOMPARE(after.mask.op, drift::MaskOp::Add);
    QVERIFY(after.mask.enabled);
    QCOMPARE(after.mask.x, 0.5);
    QCOMPARE(after.mask.y, 0.5);
    QCOMPARE(after.mask.w, 0.6);
    QCOMPARE(after.mask.h, 0.6);
    QCOMPARE(after.mask.rotation, 0.0);
    QCOMPARE(after.mask.feather, 0.0);
    QCOMPARE(after.mask.roundness, 0.0);
    QVERIFY(!after.mask.invert);
    QVERIFY(!after.mask.lockAspect);
    QVERIFY(after.mask.keyframes.isEmpty());
    QVERIFY(after.mask.pathKeys.isEmpty());

    state.undo();
    const drift::Mask &restored = state.project()->tracks().at(track).clips.at(clip).mask;
    QCOMPARE(restored.x, 0.2);
    QCOMPARE(restored.feather, 12.0);
    QVERIFY(restored.invert);
    QCOMPARE(restored.op, drift::MaskOp::Subtract);
    QCOMPARE(restored.keyframes.size(), 1);
    QCOMPARE(restored.pathKeys.size(), 1);
}

void EditorStateTest::resetMediaMaskKeepsItsMatte()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    const drift::Clip source = state.project()->tracks().at(0).clips.at(0);
    state.segmentation()->finalizeSegmentation(source.id, QStringLiteral("/tmp/mattes/subject.mkv"),
                                QStringLiteral("/tmp/mattes/subject.fgr.mkv"),
                                drift::secondsToUs(0.5), QStringLiteral("adjustment"));
    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const int track = pinned.constFirst().trackIndex;
    const int clip = pinned.constFirst().clipIndex;

    drift::Mask edited = state.project()->tracks().at(track).clips.at(clip).mask;
    edited.invert = true;
    edited.mediaChannel = drift::MaskMediaChannel::Alpha;
    edited.mediaFit = drift::MaskMediaFit::Fit;
    edited.w = 0.4;
    edited.h = 0.4;
    state.project()->tracks()[track].clips[clip].mask = edited;

    state.masking()->resetMask(track, clip);

    const drift::Mask &reset = state.project()->tracks().at(track).clips.at(clip).mask;
    QCOMPARE(reset.shape, drift::MaskShape::Media);
    QCOMPARE(reset.mediaPath, QStringLiteral("/tmp/mattes/subject.mkv"));
    QCOMPARE(reset.mediaFgrPath, QStringLiteral("/tmp/mattes/subject.fgr.mkv"));
    QCOMPARE(reset.mediaSrcOffsetUs, drift::secondsToUs(0.5));
    QCOMPARE(reset.w, 1.0);
    QCOMPARE(reset.h, 1.0);
    QCOMPARE(reset.mediaChannel, drift::MaskMediaChannel::Luma);
    QCOMPARE(reset.mediaFit, drift::MaskMediaFit::Stretch);
    QVERIFY(!reset.invert);
}

// Mask scalars animate through the same generic keyframe API as everything else, addressed as
// "mask.<key>". The user has the media clip selected, but the mask lives on the adjustment pinned
// to it — redirectToKeyframeHost is what makes the plain (track, clip) pair reach it.
void EditorStateTest::maskScalarsKeyframeThroughTheGenericApi()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    drift::Mask ellipse;
    ellipse.shape = drift::MaskShape::Ellipse;
    ellipse.x = 0.5;
    drift::setLinkedMask(*state.project(), 0, 0, ellipse);

    // Addressed against the media clip, not the adjustment.
    state.setClipKeyframe(0, 0, QStringLiteral("mask.x"), 0.0, 0.2);
    state.setClipKeyframe(0, 0, QStringLiteral("mask.x"), 2.0, 0.8);

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const drift::Clip &adjustment =
        state.project()->tracks().at(pinned.constFirst().trackIndex).clips.at(
            pinned.constFirst().clipIndex);

    // The keys landed on the adjustment's mask, not on the media clip.
    QVERIFY(state.project()->tracks().at(0).clips.at(0).mask.keyframes.isEmpty());
    QVERIFY(adjustment.mask.isAnimated());
    QCOMPARE(adjustment.mask.keyframes.value(QStringLiteral("x")).keyframes().size(), 2);

    // And they evaluate: halfway between the two keys is halfway between the two values.
    const drift::Mask midway = adjustment.mask.resolvedAt(drift::secondsToUs(1.0));
    QVERIFY(qAbs(midway.x - 0.5) < 1e-6);
    QCOMPARE(adjustment.mask.resolvedAt(0).x, 0.2);
    QCOMPARE(adjustment.mask.resolvedAt(drift::secondsToUs(2.0)).x, 0.8);

    // The strip enumerates it for the media clip, which is what the user has selected.
    QVERIFY(state.clipAnimatedProperties(0, 0).contains(QStringLiteral("mask.x")));

    // The inspector's readout goes through the same path.
    QCOMPARE(state.propertyValueAt(0, 0, QStringLiteral("mask.x"), 1.0, 0.0), 0.5);
    // An unkeyed scalar falls back to the mask's own static value, not to the caller's default.
    QCOMPARE(state.propertyBaseValue(0, 0, QStringLiteral("mask.y"), -1.0), 0.5);

    // Round-trips to the project document.
    const auto reloadedParsed = drift::Project::fromJson(state.project()->toJson());
    QVERIFY2(reloadedParsed.has_value(), reloadedParsed ? "" : qPrintable(reloadedParsed.error()));
    const drift::Project reloaded = *reloadedParsed;
    const QList<drift::LaneMask> masks =
        drift::laneMasksAt(reloaded, 0, drift::secondsToUs(1.0), reloaded.tracks().at(0).clips.at(0).id);
    QCOMPARE(masks.size(), 1);
    // laneMasksAt resolves as it gathers, so this is the baked value the compositor sees.
    QVERIFY(qAbs(masks.constFirst().mask.x - 0.5) < 1e-6);

    state.removeClipKeyframe(0, 0, QStringLiteral("mask.x"), 0.0);
    state.removeClipKeyframe(0, 0, QStringLiteral("mask.x"), 2.0);
    QVERIFY(!state.clipAnimatedProperties(0, 0).contains(QStringLiteral("mask.x")));
}

void EditorStateTest::maskEditsKeepTheirKeyframes()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    drift::Mask poly;
    poly.shape = drift::MaskShape::Freeform;
    poly.vertices = drift::cornerVertices({QPointF(0.2, 0.2), QPointF(0.8, 0.2), QPointF(0.5, 0.8)});
    poly.pathKeys.insert(0, poly.vertices);
    poly.pathKeys.insert(drift::secondsToUs(1.0),
                         drift::cornerVertices({QPointF(0.3, 0.2), QPointF(0.9, 0.2), QPointF(0.6, 0.8)}));
    drift::setLinkedMask(*state.project(), 0, 0, poly);
    state.setClipKeyframe(0, 0, QStringLiteral("mask.feather"), 0.0, 2.0);
    state.setClipKeyframe(0, 0, QStringLiteral("mask.feather"), 1.0, 8.0);

    // Toggling invert through the inspector path must not drop the animation.
    drift::MaskView map = state.clipMaskView(0, 0);
    map.invert = true;
    state.setClipMask(0, 0, map);

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const drift::Mask &stored = state.project()->tracks().at(pinned.constFirst().trackIndex)
                                    .clips.at(pinned.constFirst().clipIndex).mask;
    QVERIFY(stored.invert);
    QCOMPARE(stored.pathKeys.size(), 2);
    QCOMPARE(stored.keyframes.value(QStringLiteral("feather")).keyframes().size(), 2);
}

void EditorStateTest::replacingMaskGeometryDropsItsAnimation()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    drift::Mask poly;
    poly.shape = drift::MaskShape::Freeform;
    poly.vertices = drift::cornerVertices({QPointF(0.2, 0.2), QPointF(0.8, 0.2), QPointF(0.5, 0.8)});
    poly.pathKeys.insert(0, poly.vertices);
    poly.pathKeys.insert(drift::secondsToUs(1.0),
                         drift::cornerVertices({QPointF(0.3, 0.2), QPointF(0.9, 0.2), QPointF(0.6, 0.8)}));
    drift::setLinkedMask(*state.project(), 0, 0, poly);
    state.setClipKeyframe(0, 0, QStringLiteral("mask.feather"), 0.0, 2.0);
    state.setClipKeyframe(0, 0, QStringLiteral("mask.feather"), 1.0, 8.0);

    drift::MaskView map = state.clipMaskView(0, 0);
    map.points.clear();
    for (const QPointF &p : {QPointF(0.5, 0.1), QPointF(0.9, 0.4), QPointF(0.75, 0.9),
                             QPointF(0.25, 0.9), QPointF(0.1, 0.4)}) {
        drift::MaskVertexView vertex;
        vertex.x = p.x();
        vertex.y = p.y();
        map.points.append(vertex);
    }
    state.setClipMask(0, 0, map);

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const drift::Mask &stored = state.project()->tracks().at(pinned.constFirst().trackIndex)
                                    .clips.at(pinned.constFirst().clipIndex).mask;
    QCOMPARE(stored.vertices.size(), 5);
    QVERIFY(stored.pathKeys.isEmpty());
    QCOMPARE(stored.keyframes.value(QStringLiteral("feather")).keyframes().size(), 2);
}

// Splitting a matte that plays from its own start must leave the tail reading on from where the
// head stopped, not from frame 0.
void EditorStateTest::adjustmentMatteContinuesAfterSplit()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    drift::Mask mask;
    mask.shape = drift::MaskShape::Media;
    mask.mediaPath = QStringLiteral("/nonexistent/matte.mp4");
    mask.mediaTimeBase = drift::MaskMediaTimeBase::Adjustment;
    const drift::ClipRef added =
        drift::addLaneMask(*state.project(), 0, mask, drift::secondsToUs(2.0), drift::secondsToUs(4.0));
    QVERIFY(added.trackIndex >= 0);

    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(state.project()->tracks()[added.trackIndex].clips[added.clipIndex], tail,
                                     drift::secondsToUs(3.0)));
    state.project()->tracks()[added.trackIndex].clips.append(tail);

    const drift::Clip &host = state.project()->tracks().at(0).clips.at(1);
    const drift::TimeUs tailStart = drift::secondsToUs(5.0);
    const QList<drift::LaneMask> masks = drift::laneMasksAt(*state.project(), 0, tailStart, host.id);
    QCOMPARE(masks.size(), 1);
    QCOMPARE(masks.constFirst().adjustmentStartUs, tailStart);
    QCOMPARE(FrameCompositor::maskMediaSourceTimeUs(host, masks.constFirst().mask,
                                                    masks.constFirst().adjustmentStartUs,
                                                    masks.constFirst().adjustmentSrcInUs, tailStart),
             drift::secondsToUs(3.0));
}

// A freeform with no vertices rasterizes to an empty path, which blanks the clip with no way back
// except deleting the mask. Picking the shape has to hand the user something to drag.
void EditorStateTest::freeformMaskPointsAreEditable()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    drift::MaskView mask;
    mask.shape = QStringLiteral("freeform");
    state.setClipMask(0, 0, mask);

    const auto points = [&state]() {
        const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
        if (pinned.isEmpty())
            return QVector<drift::ShapeVertex>{};
        return state.project()
            ->tracks()
            .at(pinned.constFirst().trackIndex)
            .clips.at(pinned.constFirst().clipIndex)
            .mask.vertices;
    };

    // Seeded from the rect it would have had, not left empty.
    QCOMPARE(points().size(), 4);
    QCOMPARE(points().at(0).p, QPointF(0.2, 0.2));
    QCOMPARE(points().at(2).p, QPointF(0.8, 0.8));

    // Splitting an edge inserts at the requested slot.
    state.insertMaskPoint(0, 0, 1, 0.5, 0.2);
    QCOMPARE(points().size(), 5);
    QCOMPARE(points().at(1).p, QPointF(0.5, 0.2));

    state.removeMaskPoint(0, 0, 1);
    QCOMPARE(points().size(), 4);

    // A polygon needs three vertices to enclose anything, so removal stops there rather than
    // silently blanking the clip.
    state.removeMaskPoint(0, 0, 0);
    QCOMPARE(points().size(), 3);
    state.removeMaskPoint(0, 0, 0);
    QCOMPARE(points().size(), 3);
}

// The preview overlay resolves its host frame, its layer list and which layer is selected in one
// call, so the three can never disagree. Selecting the mask adjustment and selecting the clip it
// masks must both land on the same host.
void EditorStateTest::maskEditorStateResolvesTheHostFrame()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    drift::Mask ellipse;
    ellipse.shape = drift::MaskShape::Ellipse;
    drift::setLinkedMask(*state.project(), 0, 0, ellipse);

    const drift::Clip clip = state.project()->tracks().at(0).clips.at(0);
    state.setPlayheadSeconds(drift::usToSeconds(clip.timelineStart) + 0.1);

    // Selected via the media clip.
    state.selectClip(0, 0);
    const drift::MaskEditorState viaClip = state.preview()->maskEditorState();
    QCOMPARE(viaClip.hostTrack, 0);
    QCOMPARE(viaClip.hostClip, 0);
    QCOMPARE(viaClip.layers.size(), 1);
    QVERIFY(viaClip.layers.constFirst().selected);
    // The frame the handles are placed against defaults to the whole canvas for an untransformed
    // clip, which is what mask coordinates are normalized to.
    QCOMPARE(int(viaClip.frame.width), state.project()->width());

    // Selected via the adjustment itself resolves to the same host.
    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    state.selectClip(pinned.constFirst().trackIndex, pinned.constFirst().clipIndex);
    const drift::MaskEditorState viaLane = state.preview()->maskEditorState();
    QCOMPARE(viaLane.hostTrack, 0);
    QCOMPARE(viaLane.hostClip, 0);
    QVERIFY(viaLane.layers.constFirst().selected);
}

void EditorStateTest::maskingFrameFollowsTheSelectedClip()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    setTestRect(state.project()->tracks()[0].clips[0], 0.0, 0.0, 300.0, 200.0);

    state.selectClip(0, 0);

    // The playhead over the other clip must not move the frame onto it.
    state.setPlayheadSeconds(3.0);
    QVERIFY(!state.preview()->maskingFrame().inside);
    QVERIFY(!state.preview()->maskingFrame().hasFrame);

    state.setPlayheadSeconds(0.5);
    const drift::PreviewBox frame = state.preview()->maskingFrame();
    QVERIFY(frame.inside);
    QVERIFY(frame.hasFrame);
    QCOMPARE(frame.width, 300.0);
    QCOMPARE(frame.height, 200.0);
}

// Selecting a mask clip on a lane is itself the request to edit it. Requiring the toolbar toggle
// as well made the handles undiscoverable — you had to already know they existed.
// The assets-panel drop path. Dropping onto a clip pins a mask and selects the adjustment it
// minted — that selection is what opens the Masks inspector and the preview handles.
// The Effects tab is offered on the clip itself and edits its linked layer's stack, so adding an
// effect leaves the clip selected instead of jumping to the layer.
void EditorStateTest::addingAnEffectSelectsTheAdjustmentCarryingIt()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));

    const drift::Clip &selected =
        state.project()->tracks().at(state.selectedTrack()).clips.at(state.selectedClip());
    QCOMPARE(selected.type, drift::ClipType::Video);
    QCOMPARE(state.selectedClipEffects().size(), 1);

    // A second effect on the same clip reuses that adjustment and stays on it.
    const QString hostId = selected.id;
    state.addEffect(0, 0, QStringLiteral("adjust.brightness"));
    QCOMPARE(state.project()
                 ->tracks()
                 .at(state.selectedTrack())
                 .clips.at(state.selectedClip())
                 .id,
             hostId);
    QCOMPARE(state.selectedClipEffects().size(), 2);

    // Audio effects land on their own kind of adjustment, and selection follows there too.
    state.selectClip(0, 1);
    state.addAudioEffect(0, 1, QStringLiteral("space.autopan"));
    const drift::Clip &audioHost =
        state.project()->tracks().at(state.selectedTrack()).clips.at(state.selectedClip());
    QCOMPARE(audioHost.type, drift::ClipType::Adjustment);
    QCOMPARE(audioHost.adjustmentKind, drift::AdjustmentKind::AudioEffects);
}

// Face landmarks are baked onto the media clip, but the only thing that can ask for a scan now is
// the adjustment's inspector, so a linked adjustment has to report its source clip's state.
void EditorStateTest::effectAdjustmentReportsItsSourceClipsFaceState()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.project()->tracks()[0].clips[0].path = QStringLiteral("/tmp/shot.mp4");

    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    const int hostTrack = state.selectedTrack();
    const int hostClip = state.selectedClip();

    ClipView data = state.selectedClipData();
    QCOMPARE(data.canFaceTrack, true);
    QCOMPARE(data.hasFaceTrack, false);

    // A track baked onto the media clip shows up on the adjustment.
    state.project()->tracks()[0].clips[0].faceTrackPath = QStringLiteral("/tmp/shot.facetrack");
    state.selectClip(hostTrack, hostClip);
    QCOMPARE(state.selectedClipData().hasFaceTrack, true);

    // And the scan reaches through: asking the adjustment to clear it clears the clip's.
    state.faces()->clearTrack(hostTrack, hostClip);
    QVERIFY(state.project()->tracks().at(0).clips.at(0).faceTrackPath.isEmpty());

    // A standalone adjustment layer has no one clip to scan, so it must not offer to.
    state.addAdjustmentClipWithEffect(QStringLiteral("adjust.contrast"), -1, 0.0);
    QCOMPARE(state.selectedClipData().canFaceTrack, false);
}

void EditorStateTest::droppingAMaskOnAClipStacksAndSelectsIt()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.addMaskToClip(0, 0, QStringLiteral("ellipse"));
    QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    QCOMPARE(state.selectedTrack(), pinned.constFirst().trackIndex);
    QCOMPARE(state.selectedClip(), pinned.constFirst().clipIndex);
    QCOMPARE(state.selectedClipData().adjustmentKind,
             QStringLiteral("mask"));
    // Selecting the mask clip is what arms the preview handles, with no toolbar toggle.
    QVERIFY(state.preview()->maskEditActive());

    // A second drop stacks rather than replacing.
    state.addMaskToClip(0, 0, QStringLiteral("star"));
    pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 2);
    QCOMPARE(drift::laneMasksAt(*state.project(), 0, drift::secondsToUs(1.0), state.project()->tracks().at(0).clips.at(0).id).size(), 2);

    // Freeform arrives with the quad its rect implies, not as an empty path that would blank
    // the clip.
    state.addMaskToClip(0, 0, QStringLiteral("freeform"));
    pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 3);
    const drift::Clip &freeform = state.project()
                                      ->tracks()
                                      .at(pinned.constLast().trackIndex)
                                      .clips.at(pinned.constLast().clipIndex);
    QCOMPARE(freeform.mask.shape, drift::MaskShape::Freeform);
    QCOMPARE(freeform.mask.vertices.size(), 4);

    state.undo();
    QCOMPARE(drift::linkedMaskAdjustments(*state.project(), 0, 0).size(), 2);
}

// Dropped on empty track space instead, it becomes a lane clip of its own: unpinned, with its
// own span, masking whatever the track shows there. It has to survive finishEdit's normalization.
void EditorStateTest::droppingAMaskOnEmptyTrackSpaceMakesALaneClip()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.addMaskLaneClip(0, QStringLiteral("rectangle"), 8.0, 3.0);

    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    QVERIFY(track >= 0);
    QVERIFY(state.project()->tracks().at(track).isAdjustmentLane());

    const drift::Clip &adjustment = state.project()->tracks().at(track).clips.at(clip);
    QCOMPARE(adjustment.adjustmentKind, drift::AdjustmentKind::Mask);
    QVERIFY2(adjustment.linkedClipId.isEmpty(), "a lane mask must keep its own draggable edges");
    QCOMPARE(adjustment.timelineStart, drift::secondsToUs(8.0));
    QCOMPARE(adjustment.timelineDuration, drift::secondsToUs(3.0));

    // It masks the track over its span and nowhere else, and belongs to no clip.
    QCOMPARE(drift::laneMasksAt(*state.project(), 0, drift::secondsToUs(9.0), state.project()->tracks().at(0).clips.at(0).id).size(), 1);
    QVERIFY(drift::laneMasksAt(*state.project(), 0, drift::secondsToUs(1.0), state.project()->tracks().at(0).clips.at(0).id).isEmpty());
    QVERIFY(drift::linkedMaskAdjustments(*state.project(), 0, 0).isEmpty());
}

void EditorStateTest::droppingAMaskAssetOnAClipPinsAMatte()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    drift::MediaAsset asset;
    asset.name = QStringLiteral("matte.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/nonexistent/matte.mp4");
    asset.durationUs = drift::secondsToUs(5.0);
    state.project()->addAsset(asset);
    library.syncToProject();

    state.masking()->setAssetMaskRole(0, QStringLiteral("alpha"));
    state.dropAsset(QStringLiteral("maskMedia"), QStringLiteral("0"), QString(), 0, 1.0, -1);

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const drift::Mask &mask = state.project()
                                  ->tracks()
                                  .at(pinned.constFirst().trackIndex)
                                  .clips.at(pinned.constFirst().clipIndex)
                                  .mask;
    QCOMPARE(mask.shape, drift::MaskShape::Media);
    QCOMPARE(mask.mediaPath, asset.path);
    QCOMPARE(mask.mediaChannel, drift::MaskMediaChannel::Alpha);
    QCOMPARE(mask.mediaTimeBase, drift::MaskMediaTimeBase::Adjustment);
}

// The clip is replaced by a matte on the track below over the same span. The lower track's index
// is looked up by its clip, since the matte's lane is minted next to it.
void EditorStateTest::convertClipToMaskMakesALaneMatteBelow()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    drift::Clip under;
    under.id = QStringLiteral("under");
    under.type = drift::ClipType::Video;
    under.timelineStart = 0;
    under.timelineDuration = drift::secondsToUs(6.0);
    under.srcOut = under.timelineDuration;
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks()[1].clips.append(under);

    drift::Clip &top = state.project()->tracks()[0].clips[0];
    top.path = QStringLiteral("/nonexistent/shot.mp4");
    top.srcIn = drift::secondsToUs(1.5);
    top.srcOut = top.srcIn + top.timelineDuration;

    QVERIFY(!state.masking()->canConvertClipToMask(1, 0));
    QVERIFY(state.masking()->canConvertClipToMask(0, 0));

    state.masking()->convertClipToMask(0, 0);

    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.constFirst().id, QStringLiteral("clip-1"));

    int lower = -1;
    for (int t = 0; t < state.project()->tracks().size(); ++t) {
        for (const drift::Clip &clip : state.project()->tracks().at(t).clips) {
            if (clip.id == QStringLiteral("under"))
                lower = t;
        }
    }
    QVERIFY(lower > 0);

    const QList<drift::LaneMask> masks =
        drift::laneMasksAt(*state.project(), lower, drift::secondsToUs(1.0), QStringLiteral("under"));
    QCOMPARE(masks.size(), 1);
    QCOMPARE(masks.constFirst().mask.shape, drift::MaskShape::Media);
    QCOMPARE(masks.constFirst().mask.mediaTimeBase, drift::MaskMediaTimeBase::Adjustment);
    QCOMPARE(masks.constFirst().mask.mediaSrcOffsetUs, drift::secondsToUs(1.5));
}

void EditorStateTest::useTextClipAsSequenceMask()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip text;
    text.id = QStringLiteral("title");
    text.type = drift::ClipType::Text;
    text.name = QStringLiteral("Big Title");
    text.timelineStart = drift::secondsToUs(1.0);
    text.timelineDuration = drift::secondsToUs(3.0);
    text.srcOut = text.timelineDuration;
    state.project()->tracks()[0].clips.append(text);

    drift::Clip under;
    under.id = QStringLiteral("under");
    under.type = drift::ClipType::Video;
    under.timelineDuration = drift::secondsToUs(6.0);
    under.srcOut = under.timelineDuration;
    state.project()->tracks()[1].clips.append(under);

    const QList<ClipRefView> ref{ClipRefView{0, 0}};
    QVERIFY(state.masking()->canConvertClipsToSequenceMask(ref));
    // The video clip has no track below it.
    QVERIFY(!state.masking()->canConvertClipsToSequenceMask({ClipRefView{1, 0}}));
    QVERIFY(!state.masking()->canConvertClipsToSequenceMask({ClipRefView{5, -1}}));

    state.project()->tracks()[0].clips[0].sequenceId = QStringLiteral("nested");
    QVERIFY(!state.masking()->canConvertClipsToSequenceMask(ref));
    QVERIFY(!state.masking()->convertClipsToSequenceMask(ref));
    state.project()->tracks()[0].clips[0].sequenceId.clear();

    QVERIFY(state.masking()->convertClipsToSequenceMask(ref));

    drift::Project &project = *state.project();
    QVERIFY(project.tracks().at(0).clips.isEmpty());
    QCOMPARE(project.sequenceIds().size(), 1);
    const QString sequenceId = project.sequenceIds().constFirst();
    const QList<drift::Track> &inner = project.sequenceTracks(sequenceId);
    QCOMPARE(inner.size(), 1);
    QCOMPARE(inner.constFirst().clips.size(), 1);
    QCOMPARE(inner.constFirst().clips.constFirst().id, QStringLiteral("title"));
    QCOMPARE(inner.constFirst().clips.constFirst().timelineStart, drift::TimeUs(0));

    int composites = 0;
    for (const drift::MediaAsset &asset : project.assets()) {
        if (asset.kind == drift::MediaKind::Composite) {
            ++composites;
            QCOMPARE(asset.sequenceId, sequenceId);
            QCOMPARE(asset.name, QStringLiteral("Big Title mask"));
        }
    }
    QCOMPARE(composites, 1);

    drift::Clip mask;
    int maskTrack = -1;
    int maskIndex = -1;
    for (int t = 0; t < project.tracks().size(); ++t) {
        const drift::Track &track = project.tracks().at(t);
        for (int c = 0; c < track.clips.size(); ++c) {
            if (track.clips.at(c).adjustmentKind == drift::AdjustmentKind::Mask) {
                mask = track.clips.at(c);
                maskTrack = t;
                maskIndex = c;
            }
        }
    }
    QVERIFY(maskTrack > 0);
    QCOMPARE(mask.mask.shape, drift::MaskShape::Sequence);
    QCOMPARE(mask.mask.sequenceId, sequenceId);
    QCOMPARE(mask.mask.mediaChannel, drift::MaskMediaChannel::Alpha);
    QCOMPARE(mask.timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(mask.timelineDuration, drift::secondsToUs(3.0));
    QCOMPARE(state.masking()->maskSequenceId(maskTrack, maskIndex), sequenceId);
    QCOMPARE(state.masking()->maskSequenceId(1, 0), QString());

    const QList<drift::LaneMask> lane =
        drift::laneMasksAt(project, 1, drift::secondsToUs(2.0), QStringLiteral("under"));
    QCOMPARE(lane.size(), 1);
    QCOMPARE(lane.constFirst().mask.sequenceId, sequenceId);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QVERIFY(loaded.hasSequence(sequenceId));
    QCOMPARE(loaded.tracks().at(maskTrack).clips.at(maskIndex).mask.sequenceId, sequenceId);
    QCOMPARE(loaded.tracks().at(maskTrack).clips.at(maskIndex).mask.shape, drift::MaskShape::Sequence);

    // The bin item goes away but the mask still plays the sequence, so it stays.
    const QStringList assetIds = project.assetOrder();
    for (const QString &id : assetIds)
        project.assets().remove(id);
    project.assetOrder().clear();
    state.pruneOrphanSequences();
    QVERIFY(project.hasSequence(sequenceId));
    QCOMPARE(project.sequenceIds().size(), 1);

    project.tracks()[maskTrack].clips.removeAt(maskIndex);
    state.pruneOrphanSequences();
    QVERIFY(project.sequenceIds().isEmpty());

    // One undo step (the later edits above bypassed the stack) restores the clip and drops the mask.
    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.constFirst().id, QStringLiteral("title"));
    QVERIFY(state.project()->sequenceIds().isEmpty());
    for (const drift::Track &track : state.project()->tracks()) {
        for (const drift::Clip &clip : track.clips)
            QVERIFY(clip.adjustmentKind != drift::AdjustmentKind::Mask);
    }
}

void EditorStateTest::assetMaskRoleRoundTripsThroughUndo()
{
    AssetLibrary library;
    AppController state(&library);

    drift::MediaAsset asset;
    asset.name = QStringLiteral("matte.png");
    asset.kind = drift::MediaKind::Image;
    asset.path = QStringLiteral("/nonexistent/matte.png");
    state.project()->addAsset(asset);
    library.syncToProject();

    QCOMPARE(state.masking()->assetMaskRole(0), QString());
    state.masking()->setAssetMaskRole(0, QStringLiteral("luma"));
    QCOMPARE(state.masking()->assetMaskRole(0), QStringLiteral("luma"));

    state.masking()->setAssetMaskRole(0, QStringLiteral("sepia"));
    QCOMPARE(state.masking()->assetMaskRole(0), QStringLiteral("luma"));

    state.undo();
    QCOMPARE(state.masking()->assetMaskRole(0), QString());
}

void EditorStateTest::selectingAMaskClipTurnsOnThePreviewHandles()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    drift::Mask ellipse;
    ellipse.shape = drift::MaskShape::Ellipse;
    drift::setLinkedMask(*state.project(), 0, 0, ellipse);

    // A media clip alone does not: the transform gizmo owns the preview there.
    state.selectClip(0, 0);
    QVERIFY(!state.preview()->maskEditActive());

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);

    QSignalSpy activeSpy(state.preview(), &PreviewController::maskEditActiveChanged);
    state.selectClip(pinned.constFirst().trackIndex, pinned.constFirst().clipIndex);
    QVERIFY2(state.preview()->maskEditActive(), "selecting the mask clip must show its handles");
    QVERIFY(activeSpy.count() > 0);

    // The toolbar toggle still forces them on while something else is selected, which is how you
    // edit a mask without leaving the clip it masks.
    state.selectClip(0, 0);
    QVERIFY(!state.preview()->maskEditActive());
    state.preview()->setMaskEditMode(true);
    QVERIFY(state.preview()->maskEditActive());

    // Entering canvas crop takes the preview back, since both claim the same grips.
    state.preview()->setCanvasCropMode(true);
    QVERIFY(!state.preview()->maskEditMode());
}

// A mask on a standalone adjustment track masks the canvas composited so far, so its frame is the
// canvas rather than any one clip. It still needs handles.
void EditorStateTest::standaloneMaskAdjustmentGetsAnEditorFrame()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    drift::Track lane;
    lane.type = drift::TrackType::Adjustment;
    lane.adjustmentScope = drift::AdjustmentScope::AllBelow;
    drift::Clip adjustment;
    adjustment.id = QStringLiteral("standalone-mask");
    adjustment.type = drift::ClipType::Adjustment;
    adjustment.adjustmentKind = drift::AdjustmentKind::Mask;
    adjustment.timelineStart = 0;
    adjustment.timelineDuration = drift::secondsToUs(4.0);
    adjustment.mask.shape = drift::MaskShape::Bars;
    adjustment.mask.h = 0.3;
    lane.clips.append(adjustment);
    state.project()->tracks().prepend(lane);

    state.setPlayheadSeconds(0.5);
    state.selectClip(0, 0);
    QVERIFY(state.preview()->maskEditActive());

    const drift::MaskEditorState editor = state.preview()->maskEditorState();
    QVERIFY2(editor.frame.hasFrame, "a standalone mask still needs a frame to place handles against");
    QCOMPARE(int(editor.frame.width), state.project()->width());
    QCOMPARE(editor.layers.size(), 1);
    QVERIFY(editor.layers.constFirst().selected);
    QCOMPARE(editor.layers.constFirst().mask.shape, QStringLiteral("bars"));
}

// The Masking panel edits whatever the selection resolves to. Drawing a mask selects the new
// adjustment, which must not change what the panel is editing.
void EditorStateTest::maskingTargetFollowsSelection()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    QCOMPARE(state.masking()->maskTarget().kind, QStringLiteral("clip"));

    state.masking()->addShapeMask(0, 0, QStringLiteral("rectangle"), 0.5, 0.5, 0.4, 0.4);
    QCOMPARE(state.selectedClipData().adjustmentKind,
             QStringLiteral("mask"));
    const MaskTargetView pinnedTarget = state.masking()->maskTarget();
    QCOMPARE(pinnedTarget.kind, QStringLiteral("clip"));
    QCOMPARE(pinnedTarget.track, 0);
    QCOMPARE(pinnedTarget.clip, 0);

    state.addAdjustmentClipAt(-1, 6.0, 2.0);
    int adjustmentTrack = -1;
    int adjustmentClip = -1;
    for (int t = 0; t < state.project()->tracks().size() && adjustmentTrack < 0; ++t) {
        const QList<drift::Clip> &clips = state.project()->tracks().at(t).clips;
        for (int c = 0; c < clips.size(); ++c) {
            if (clips.at(c).type == drift::ClipType::Adjustment) {
                adjustmentTrack = t;
                adjustmentClip = c;
                break;
            }
        }
    }
    QVERIFY(adjustmentTrack >= 0);
    state.selectClip(adjustmentTrack, adjustmentClip);
    QCOMPARE(state.masking()->maskTarget().kind,
             QStringLiteral("adjustment"));
}

// Two masks drawn on one clip stack as two adjustments; the panel's stack lists both, and the
// per-mask edits land on the adjustment each row points at.
void EditorStateTest::maskingStackListsPinnedMasks()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.masking()->addShapeMask(0, 0, QStringLiteral("rectangle"), 0.3, 0.4, 0.2, 0.1);
    state.masking()->addShapeMask(0, 0, QStringLiteral("ellipse"), 0.6, 0.5, 0.5, 0.25);

    const QList<MaskStackRowView> stack = state.masking()->maskStack(0, 0);
    QCOMPARE(stack.size(), 2);
    MaskStackRowView rectRow;
    MaskStackRowView ellipseRow;
    for (const MaskStackRowView &row : stack) {
        if (row.shape == QLatin1String("rectangle"))
            rectRow = row;
        else if (row.shape == QLatin1String("ellipse"))
            ellipseRow = row;
    }
    QVERIFY(!rectRow.id.isEmpty());
    QVERIFY(!ellipseRow.id.isEmpty());
    QVERIFY(rectRow.pinned);

    const auto maskAt = [&](const MaskStackRowView &row) {
        return state.project()
            ->tracks()
            .at(row.track)
            .clips.at(row.clip)
            .mask;
    };
    const drift::Mask rect = maskAt(rectRow);
    QCOMPARE(rect.x, 0.3);
    QCOMPARE(rect.y, 0.4);
    QCOMPARE(rect.w, 0.2);
    QCOMPARE(rect.h, 0.1);
    QCOMPARE(maskAt(ellipseRow).w, 0.5);

    const int track = rectRow.track;
    const int clip = rectRow.clip;
    state.masking()->setMaskProperty(track, clip, QStringLiteral("invert"), true);
    state.masking()->setMaskProperty(track, clip, QStringLiteral("op"), QStringLiteral("subtract"));
    state.masking()->setMaskProperty(track, clip, QStringLiteral("feather"), 12.0);
    const drift::Mask edited = maskAt(rectRow);
    QVERIFY(edited.invert);
    QCOMPARE(edited.op, drift::MaskOp::Subtract);
    QCOMPARE(edited.feather, 12.0);

    state.masking()->removeMask(track, clip);
    QCOMPARE(state.masking()->maskStack(0, 0).size(), 1);
    state.undo();
    QCOMPARE(state.masking()->maskStack(0, 0).size(), 2);
}

// A standalone video-effects adjustment has one mask slot: drawing again replaces it rather than
// stacking, and its editor frame is the canvas with that one layer.
void EditorStateTest::maskingStandaloneAdjustmentHasOneMask()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.addAdjustmentClipAt(-1, 0.5, 2.0);
    int adjustmentTrack = -1;
    int adjustmentClip = -1;
    for (int t = 0; t < state.project()->tracks().size() && adjustmentTrack < 0; ++t) {
        const QList<drift::Clip> &clips = state.project()->tracks().at(t).clips;
        for (int c = 0; c < clips.size(); ++c) {
            if (clips.at(c).type == drift::ClipType::Adjustment) {
                adjustmentTrack = t;
                adjustmentClip = c;
                break;
            }
        }
    }
    QVERIFY(adjustmentTrack >= 0);
    state.selectClip(adjustmentTrack, adjustmentClip);

    state.masking()->addShapeMask(adjustmentTrack, adjustmentClip, QStringLiteral("rectangle"), 0.5, 0.5, 0.4, 0.4);
    state.masking()->addShapeMask(adjustmentTrack, adjustmentClip, QStringLiteral("ellipse"), 0.5, 0.5, 0.3, 0.3);

    const QList<MaskStackRowView> stack = state.masking()->maskStack(adjustmentTrack, adjustmentClip);
    QCOMPARE(stack.size(), 1);
    QCOMPARE(stack.constFirst().shape, QStringLiteral("ellipse"));

    const drift::MaskEditorState editor = state.preview()->maskEditorState();
    QVERIFY(editor.frame.hasFrame);
    QCOMPARE(editor.layers.size(), 1);
}

namespace {
drift::MaskVertexView maskVertex(double x, double y)
{
    drift::MaskVertexView v;
    v.x = x;
    v.y = y;
    return v;
}
} // namespace

void EditorStateTest::maskingPolygonMaskIsCreated()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.masking()->addPolygonMask(0, 0, QList<drift::MaskVertexView>{maskVertex(0.2, 0.2), maskVertex(0.8, 0.2)});
    QCOMPARE(drift::linkedMaskAdjustments(*state.project(), 0, 0).size(), 0);

    state.masking()->addPolygonMask(0, 0, QList<drift::MaskVertexView>{maskVertex(0.2, 0.2), maskVertex(0.8, 0.2),
                                                       maskVertex(0.5, 0.8)});
    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const drift::Mask &mask = state.project()->tracks().at(pinned.constFirst().trackIndex)
                                  .clips.at(pinned.constFirst().clipIndex).mask;
    QCOMPARE(mask.shape, drift::MaskShape::Freeform);
    QCOMPARE(mask.vertices.size(), 3);
    QCOMPARE(mask.vertices.at(2).p, QPointF(0.5, 0.8));
}

// The Shape picker owns one mask per clip: a new shape replaces it, and Original removes only it.
void EditorStateTest::clipShapeReplacesItsMaskAndOriginalRemovesOnlyIt()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.masking()->addPolygonMask(0, 0, QList<drift::MaskVertexView>{maskVertex(0.2, 0.2), maskVertex(0.8, 0.2),
                                                       maskVertex(0.5, 0.8)});
    QCOMPARE(state.masking()->clipShape(0, 0), QStringLiteral("original"));

    const auto shapeMasks = [&state]() {
        QList<drift::Mask> found;
        for (const drift::ClipRef &ref : drift::linkedMaskAdjustments(*state.project(), 0, 0)) {
            const drift::Mask &mask = state.project()->tracks().at(ref.trackIndex).clips.at(ref.clipIndex).mask;
            if (!mask.cropShape.isEmpty())
                found.append(mask);
        }
        return found;
    };

    state.masking()->setClipShape(0, 0, QStringLiteral("hexagon"));
    QCOMPARE(state.masking()->clipShape(0, 0), QStringLiteral("hexagon"));
    QCOMPARE(drift::linkedMaskAdjustments(*state.project(), 0, 0).size(), 2);
    QCOMPARE(shapeMasks().size(), 1);
    QCOMPARE(shapeMasks().constFirst().vertices.size(), 6);
    QCOMPARE(shapeMasks().constFirst().op, drift::MaskOp::Intersect);

    for (const drift::ClipRef &ref : drift::linkedMaskAdjustments(*state.project(), 0, 0)) {
        const drift::Clip &adjustment = state.project()->tracks().at(ref.trackIndex).clips.at(ref.clipIndex);
        QCOMPARE(adjustment.timelineStart, state.project()->tracks().at(0).clips.at(0).timelineStart);
        QCOMPARE(adjustment.timelineDuration, state.project()->tracks().at(0).clips.at(0).timelineDuration);
        QVERIFY(!state.project()->tracks().at(ref.trackIndex).hidden);
    }

    // The shape mask renders last even though the other mask sits on a later lane.
    const QList<drift::LaneMask> ordered = drift::laneMasksAt(*state.project(), 0, 0, QStringLiteral("clip-0"));
    QCOMPARE(ordered.size(), 2);
    QVERIFY(ordered.constLast().mask.cropShape == QStringLiteral("hexagon"));

    state.masking()->setClipShape(0, 0, QStringLiteral("circle"));
    QCOMPARE(drift::linkedMaskAdjustments(*state.project(), 0, 0).size(), 2);
    QCOMPARE(shapeMasks().size(), 1);
    QCOMPARE(shapeMasks().constFirst().shape, drift::MaskShape::Ellipse);
    // 16:9 canvas: the circle takes the shorter side, so it is narrower than the frame.
    QVERIFY(qFuzzyCompare(shapeMasks().constFirst().w * 1920.0, shapeMasks().constFirst().h * 1080.0));
    QVERIFY(shapeMasks().constFirst().w < 1.0);

    state.masking()->setClipShape(0, 0, QStringLiteral("original"));
    QCOMPARE(state.masking()->clipShape(0, 0), QStringLiteral("original"));
    const QList<drift::ClipRef> left = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(left.size(), 1);
    QCOMPARE(state.project()->tracks().at(left.constFirst().trackIndex).clips.at(left.constFirst().clipIndex).mask.shape,
             drift::MaskShape::Freeform);

    state.undo();
    QCOMPARE(state.masking()->clipShape(0, 0), QStringLiteral("circle"));
}

// Reframing moves the source window at a fixed aspect, so the clip's box and shape do not change.
void EditorStateTest::clipReframeKeepsTheBoxAndOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.masking()->setClipShape(0, 0, QStringLiteral("star"));

    state.masking()->setReframe(0, 0, 2.0, 0.5, 0.5);
    QRectF frame = state.project()->tracks().at(0).clips.at(0).sourceFrame;
    QVERIFY(qFuzzyCompare(frame.width(), 0.5));
    QVERIFY(qFuzzyCompare(frame.height(), 0.5));
    QVERIFY(qFuzzyCompare(state.masking()->reframe(0, 0).zoom, 2.0));

    const int undoBefore = state.undoIndex();
    state.masking()->previewReframe(0, 0, 3.0, 0.5, 0.5);
    state.masking()->previewReframe(0, 0, 4.0, 1.0, 0.0);
    state.commitPreviewDrag();
    QCOMPARE(state.undoIndex(), undoBefore + 1);
    frame = state.project()->tracks().at(0).clips.at(0).sourceFrame;
    QVERIFY(qFuzzyCompare(frame.width(), 0.25));
    QVERIFY(qFuzzyIsNull(frame.x()));
    QVERIFY(qFuzzyCompare(frame.y(), 0.75));

    state.masking()->centerReframe(0, 0);
    frame = state.project()->tracks().at(0).clips.at(0).sourceFrame;
    QVERIFY(qFuzzyCompare(frame.x(), 0.375));

    state.masking()->showWholeVideo(0, 0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).sourceFrame, QRectF(0, 0, 1, 1));
    QCOMPARE(state.masking()->clipShape(0, 0), QStringLiteral("star"));
}

// Shape animation on a polygon: keys are stored relative to the adjustment's start, and every
// read or write takes timeline seconds.
void EditorStateTest::maskingPathKeysAnimateShape()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.masking()->addPolygonMask(0, 0, QList<drift::MaskVertexView>{maskVertex(0.2, 0.2), maskVertex(0.8, 0.2),
                                                       maskVertex(0.5, 0.8)});
    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const int track = pinned.constFirst().trackIndex;
    const int clip = pinned.constFirst().clipIndex;
    const auto maskOf = [&state, track, clip]() {
        return state.project()->tracks().at(track).clips.at(clip).mask;
    };
    const drift::TimeUs start = state.project()->tracks().at(track).clips.at(clip).timelineStart;
    QCOMPARE(start, drift::TimeUs(0));

    state.masking()->setMaskPathAnimated(track, clip, true);
    QCOMPARE(maskOf().pathKeys.size(), 1);

    state.setPlayheadSeconds(1.0);
    state.masking()->setMaskPathKey(track, clip, 1.0,
                                    QList<drift::MaskVertexView>{maskVertex(0.3, 0.2), maskVertex(0.9, 0.2),
                                                 maskVertex(0.6, 0.8)});
    QCOMPARE(maskOf().pathKeys.size(), 2);
    const QVector<drift::ShapeVertex> halfway = maskOf().resolvedAt(drift::secondsToUs(0.5)).vertices;
    QCOMPARE(halfway.size(), 3);
    QVERIFY(qFuzzyCompare(halfway.at(0).p.x(), 0.25));
    QVERIFY(qFuzzyCompare(halfway.at(2).p.y(), 0.8));

    const QList<double> times = state.masking()->maskPathKeyTimes(track, clip);
    QCOMPARE(times.size(), 2);
    QCOMPARE(times.at(0), drift::usToSeconds(start));
    QCOMPARE(times.at(1), drift::usToSeconds(start) + 1.0);

    // Within half a frame of the existing key: replaced, not added.
    const double nearby = 1.0 + drift::usToSeconds(drift::frameDurationUs(state.projectFile()->projectFps()) / 3);
    state.masking()->setMaskPathKey(track, clip, nearby,
                                    QList<drift::MaskVertexView>{maskVertex(0.4, 0.2), maskVertex(0.9, 0.2),
                                                 maskVertex(0.6, 0.8)});
    QCOMPARE(maskOf().pathKeys.size(), 2);
    QCOMPARE(maskOf().pathKeys.last().at(0).p, QPointF(0.4, 0.2));

    state.masking()->removeMaskPathKey(track, clip, 1.0);
    QCOMPARE(maskOf().pathKeys.size(), 1);

    const QVector<drift::ShapeVertex> remaining = maskOf().pathKeys.first();
    state.masking()->setMaskPathAnimated(track, clip, false);
    QCOMPARE(maskOf().pathKeys.size(), 0);
    QVERIFY(maskOf().vertices == remaining);
}

namespace {

drift::Clip &pinnedMaskClip(AppController &state)
{
    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    return state.project()->tracks()[pinned.constFirst().trackIndex].clips[pinned.constFirst().clipIndex];
}

} // namespace

void EditorStateTest::maskEditSessionMovesVertexOnStaticMask()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.masking()->addPolygonMask(0, 0, QList<drift::MaskVertexView>{maskVertex(0.2, 0.2), maskVertex(0.8, 0.2),
                                                       maskVertex(0.5, 0.8)});
    MaskEditSession *session = state.masking()->editSession();
    const QString id = pinnedMaskClip(state).id;

    QVERIFY(!session->begin(QStringLiteral("missing"), 100, 100));
    QVERIFY(session->begin(id, 1000, 500));
    QVERIFY(session->active());
    session->movePoint(0, 0.1, 0.3);
    QCOMPARE(session->livePoints().at(0), QPointF(0.1, 0.3));
    QCOMPARE(pinnedMaskClip(state).mask.vertices.at(0).p, QPointF(0.1, 0.3));
    QCOMPARE(pinnedMaskClip(state).mask.vertices.at(1).p, QPointF(0.8, 0.2));
    session->movePoint(7, 0.0, 0.0);
    session->commit();
    QVERIFY(!session->active());
    QCOMPARE(pinnedMaskClip(state).mask.vertices.at(0).p, QPointF(0.1, 0.3));

    state.undo();
    QCOMPARE(pinnedMaskClip(state).mask.vertices.at(0).p, QPointF(0.2, 0.2));

    state.redo();
    session->insertPoint(id, 1, 0.5, 0.1);
    QCOMPARE(pinnedMaskClip(state).mask.vertices.size(), 4);
    session->removePoint(id, 1);
    QCOMPARE(pinnedMaskClip(state).mask.vertices.size(), 3);
    session->removePoint(id, 0);
    QCOMPARE(pinnedMaskClip(state).mask.vertices.size(), 3);
}

void EditorStateTest::maskEditSessionMovesVertexOnPathKeyedMask()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.masking()->addPolygonMask(0, 0, QList<drift::MaskVertexView>{maskVertex(0.2, 0.2), maskVertex(0.8, 0.2),
                                                       maskVertex(0.5, 0.8)});
    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    state.masking()->setMaskPathAnimated(pinned.constFirst().trackIndex, pinned.constFirst().clipIndex, true);
    state.setPlayheadSeconds(1.0);
    MaskEditSession *session = state.masking()->editSession();

    QVERIFY(session->begin(pinnedMaskClip(state).id, 1000, 500));
    session->movePoint(2, 0.6, 0.9);
    session->commit();

    const drift::Mask &mask = pinnedMaskClip(state).mask;
    QCOMPARE(mask.pathKeys.size(), 2);
    QCOMPARE(mask.pathKeys.last().at(2).p, QPointF(0.6, 0.9));
    QCOMPARE(mask.pathKeys.first().at(2).p, QPointF(0.5, 0.8));
}

void EditorStateTest::pathEditSessionEditsPathKeyedMaskOutline()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.masking()->addPolygonMask(0, 0, QList<drift::MaskVertexView>{maskVertex(0.2, 0.2), maskVertex(0.8, 0.2),
                                                       maskVertex(0.5, 0.8)});
    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    state.masking()->setMaskPathAnimated(pinned.constFirst().trackIndex, pinned.constFirst().clipIndex, true);
    state.setPlayheadSeconds(1.0);
    PathEditSession *path = state.masking()->pathEdit();
    const QString id = pinnedMaskClip(state).id;
    QVERIFY(path->attachMask(id));
    QCOMPARE(path->vertexCount(), 3);
    path->setView({0, 0}, {1000, 0}, {1000, 500}, {0, 500}, 1000, 500);

    // Moving a vertex writes the key at the playhead only; one undo step.
    QCOMPARE(path->press({200, 100}, 0, 0, 1), QStringLiteral("vertex"));
    path->move({300, 150}, 0);
    QCOMPARE(path->release({300, 150}, 0), QStringLiteral("drag"));
    QVERIFY(!state.drag()->interacting());
    QCOMPARE(pinnedMaskClip(state).mask.pathKeys.size(), 2);
    QCOMPARE(pinnedMaskClip(state).mask.pathKeys.last().at(0).p, QPointF(0.3, 0.3));
    QCOMPARE(pinnedMaskClip(state).mask.pathKeys.first().at(0).p, QPointF(0.2, 0.2));
    state.undo();
    QCOMPARE(pinnedMaskClip(state).mask.pathKeys.last().at(0).p, QPointF(0.2, 0.2));
    state.redo();

    // A click on an edge inserts into every key.
    QCOMPARE(path->press({550, 125}, 0, 0, 1), QStringLiteral("segment"));
    QCOMPARE(path->release({550, 125}, 0), QStringLiteral("insert"));
    for (const QVector<drift::ShapeVertex> &key : pinnedMaskClip(state).mask.pathKeys)
        QCOMPARE(key.size(), 4);
    QCOMPARE(pinnedMaskClip(state).mask.vertices.size(), 4);
    QCOMPARE(path->vertexCount(), 4);

    // Delete takes the selected (new) vertex out of every key; a triangle is the floor.
    QCOMPARE(path->selectionCount(), 1);
    QVERIFY(path->deleteSelected(true));
    for (const QVector<drift::ShapeVertex> &key : pinnedMaskClip(state).mask.pathKeys)
        QCOMPARE(key.size(), 3);
    path->selectAll();
    QVERIFY(!path->deleteSelected(false));
    QCOMPARE(pinnedMaskClip(state).mask.vertices.size(), 3);

    // Esc during a drag restores the project and leaves no undo entry.
    const drift::Mask before = pinnedMaskClip(state).mask;
    const int undoDepth = state.undoIndex();
    QCOMPARE(path->press({300, 150}, 0, 0, 1), QStringLiteral("vertex"));
    path->move({600, 400}, 0);
    QVERIFY(state.drag()->interacting());
    state.drag()->cancel();
    QCOMPARE(state.undoIndex(), undoDepth);
    QCOMPARE(pinnedMaskClip(state).mask.pathKeys, before.pathKeys);
    path->release({600, 400}, 0);
    path->detach();
    QVERIFY(!path->attached());
}

void EditorStateTest::pathEditSessionEditsShapePathAndCancels()
{
    AssetLibrary library;
    AppController state(&library);
    state.addShapeClip(QStringLiteral("rectangle"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    state.convertShapeToPath(track, clip);
    PathEditSession *path = state.masking()->pathEdit();
    QVERIFY(path->attachShape(track, clip));
    const int count = path->vertexCount();
    QVERIFY(count >= 4);
    path->setView({0, 0}, {400, 0}, {400, 400}, {0, 400}, 400, 400);
    const auto shapeVertices = [&] {
        return state.shapeContoursAt(track, clip).first().vertices;
    };

    // A click on the outline's edge adds a point without changing the shape; Delete heals it away.
    const PathHoverView top = path->hover({200, 0}, 0, 0);
    QCOMPARE(top.kind, QStringLiteral("segment"));
    QCOMPARE(top.cursor, QStringLiteral("penPlus"));
    QCOMPARE(path->press({200, 0}, 0, 0, 1), QStringLiteral("segment"));
    QCOMPARE(path->release({200, 0}, 0), QStringLiteral("insert"));
    QCOMPARE(shapeVertices().size(), count + 1);
    QVERIFY(path->deleteSelected(false));
    QCOMPARE(shapeVertices().size(), count);
    state.undo();
    QCOMPARE(shapeVertices().size(), count + 1);
    state.undo();
    QCOMPARE(shapeVertices().size(), count);

    // Converting a corner to a smooth point gives it handles.
    path->setView({0, 0}, {400, 0}, {400, 400}, {0, 400}, 400, 400);
    QVERIFY(path->reload());
    path->clearSelection();
    const PathVertexView corner = path->vertexList().first();
    path->press({corner.x, corner.y}, int(Qt::AltModifier), 0, 1);
    QCOMPARE(path->release({corner.x, corner.y}, int(Qt::AltModifier)),
             QStringLiteral("convert"));
    const drift::ShapeVertexView smooth = shapeVertices().first();
    QVERIFY(smooth.outX != 0.0 || smooth.outY != 0.0);
    QCOMPARE(smooth.mode, QStringLiteral("mirrored"));

    // Esc mid-drag: the shape is exactly as it was.
    const QList<drift::ShapeContourView> beforeDrag = state.shapeContoursAt(track, clip);
    const int undoDepth = state.undoIndex();
    const PathVertexView v0 = path->vertexList().first();
    const QPointF at(v0.x, v0.y);
    QCOMPARE(path->press(at, 0, 0, 1), QStringLiteral("vertex"));
    path->move(at + QPointF(60, 40), 0);
    QVERIFY(state.drag()->interacting());
    state.drag()->cancel();
    QCOMPARE(state.undoIndex(), undoDepth);
    QCOMPARE(state.shapeContoursAt(track, clip), beforeDrag);
    path->release(at, 0);
    path->detach();
}

void EditorStateTest::maskEditSessionMovesKeyframedRect()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.masking()->addShapeMask(0, 0, QStringLiteral("rectangle"), 0.5, 0.5, 0.2, 0.2);
    state.setRecordKeyframes(true);
    const auto restoreAutoKey = qScopeGuard([&state] { state.setRecordKeyframes(false); });
    state.setClipKeyframe(0, 0, QStringLiteral("mask.x"), 0.0, 0.2);
    state.setClipKeyframe(0, 0, QStringLiteral("mask.x"), 2.0, 0.8);
    state.setPlayheadSeconds(1.0);
    MaskEditSession *session = state.masking()->editSession();

    QVERIFY(session->begin(pinnedMaskClip(state).id, 1000, 1000));
    QCOMPARE(session->liveX(), 0.5);
    session->beginBody(0.5, 0.5);
    session->moveBody(0.6, 0.55, true);
    session->commit();

    const drift::Mask &mask = pinnedMaskClip(state).mask;
    QVERIFY(qAbs(mask.resolvedAt(drift::secondsToUs(1.0)).x - 0.6) < 1e-9);
    QVERIFY(qAbs(mask.valueAt(QStringLiteral("x"), 0) - 0.2) < 1e-9);
}

void EditorStateTest::maskEditSessionResizeFromCenter()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.masking()->addShapeMask(0, 0, QStringLiteral("rectangle"), 0.5, 0.5, 0.2, 0.2);
    MaskEditSession *session = state.masking()->editSession();
    const QString id = pinnedMaskClip(state).id;

    // Alt: the right grip moving 0.05 grows the width by 0.1 about the same centre.
    QVERIFY(session->begin(id, 1000, 1000));
    session->beginResize(1, 0, 0.6, 0.5);
    session->resize(0.65, 0.5, false, false, true);
    QVERIFY(qAbs(session->liveW() - 0.3) < 1e-9);
    QVERIFY(qAbs(session->liveX() - 0.5) < 1e-9);
    QVERIFY(qAbs(session->liveH() - 0.2) < 1e-9);
    // A corner grows both axes symmetrically, from the size the previous grab left.
    session->beginResize(1, 1, 0.6, 0.6);
    session->resize(0.65, 0.65, false, false, true);
    QVERIFY(qAbs(session->liveW() - 0.4) < 1e-9);
    QVERIFY(qAbs(session->liveH() - 0.3) < 1e-9);
    QVERIFY(qAbs(session->liveX() - 0.5) < 1e-9);
    QVERIFY(qAbs(session->liveY() - 0.5) < 1e-9);
    session->commit();
    QVERIFY(qAbs(pinnedMaskClip(state).mask.w - 0.4) < 1e-9);
}

void EditorStateTest::maskEditSessionResizeRotateAndSnap()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.masking()->addShapeMask(0, 0, QStringLiteral("rectangle"), 0.5, 0.5, 0.2, 0.2);
    MaskEditSession *session = state.masking()->editSession();
    const QString id = pinnedMaskClip(state).id;

    // The right edge grows; the left edge stays put.
    QVERIFY(session->begin(id, 1000, 1000));
    session->beginResize(1, 0, 0.6, 0.5);
    session->resize(0.7, 0.5, false);
    QVERIFY(qAbs(session->liveW() - 0.3) < 1e-9);
    QVERIFY(qAbs(session->liveX() - 0.55) < 1e-9);
    QVERIFY(qAbs(session->liveH() - 0.2) < 1e-9);
    session->commit();
    QVERIFY(qAbs(pinnedMaskClip(state).mask.w - 0.3) < 1e-9);

    // A corner with the aspect locked keeps the ratio.
    QVERIFY(session->begin(id, 1000, 1000));
    session->beginResize(1, 1, 0.7, 0.6);
    session->resize(0.8, 0.6, true);
    QVERIFY(qAbs(session->liveW() / session->liveH() - 0.3 / 0.2) < 1e-9);
    session->cancel();
    QVERIFY(qAbs(pinnedMaskClip(state).mask.w - 0.3) < 1e-9);

    // Straight above the centre is zero degrees, clockwise positive; Shift rounds to 15.
    QVERIFY(session->begin(id, 1000, 1000));
    session->rotate(0.65, 0.5, false);
    QVERIFY(qAbs(session->liveRotation() - 90.0) < 1e-9);
    session->rotate(0.55, 0.3, false);
    QVERIFY(qAbs(session->liveRotation()) < 1e-9);
    session->rotate(0.65, 0.4, false);
    QVERIFY(qAbs(session->liveRotation() - 45.0) < 1e-9);
    session->rotate(0.65, 0.35, true);
    QVERIFY(qAbs(std::fmod(session->liveRotation(), 15.0)) < 1e-9);
    session->commit();
    QVERIFY(std::abs(pinnedMaskClip(state).mask.rotation) > 1.0);

    // Body drag: edges and centre lines pull within 8 px; Ctrl bypasses.
    state.masking()->removeMask(drift::linkedMaskAdjustments(*state.project(), 0, 0).constFirst().trackIndex,
                                drift::linkedMaskAdjustments(*state.project(), 0, 0).constFirst().clipIndex);
    state.masking()->addShapeMask(0, 0, QStringLiteral("rectangle"), 0.5, 0.5, 0.2, 0.2);
    const QString id2 = pinnedMaskClip(state).id;
    QVERIFY(session->begin(id2, 1000, 1000));
    session->beginBody(0.5, 0.5);
    session->moveBody(0.504, 0.6, false);
    QVERIFY(qAbs(session->liveX() - 0.5) < 1e-9);
    QVERIFY(qAbs(session->liveY() - 0.6) < 1e-9);
    QCOMPARE(session->snapGuideX(), 0.5);
    QCOMPARE(session->snapGuideY(), 0.5);
    session->moveBody(0.504, 0.6, true);
    QVERIFY(qAbs(session->liveX() - 0.504) < 1e-9);
    QCOMPARE(session->snapGuideX(), -1.0);
    session->cancel();

    // Resize: the moving edge pulls to the frame edge, Ctrl bypasses, the locked corner snaps one axis.
    QVERIFY(session->begin(id2, 1000, 1000));
    session->beginResize(1, 0, 0.6, 0.5);
    session->resize(0.996, 0.5, false);
    QVERIFY(qAbs(session->liveW() - 0.6) < 1e-9);
    QVERIFY(qAbs(session->liveX() - 0.7) < 1e-9);
    QCOMPARE(session->snapGuideX(), 1.0);
    session->resize(0.996, 0.5, false, true);
    QVERIFY(qAbs(session->liveW() - 0.596) < 1e-9);
    QCOMPARE(session->snapGuideX(), -1.0);
    session->cancel();
    QVERIFY(session->begin(id2, 1000, 1000));
    session->beginResize(1, 1, 0.6, 0.6);
    session->resize(0.996, 0.9, true);
    QVERIFY(qAbs(session->liveW() - 0.6) < 1e-9);
    QVERIFY(qAbs(session->liveH() - 0.6) < 1e-9);
    QCOMPARE(session->snapGuideY(), -1.0);
    session->cancel();
}

void EditorStateTest::maskLockAspectPersistsAndGatesCornerResize()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.masking()->addShapeMask(0, 0, QStringLiteral("rectangle"), 0.5, 0.5, 0.3, 0.2);
    const drift::ClipRef ref = drift::linkedMaskAdjustments(*state.project(), 0, 0).constFirst();
    QVERIFY(!pinnedMaskClip(state).mask.lockAspect);
    QVERIFY(!QJsonDocument(state.project()->toJson()).toJson().contains("lockAspect"));

    state.masking()->setMaskProperty(ref.trackIndex, ref.clipIndex, QStringLiteral("lockAspect"), true);
    QVERIFY(pinnedMaskClip(state).mask.lockAspect);
    const QJsonObject json = state.project()->toJson();
    QVERIFY(QJsonDocument(json).toJson().contains("lockAspect"));
    const drift::Project loaded = drift::Project::fromJson(json).value();
    const drift::ClipRef lref = drift::linkedMaskAdjustments(loaded, 0, 0).constFirst();
    QVERIFY(loaded.tracks()[lref.trackIndex].clips[lref.clipIndex].mask.lockAspect);
    state.undo();
    QVERIFY(!pinnedMaskClip(state).mask.lockAspect);

    // The inspector edits a copy of clipAt's mask map and writes it back: the lock survives.
    state.masking()->setMaskProperty(ref.trackIndex, ref.clipIndex, QStringLiteral("lockAspect"), true);
    drift::MaskView mapped = state.clipMaskView(0, 0);
    QVERIFY(mapped.lockAspect);
    mapped.invert = true;
    state.setClipMask(0, 0, mapped);
    QVERIFY(pinnedMaskClip(state).mask.lockAspect);
    QVERIFY(pinnedMaskClip(state).mask.invert);
    state.undo();
    state.undo();
    QVERIFY(!pinnedMaskClip(state).mask.lockAspect);

    // The overlay passes lockAspect XOR Shift: a corner keeps the ratio only when that is true.
    MaskEditSession *session = state.masking()->editSession();
    const QString id = pinnedMaskClip(state).id;
    QVERIFY(session->begin(id, 1000, 1000));
    session->beginResize(1, 1, 0.65, 0.6);
    session->resize(0.8, 0.62, false, true);
    QVERIFY(qAbs(session->liveW() / session->liveH() - 0.3 / 0.2) > 0.05);
    session->resize(0.8, 0.62, true, true);
    QVERIFY(qAbs(session->liveW() / session->liveH() - 0.3 / 0.2) < 1e-9);
    session->cancel();
}

void EditorStateTest::maskEditSessionNudgeAndBars()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.masking()->addShapeMask(0, 0, QStringLiteral("rectangle"), 0.5, 0.5, 0.2, 0.2);
    MaskEditSession *session = state.masking()->editSession();
    const QString id = pinnedMaskClip(state).id;

    session->nudge(id, 1, 0, false, 1000, 500);
    QVERIFY(qAbs(pinnedMaskClip(state).mask.x - 0.501) < 1e-9);
    session->nudge(id, 0, -1, true, 1000, 500);
    QVERIFY(qAbs(pinnedMaskClip(state).mask.y - 0.48) < 1e-9);
    QVERIFY(!session->active());

    state.masking()->addShapeMask(0, 0, QStringLiteral("rectangle"), 0.5, 0.5, 0.2, 0.2);
    drift::Clip &barsClip = pinnedMaskClip(state);
    barsClip.mask.shape = drift::MaskShape::Bars;
    QVERIFY(session->begin(barsClip.id, 1000, 500));
    session->setBarsHeight(5.0);
    QCOMPARE(session->liveH(), 2.0);
    session->setBarsHeight(0.3);
    session->commit();
    QVERIFY(qAbs(pinnedMaskClip(state).mask.h - 0.3) < 1e-9);
}

// Inserting a vertex into the static shape also splits the same edge in every shape key, so a
// key with the old count keeps matching the static shape.
void EditorStateTest::maskingInsertPointUpdatesPathKeys()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.masking()->addPolygonMask(0, 0, QList<drift::MaskVertexView>{maskVertex(0.2, 0.2), maskVertex(0.8, 0.2),
                                                       maskVertex(0.5, 0.8)});
    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const int track = pinned.constFirst().trackIndex;
    const int clip = pinned.constFirst().clipIndex;
    state.masking()->setMaskPathAnimated(track, clip, true);
    state.setPlayheadSeconds(1.0);
    state.masking()->setMaskPathKey(track, clip, 1.0,
                                    QList<drift::MaskVertexView>{maskVertex(0.3, 0.2), maskVertex(0.9, 0.2),
                                                 maskVertex(0.6, 0.8)});
    state.insertMaskPoint(0, 0, 1, 0.5, 0.2);

    const drift::Mask &mask = state.project()->tracks().at(track).clips.at(clip).mask;
    QCOMPARE(mask.vertices.size(), 4);
    QCOMPARE(mask.pathKeys.size(), 2);
    for (auto it = mask.pathKeys.constBegin(); it != mask.pathKeys.constEnd(); ++it)
        QCOMPARE(it.value().size(), 4);
}

void EditorStateTest::maskingBrushPaintsAndErases()
{
    QImage image(200, 100, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::black);
    const QVector<QPointF> line{QPointF(20, 50), QPointF(180, 50)};

    drift::masking::paintBrushStroke(image, line, 10, 0.7, 1.0, false);
    QVERIFY(qGray(image.pixel(100, 50)) > 250);
    QCOMPARE(qGray(image.pixel(100, 5)), 0);

    drift::masking::paintBrushStroke(image, QVector<QPointF>{QPointF(100, 50)}, 10, 0.7, 1.0, true);
    QVERIFY(qGray(image.pixel(100, 50)) < 5);
}

void EditorStateTest::maskingBrushPressureScalesTheRadiusPerPoint()
{
    QCOMPARE(brushPressureScale(1.0, true), 1.0);
    QCOMPARE(brushPressureScale(0.0, true), 0.3);
    QCOMPARE(brushPressureScale(0.0, false), 1.0);

    QImage image(300, 100, QImage::Format_Grayscale8);
    image.fill(0);
    const QVector<QPointF> line{QPointF(30, 50), QPointF(270, 50)};
    drift::masking::paintBrushStroke(image, line, QVector<double>{4.0, 20.0}, 1.0, 1.0, false);
    QVERIFY(qGray(image.pixel(45, 50)) > 250);
    QCOMPARE(qGray(image.pixel(45, 40)), 0);
    QVERIFY(qGray(image.pixel(255, 35)) > 250);
    QVERIFY(qGray(image.pixel(150, 50)) > 250);
    QVERIFY(qGray(image.pixel(150, 40)) > 0);
}

void EditorStateTest::maskingStrokeBeginAddEndCommitsByClipId()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.selectClip(0, 0);
    MaskingController *masking = state.masking();
    const QString id = masking->clipIdAt(0, 0);
    QVERIFY(!id.isEmpty());

    QVERIFY(masking->strokeBegin(id, 100, 50, 400, 200, false));
    QVERIFY(masking->strokeActive());
    masking->strokeAdd(101, 50, 0.5);
    QCOMPARE(masking->previewStroke(-1)->points.size(), 1);
    masking->strokeAdd(200, 50, 0.5);
    masking->strokeAdd(300, 50, 1.0);
    const BrushPreviewStroke *live = masking->previewStroke(-1);
    QCOMPARE(live->points.size(), 3);
    QCOMPARE(live->points.at(1), QPointF(0.5, 0.25));
    QCOMPARE(live->pressures.at(1), 0.5);

    masking->strokeEnd();
    QVERIFY(!masking->strokeActive());
    QCOMPARE(masking->pendingStrokeCount(), 1);
    QVERIFY(masking->waitForBrushSaves());
    QCOMPARE(masking->pendingStrokeCount(), 0);

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const drift::Mask mask = state.project()->tracks().at(pinned.constFirst().trackIndex)
                                 .clips.at(pinned.constFirst().clipIndex).mask;
    QVERIFY(mask.isMedia());
    const QImage matte(mask.mediaPath);
    QVERIFY(!matte.isNull());
    QVERIFY(qGray(matte.pixel(matte.width() / 2, matte.height() / 4)) > 200);
    QCOMPARE(qGray(matte.pixel(matte.width() / 2, matte.height() * 3 / 4)), 0);
}

void EditorStateTest::maskingStrokeIgnoresNonMediaAndCancels()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.selectClip(0, 0);
    MaskingController *masking = state.masking();

    QVERIFY(!masking->strokeBegin(QStringLiteral("no-such-clip"), 1, 1, 100, 100, false));
    QVERIFY(!masking->strokeActive());

    const QString id = masking->clipIdAt(0, 0);
    QVERIFY(masking->strokeBegin(id, 10, 10, 100, 100, true));
    masking->strokeCancel();
    QVERIFY(!masking->strokeActive());
    masking->strokeEnd();
    QVERIFY(masking->waitForBrushSaves());
    QCOMPARE(drift::linkedMaskAdjustments(*state.project(), 0, 0).size(), 0);
    QCOMPARE(masking->pendingStrokeCount(), 0);
}

void EditorStateTest::maskingBrushStrokeCreatesAndUpdatesAMatte()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.selectClip(0, 0);

    const QList<QPointF> firstStroke{QPointF(0.2, 0.5), QPointF(0.8, 0.5)};
    state.masking()->brushStroke(0, 0, firstStroke, false);
    QVERIFY(state.masking()->waitForBrushSaves());

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const drift::Mask firstMask = state.project()->tracks().at(pinned.constFirst().trackIndex)
                                      .clips.at(pinned.constFirst().clipIndex).mask;
    QCOMPARE(firstMask.name, QStringLiteral("Brush"));
    QVERIFY(firstMask.isMedia());
    QVERIFY(firstMask.mediaPath.endsWith(QStringLiteral(".png")));
    QVERIFY(QFileInfo::exists(firstMask.mediaPath));
    QCOMPARE(state.masking()->maskTarget().kind,
             QStringLiteral("clip"));
    QCOMPARE(state.selectedClipData().adjustmentKind,
             QStringLiteral("mask"));

    state.masking()->brushStroke(0, 0, QList<QPointF>{QPointF(0.5, 0.2), QPointF(0.5, 0.8)}, false);
    QVERIFY(state.masking()->waitForBrushSaves());

    const QList<drift::ClipRef> afterSecond = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(afterSecond.size(), 1);
    const drift::Mask secondMask = state.project()->tracks().at(afterSecond.constFirst().trackIndex)
                                       .clips.at(afterSecond.constFirst().clipIndex).mask;
    QVERIFY(secondMask.mediaPath != firstMask.mediaPath);
    QVERIFY(QFileInfo::exists(secondMask.mediaPath));

    state.undo();
    const QList<drift::ClipRef> afterUndo = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(afterUndo.size(), 1);
    QCOMPARE(state.project()->tracks().at(afterUndo.constFirst().trackIndex)
                 .clips.at(afterUndo.constFirst().clipIndex).mask.mediaPath,
             firstMask.mediaPath);
}

void EditorStateTest::maskingBrushStrokesChainBeforeSaving()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.selectClip(0, 0);

    state.masking()->brushStroke(0, 0, QList<QPointF>{QPointF(0.2, 0.5), QPointF(0.4, 0.5)}, false);
    state.masking()->brushStroke(0, 0, QList<QPointF>{QPointF(0.8, 0.5), QPointF(0.9, 0.5)}, false);
    QVERIFY(state.masking()->waitForBrushSaves());

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    QCOMPARE(pinned.size(), 1);
    const drift::Mask mask = state.project()->tracks().at(pinned.constFirst().trackIndex)
                                 .clips.at(pinned.constFirst().clipIndex).mask;
    const QImage saved(mask.mediaPath);
    QVERIFY(!saved.isNull());
    const int y = saved.height() / 2;
    QVERIFY(qGray(saved.pixel(static_cast<int>(0.3 * saved.width()), y)) > 250);
    QVERIFY(qGray(saved.pixel(static_cast<int>(0.85 * saved.width()), y)) > 250);
}

// Vertices reach QML as {x, y} objects, not [x, y] pairs: a Repeater delegate's `modelData` does
// not index a nested array reliably, and the pair form left every vertex undefined and stacked in
// the corner. The pair form is still accepted on the way back in, for anything already sending it.
void EditorStateTest::freeformPointsCrossToQmlAsNamedFields()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    drift::MaskView freeform;
    freeform.shape = QStringLiteral("freeform");
    state.setClipMask(0, 0, freeform);

    const QVariantList points =
        drift::json::toVariant(state.clipAt(0, 0).mask).toMap()
            .value(QStringLiteral("points")).toList();
    QCOMPARE(points.size(), 4);
    const QVariantMap first = points.constFirst().toMap();
    QVERIFY2(first.contains(QStringLiteral("x")) && first.contains(QStringLiteral("y")),
             "a vertex must carry named fields QML can bind to");
    QCOMPARE(first.value(QStringLiteral("x")).toDouble(), 0.2);
    QCOMPARE(first.value(QStringLiteral("y")).toDouble(), 0.2);

    // Round-trips: handing the view straight back preserves the polygon.
    drift::MaskView edited = state.clipMaskView(0, 0);
    edited.points.clear();
    for (const QPointF &p : {QPointF(0.1, 0.1), QPointF(0.9, 0.1), QPointF(0.5, 0.9)}) {
        drift::MaskVertexView vertex;
        vertex.x = p.x();
        vertex.y = p.y();
        edited.points.append(vertex);
    }
    state.setClipMask(0, 0, edited);

    const QVariantList after =
        drift::json::toVariant(state.clipAt(0, 0).mask).toMap()
            .value(QStringLiteral("points")).toList();
    QCOMPARE(after.size(), 3);
    QCOMPARE(after.at(2).toMap().value(QStringLiteral("y")).toDouble(), 0.9);
}

// Deleting a clip must not silently promote its lane to a standalone adjustment, which would
// start applying the effect to the whole canvas.
void EditorStateTest::deletingAClipUnlinksRatherThanStrandsItsAdjustment()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    state.selectClip(0, 0);
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);

    state.selectClip(0, 0);
    state.deleteSelectedClip();

    // The adjustment survives — the effects are the user's work — but it is no longer pinned,
    // and it is still a lane, so it still only affects the track it was nested in.
    const drift::Track &lane = state.project()->tracks().at(1);
    QVERIFY(lane.isAdjustmentLane());
    QCOMPARE(lane.clips.size(), 1);
    QVERIFY(lane.clips.at(0).linkedClipId.isEmpty());
}

// Reordering a track takes its nested lanes with it, and deleting one takes them away.
void EditorStateTest::trackMovesAndDeletesCarryTheirAdjustmentLanes()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.addTrack(QStringLiteral("video")); // prepends, so the clip track is now index 1

    const int clipTrack = 1;
    state.selectClip(clipTrack, 0);
    state.addEffect(clipTrack, 0, QStringLiteral("adjust.contrast"));

    state.project()->ensureTrackIds();
    const QString parentId = state.project()->tracks().at(clipTrack).id;
    QCOMPARE(state.project()->tracks().size(), 3);
    QCOMPARE(state.project()->tracks().at(2).parentTrackId, parentId);

    // Move the parent to the top; its lane comes along and stays directly below it.
    state.moveTrack(clipTrack, 0);
    QCOMPARE(state.project()->tracks().at(0).id, parentId);
    QVERIFY(state.project()->tracks().at(1).isAdjustmentLane());
    QCOMPARE(state.project()->tracks().at(1).parentTrackId, parentId);

    // Deleting the parent takes the lane with it: a lane exists only to modify that track, so
    // leaving it would strand the effects and quietly widen what they apply to.
    state.removeTrack(0);
    QCOMPARE(state.project()->tracks().size(), 1);
    QVERIFY(!state.project()->tracks().at(0).isAdjustment());
}

// The timeline asks C++ for a row's height so the desktop panel, the track headers and the
// Android timeline cannot disagree. Two things it has to get right: an adjustment is a label, not
// a picture, and a nested lane has no row of its own.
void EditorStateTest::trackRowHeightsForAdjustmentsAndLanes()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.project()->ensureTrackIds();
    const QString videoTrackId = state.project()->tracks().at(0).id;

    TrackRowMetrics metrics;
    metrics.video = 65.0;
    metrics.audio = 50.0;
    metrics.text = 25.0;
    metrics.subtitle = 25.0;
    metrics.shape = 50.0;
    metrics.adjustment = 28.0;
    metrics.lane = 20.0;

    const int videoRow = state.trackRowHeight(0, metrics);
    QCOMPARE(videoRow, 65);

    // A standalone adjustment track is short: it shows the effects it carries and nothing else.
    state.addAdjustmentClip(0.0, 2.0);
    const int adjustmentIndex = state.project()->trackIndexById(videoTrackId) == 1 ? 0 : 1;
    QCOMPARE(state.trackRowHeight(adjustmentIndex, metrics), 28);

    // A nested lane takes no row, and its parent grows by exactly one lane's worth.
    AppController laned(&library);
    appendTwoVideoClips(*laned.project());
    laned.selectClip(0, 0);
    laned.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    const int parent = 0;
    const QList<int> lanes = drift::adjustmentLaneIndexes(*laned.project(), parent);
    QCOMPARE(lanes.size(), 1);
    QCOMPARE(laned.trackRowHeight(lanes.at(0), metrics), 0);
    QCOMPARE(laned.trackRowHeight(parent, metrics), 65 + 20);

    // A second lane adds another strip rather than scaling the row.
    laned.addAudioEffect(0, 0, QStringLiteral("space.autopan"));
    QCOMPARE(drift::adjustmentLaneIndexes(*laned.project(), parent).size(), 2);
    QCOMPARE(laned.trackRowHeight(parent, metrics), 65 + 40);

    // The default metrics are usable heights rather than collapsing the row to nothing.
    QVERIFY(laned.trackRowHeight(parent, TrackRowMetrics{}) > 0);
}

void EditorStateTest::collapsedLanesAndEmptyLaneCleanup()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.addEffect(0, 0, QStringLiteral("adjust.contrast"));
    state.addAudioEffect(0, 0, QStringLiteral("space.autopan"));
    TrackRowMetrics metrics;
    metrics.video = 65.0;
    metrics.lane = 20.0;
    metrics.ribbon = 3.0;
    QCOMPARE(state.trackRowHeight(0, metrics), 105);

    const QList<int> lanes = drift::adjustmentLaneIndexes(*state.project(), 0);
    QCOMPARE(lanes.size(), 2);
    QCOMPARE(state.adjustmentLaneKind(lanes.at(0)), QStringLiteral("videoEffects"));
    QCOMPARE(state.adjustmentLaneKind(lanes.at(1)), QStringLiteral("audioEffects"));
    QCOMPARE(state.adjustmentLaneKind(0), QString());
    const QList<AdjustmentLaneView> spans = state.adjustmentLaneSpans(0);
    QCOMPARE(spans.size(), 2);
    QCOMPARE(spans.at(0).laneIndex, lanes.at(0));
    QCOMPARE(spans.at(0).spans.size(), 1);

    const int undoCount = state.m_undoStack.count();
    state.setTrackLanesCollapsed(0, true);
    QCOMPARE(state.m_undoStack.count(), undoCount);
    QCOMPARE(state.trackRowHeight(0, metrics), 65 + 6);
    QVERIFY(state.tracks().at(0).lanesCollapsed);

    AppController reopened(&library);
    QVERIFY(reopened.applyProjectJson(state.serializeProjectJson()));
    QVERIFY(reopened.project()->tracks().at(0).lanesCollapsed);
    QCOMPARE(reopened.trackRowHeight(0, metrics), 65 + 6);

    state.setTrackLanesCollapsed(0, true);
    state.addEffect(0, 1, QStringLiteral("adjust.contrast"));
    QVERIFY(!state.project()->tracks().at(0).lanesCollapsed);
}

void EditorStateTest::emptyLaneRemovedWithLastClip()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.addAudioEffect(0, 0, QStringLiteral("space.autopan"));
    const int tracksBefore = state.project()->tracks().size();
    const QList<int> lanes = drift::adjustmentLaneIndexes(*state.project(), 0);
    QCOMPARE(lanes.size(), 1);

    state.selectClip(lanes.at(0), 0);
    state.deleteSelectedClip();
    QCOMPARE(state.project()->tracks().size(), tracksBefore - 1);
    QCOMPARE(drift::adjustmentLaneIndexes(*state.project(), 0).size(), 0);

    state.undo();
    QCOMPARE(state.project()->tracks().size(), tracksBefore);
    QCOMPARE(drift::adjustmentLaneIndexes(*state.project(), 0).size(), 1);
}

// The two placements are the whole point of the feature: a standalone adjustment applies to
// everything composited below it, a nested one only to the track it sits in. Dragging between
// them is how you switch, and it is a one-way door in neither direction.
void EditorStateTest::adjustmentMovesBetweenStandaloneAndNested()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.project()->ensureTrackIds();
    const QString videoTrackId = state.project()->tracks().at(0).id;

    // A free-standing adjustment gets a track of its own, above the video track.
    state.addAdjustmentClip(0.0, 2.0);
    QCOMPARE(state.project()->tracks().size(), 2);
    const int standalone = state.project()->trackIndexById(videoTrackId) == 1 ? 0 : 1;
    QVERIFY(state.project()->tracks().at(standalone).isAdjustment());
    QVERIFY(!state.project()->tracks().at(standalone).isAdjustmentLane());

    // Drag it onto the video track: it becomes a lane nested in that track, and the track it
    // came from is dropped rather than left behind as an empty row.
    state.moveAdjustmentToLane(standalone, 0, state.project()->trackIndexById(videoTrackId), 1.0);
    QCOMPARE(state.project()->tracks().size(), 2);
    const int videoIndex = state.project()->trackIndexById(videoTrackId);
    QVERIFY(videoIndex >= 0);
    const QList<int> lanes = drift::adjustmentLaneIndexes(*state.project(), videoIndex);
    QCOMPARE(lanes.size(), 1);
    const drift::Track &lane = state.project()->tracks().at(lanes.at(0));
    QCOMPARE(lane.clips.size(), 1);
    QCOMPARE(lane.parentTrackId, videoTrackId);
    // The drag also carried it along the timeline.
    QCOMPARE(lane.clips.at(0).timelineStart, drift::secondsToUs(1.0));
    // Re-scoping breaks any pin: it now belongs to a track, not to a clip.
    QVERIFY(lane.clips.at(0).linkedClipId.isEmpty());

    // Drag it back out: a track of its own again, and the emptied lane goes away.
    state.moveAdjustmentToOwnTrack(lanes.at(0), 0, 3.0);
    QCOMPARE(state.project()->tracks().size(), 2);
    int nowStandalone = -1;
    for (int i = 0; i < state.project()->tracks().size(); ++i) {
        const drift::Track &track = state.project()->tracks().at(i);
        QVERIFY(!track.isAdjustmentLane());
        if (track.isAdjustment())
            nowStandalone = i;
    }
    QVERIFY(nowStandalone >= 0);
    // Above the track it was nested in, not below it. A lane is stored below its parent, so
    // detaching at the lane's own index would land the new track under the one it came from —
    // where a canvas-snapshot adjustment no longer affects it at all.
    QVERIFY2(nowStandalone < state.project()->trackIndexById(videoTrackId),
             "a detached adjustment must sit above the track it was nested in");
    QCOMPARE(state.project()->tracks().at(nowStandalone).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(nowStandalone).clips.at(0).timelineStart,
             drift::secondsToUs(3.0));

    // Both moves are ordinary undoable edits.
    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(drift::adjustmentLaneIndexes(*state.project(),
                                          state.project()->trackIndexById(videoTrackId)).size(), 1);
}

// Two adjustments of the same kind overlapping in time cannot share a lane, so a second one
// appears — but only then.
void EditorStateTest::overlappingAdjustmentsGetASecondLane()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.project()->ensureTrackIds();
    const QString videoTrackId = state.project()->tracks().at(0).id;
    const int videoIndex = 0;

    // Both clips on the track take an effect. They do not overlap, so one lane holds both.
    state.addEffect(videoIndex, 0, QStringLiteral("adjust.contrast"));
    state.addEffect(state.project()->trackIndexById(videoTrackId), 1,
                    QStringLiteral("adjust.contrast"));
    int parent = state.project()->trackIndexById(videoTrackId);
    QCOMPARE(drift::adjustmentLaneIndexes(*state.project(), parent).size(), 1);
    QCOMPARE(state.project()->tracks().at(
                 drift::adjustmentLaneIndexes(*state.project(), parent).at(0)).clips.size(), 2);

    // An audio stack is a different kind, so it gets its own lane rather than sharing.
    state.addAudioEffect(state.project()->trackIndexById(videoTrackId), 0,
                         QStringLiteral("space.autopan"));
    parent = state.project()->trackIndexById(videoTrackId);
    const QList<int> lanes = drift::adjustmentLaneIndexes(*state.project(), parent);
    QCOMPARE(lanes.size(), 2);

    // Each lane holds one kind.
    for (const int laneIndex : lanes) {
        const drift::Track &lane = state.project()->tracks().at(laneIndex);
        QVERIFY(!lane.clips.isEmpty());
        const drift::AdjustmentKind kind = lane.clips.at(0).adjustmentKind;
        for (const drift::Clip &clip : lane.clips)
            QCOMPARE(clip.adjustmentKind, kind);
    }
}

// A v3 project loads into the new shape: adjustment clips become their own tracks, and per-clip
// effects become adjustments pinned to those clips.
void EditorStateTest::projectV3MigratesEffectsOntoAdjustmentLanes()
{
    drift::Project legacy;
    legacy.tracks().clear();

    drift::Track video;
    video.type = drift::TrackType::Video;

    drift::Clip clip;
    clip.id = QStringLiteral("legacy-clip");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcOut = clip.timelineDuration;
    drift::Effect fx;
    fx.catalogId = QStringLiteral("adjust.contrast");
    fx.name = QStringLiteral("eq");
    clip.effects.append(fx);
    drift::Effect afx;
    afx.catalogId = QStringLiteral("space.autopan");
    clip.audioEffects.append(afx);
    video.clips.append(clip);

    drift::Clip legacyAdjustment;
    legacyAdjustment.id = QStringLiteral("legacy-adjustment");
    legacyAdjustment.type = drift::ClipType::Adjustment;
    legacyAdjustment.timelineStart = drift::secondsToUs(6.0);
    legacyAdjustment.timelineDuration = drift::secondsToUs(2.0);
    video.clips.append(legacyAdjustment);

    legacy.tracks().append(video);

    // Write it out as a v3 document, which is what an existing project on disk looks like.
    QJsonObject json = legacy.toJson();
    json.insert(QStringLiteral("version"), 3);

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    // The legacy adjustment was lifted onto a standalone track directly above the video track it
    // was sharing, which is the z-position it already had.
    int mediaTrack = -1;
    int standalone = -1;
    QList<int> lanes;
    for (int i = 0; i < loaded.tracks().size(); ++i) {
        const drift::Track &track = loaded.tracks().at(i);
        QVERIFY(!track.id.isEmpty());
        if (!track.isAdjustment())
            mediaTrack = i;
        else if (track.isAdjustmentLane())
            lanes.append(i);
        else
            standalone = i;
    }
    QVERIFY(mediaTrack >= 0);
    QVERIFY(standalone >= 0);
    QCOMPARE(loaded.tracks().at(standalone).clips.size(), 1);
    QCOMPARE(loaded.tracks().at(standalone).clips.at(0).id, QStringLiteral("legacy-adjustment"));
    QVERIFY(standalone < mediaTrack);

    // The clip's own stacks moved onto adjustments pinned to it, one lane per kind.
    const drift::Clip &migrated = loaded.tracks().at(mediaTrack).clips.at(0);
    QCOMPARE(migrated.id, QStringLiteral("legacy-clip"));
    QVERIFY(migrated.effects.isEmpty());
    QVERIFY(migrated.audioEffects.isEmpty());
    QCOMPARE(lanes.size(), 2);

    bool foundVideo = false;
    bool foundAudio = false;
    for (const int laneIndex : lanes) {
        const drift::Track &lane = loaded.tracks().at(laneIndex);
        QCOMPARE(lane.parentTrackId, loaded.tracks().at(mediaTrack).id);
        QCOMPARE(lane.clips.size(), 1);
        const drift::Clip &adjustment = lane.clips.at(0);
        QCOMPARE(adjustment.linkedClipId, QStringLiteral("legacy-clip"));
        // Pinned, so effect keyframes measure from the same origin they always did.
        QCOMPARE(adjustment.timelineStart, migrated.timelineStart);
        QCOMPARE(adjustment.timelineDuration, migrated.timelineDuration);
        if (adjustment.adjustmentKind == drift::AdjustmentKind::VideoEffects) {
            foundVideo = true;
            QCOMPARE(adjustment.effects.size(), 1);
            QCOMPARE(adjustment.effects.at(0).catalogId, QStringLiteral("adjust.contrast"));
        } else if (adjustment.adjustmentKind == drift::AdjustmentKind::AudioEffects) {
            foundAudio = true;
            QCOMPARE(adjustment.audioEffects.size(), 1);
            QCOMPARE(adjustment.audioEffects.at(0).catalogId, QStringLiteral("space.autopan"));
        }
    }
    QVERIFY(foundVideo);
    QVERIFY(foundAudio);

    // Re-loading the migrated document is a no-op: the migration is not applied twice.
    const auto againParsed = drift::Project::fromJson(loaded.toJson());
    QVERIFY2(againParsed.has_value(), againParsed ? "" : qPrintable(againParsed.error()));
    const drift::Project again = *againParsed;
    QCOMPARE(again.tracks().size(), loaded.tracks().size());
}

void EditorStateTest::multiClipMoveLeftPreservesSelectionAndRelativeSpacing()
{
    AssetLibrary library;
    AppController state(&library);

    // Create 3 clips on track 0:
    // Clip 0 at 1.0s (duration 2.0s, spans 1.0..3.0s)
    // Clip 1 at 7.0s (duration 2.0s, spans 7.0..9.0s)
    // Clip 2 at 10.0s (duration 2.0s, spans 10.0..12.0s)
    state.addAdjustmentClip(1.0, 2.0);
    state.addAdjustmentClip(7.0, 2.0);
    state.addAdjustmentClip(10.0, 2.0);

    QCOMPARE(state.project()->tracks().at(0).clips.size(), 3);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(7.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(2).timelineStart, drift::secondsToUs(10.0));

    // Select Clip 1 and Clip 2
    state.selectClip(0, 1);
    state.addToSelection(0, 2);
    QCOMPARE(state.selection().size(), 2);
    QCOMPARE(state.selectionEarliestStartSeconds(), 7.0);

    // Move Clip 1 left from 7.0s to 5.0s (delta = -2.0s).
    // Clip 1 should move to 5.0s, Clip 2 should move to 8.0s.
    // Clip 0 (not in selection) must remain untouched at 1.0s.
    state.moveClip(0, 1, 5.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(5.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(2).timelineStart, drift::secondsToUs(8.0));

    // Select all 3 clips
    state.selectClip(0, 0);
    state.addToSelection(0, 1);
    state.addToSelection(0, 2);
    QCOMPARE(state.selection().size(), 3);
    QCOMPARE(state.selectionEarliestStartSeconds(), 1.0);

    // Move Clip 2 left from 8.0s to 7.0s (delta = -1.0s).
    // All 3 clips should move left together by 1.0s:
    // Clip 0: 1.0s -> 0.0s (reaches timeline start)
    // Clip 1: 5.0s -> 4.0s
    // Clip 2: 8.0s -> 7.0s
    state.moveClip(0, 2, 7.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(0.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(4.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(2).timelineStart, drift::secondsToUs(7.0));
    QCOMPARE(state.selectionEarliestStartSeconds(), 0.0);

    // Test undo/redo
    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(5.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(2).timelineStart, drift::secondsToUs(8.0));
    state.redo();
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(0.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(4.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(2).timelineStart, drift::secondsToUs(7.0));

    // Now try to move Clip 1 left from 4.0s to 2.0s (delta = -2.0s).
    // Since earliest clip (Clip 0) is already at 0.0s, the group delta is clamped to 0.
    // All clips stay at their current positions (0.0s, 4.0s, 7.0s).
    // None should collapse or overlap!
    state.moveClip(0, 1, 2.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(0.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(4.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(2).timelineStart, drift::secondsToUs(7.0));
    QCOMPARE(state.selectionEarliestStartSeconds(), 0.0);
}

void EditorStateTest::multiClipMoveCrossTracks()
{
    AssetLibrary library;
    AppController state(&library);

    // Two adjustment clips, which land together on an auto-created adjustment track:
    // Clip 0: start 2.0s, dur 2.0s
    // Clip 1: start 6.0s, dur 2.0s
    state.addAdjustmentClipAt(-1, 2.0, 2.0);
    state.addAdjustmentClipAt(-1, 6.0, 2.0);

    // A second adjustment track to drag them onto. It prepends, so the clips are now on Track 1
    // and the empty destination is Track 0.
    state.addAdjustmentTrack(QStringLiteral("videoEffects"));
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 0);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 2);

    // Select both clips on Track 1
    state.selectClip(1, 0);
    state.addToSelection(1, 1);
    QCOMPARE(state.selection().size(), 2);

    // Drag both clips from Track 1 up to Track 0, shifting right by 1.0s (start 2.0 -> 3.0)
    state.moveClipToTrack(1, 0, 0, 3.0);

    // Verify both clips moved to Track 0
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 0);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(3.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(7.0));

    // Verify selection follows to Track 0
    QCOMPARE(state.selection().size(), 2);
    QCOMPARE(state.selection().at(0).track, 0);
    QCOMPARE(state.selection().at(1).track, 0);

    // Undo restores to Track 1
    state.undo();
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 0);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(1).timelineStart, drift::secondsToUs(6.0));

    // Redo puts both back on Track 0
    state.redo();
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 0);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(3.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(7.0));
}

void EditorStateTest::multiClipMoveCrossTracksWithLinkedPartners()
{
    AssetLibrary library;
    AppController state(&library);

    // Track 0: Video (default)
    // Track 1: Audio
    // Track 2: Video
    state.addTrack(QStringLiteral("audio"));
    state.addTrack(QStringLiteral("video"));
    QCOMPARE(state.project()->tracks().size(), 3);

    // Build 2 video clips on Track 0, each with a linked audio companion on Track 1
    drift::Clip v1;
    v1.id = QStringLiteral("v1");
    v1.linkId = QStringLiteral("link-1");
    v1.type = drift::ClipType::Video;
    v1.timelineStart = drift::secondsToUs(2.0);
    v1.timelineDuration = drift::secondsToUs(2.0);
    state.project()->tracks()[0].clips.append(v1);

    drift::Clip a1;
    a1.id = QStringLiteral("a1");
    a1.linkId = QStringLiteral("link-1");
    a1.type = drift::ClipType::Audio;
    a1.timelineStart = drift::secondsToUs(2.0);
    a1.timelineDuration = drift::secondsToUs(2.0);
    state.project()->tracks()[1].clips.append(a1);

    drift::Clip v2;
    v2.id = QStringLiteral("v2");
    v2.linkId = QStringLiteral("link-2");
    v2.type = drift::ClipType::Video;
    v2.timelineStart = drift::secondsToUs(6.0);
    v2.timelineDuration = drift::secondsToUs(2.0);
    state.project()->tracks()[0].clips.append(v2);

    drift::Clip a2;
    a2.id = QStringLiteral("a2");
    a2.linkId = QStringLiteral("link-2");
    a2.type = drift::ClipType::Audio;
    a2.timelineStart = drift::secondsToUs(6.0);
    a2.timelineDuration = drift::secondsToUs(2.0);
    state.project()->tracks()[1].clips.append(a2);

    // Select v1 and v2 on Track 0 (which brings their linked companions into selection)
    state.selectClip(0, 0);
    state.addToSelection(0, 1);
    // Selection should now have all 4 clips (2 video on Track 0, 2 audio on Track 1)
    QCOMPARE(state.selection().size(), 4);

    // Drag from Track 0 to Track 2, moving start 2.0 -> 3.0s (+1.0s)
    state.moveClipToTrack(0, 0, 2, 3.0);

    // Verify video clips moved to Track 2, while audio companions STAYED on Track 1
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 0);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(2).clips.size(), 2);

    // Video clips on Track 2 at 3.0s and 7.0s
    QCOMPARE(state.project()->tracks().at(2).clips.at(0).timelineStart, drift::secondsToUs(3.0));
    QCOMPARE(state.project()->tracks().at(2).clips.at(1).timelineStart, drift::secondsToUs(7.0));

    // Audio companions on Track 1 at 3.0s and 7.0s
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(3.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(1).timelineStart, drift::secondsToUs(7.0));

    // Selection has 4 clips across Track 2 and Track 1
    QCOMPARE(state.selection().size(), 4);

    // Test Undo
    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(2).clips.size(), 0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(6.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(1).timelineStart, drift::secondsToUs(6.0));

    // Test Redo
    state.redo();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 0);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(2).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(2).clips.at(0).timelineStart, drift::secondsToUs(3.0));
    QCOMPARE(state.project()->tracks().at(2).clips.at(1).timelineStart, drift::secondsToUs(7.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(3.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(1).timelineStart, drift::secondsToUs(7.0));
}

// Dropping a clip into an insertion slot opens a typed track. Undo restores both the track list
// and the clip position.
void EditorStateTest::moveClipToNewTrackIsOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);

    // addTrack prepends: Track 0: Audio, Track 1: Video (default)
    state.addTrack(QStringLiteral("audio"));
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(0).type, drift::TrackType::Audio);

    drift::Clip a1;
    a1.id = QStringLiteral("a1");
    a1.type = drift::ClipType::Audio;
    a1.timelineStart = drift::secondsToUs(1.0);
    a1.timelineDuration = drift::secondsToUs(2.0);
    state.project()->tracks()[0].clips.append(a1);

    drift::Clip v1;
    v1.id = QStringLiteral("v1");
    v1.type = drift::ClipType::Video;
    v1.timelineStart = drift::secondsToUs(2.0);
    v1.timelineDuration = drift::secondsToUs(2.0);
    state.project()->tracks()[1].clips.append(v1);

    // Below the bottom row: a video track appended under the video one.
    state.selectClip(1, 0);
    state.moveClipToNewTrack(1, 0, 2, 5.0);
    QCOMPARE(state.project()->tracks().size(), 3);
    QCOMPARE(state.project()->tracks().at(2).type, drift::TrackType::Video);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 0);
    QCOMPARE(state.project()->tracks().at(2).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(2).clips.at(0).id, QStringLiteral("v1"));
    QCOMPARE(state.project()->tracks().at(2).clips.at(0).timelineStart, drift::secondsToUs(5.0));
    QCOMPARE(state.selection().size(), 1);
    QCOMPARE(state.selection().constFirst().track, 2);

    state.undo();
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(2.0));

    state.redo();
    QCOMPARE(state.project()->tracks().size(), 3);
    QCOMPARE(state.project()->tracks().at(2).clips.size(), 1);
    state.undo();

    // Above the top row: the new track takes index 0 and every existing row moves down one, so the
    // source has to be found at its shifted index.
    state.selectClip(0, 0);
    state.moveClipToNewTrack(0, 0, 0, 1.0);
    QCOMPARE(state.project()->tracks().size(), 3);
    QCOMPARE(state.project()->tracks().at(0).type, drift::TrackType::Audio);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).id, QStringLiteral("a1"));
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 0); // the old audio row, now empty
    QCOMPARE(state.project()->tracks().at(2).clips.at(0).id, QStringLiteral("v1")); // pushed down
    QCOMPARE(state.selection().constFirst().track, 0);

    state.undo();
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).id, QStringLiteral("a1"));

    // Between two rows: the new track lands at index 1 and the video row below it shifts to 2.
    state.selectClip(1, 0);
    state.moveClipToNewTrack(1, 0, 1, 3.0);
    QCOMPARE(state.project()->tracks().size(), 3);
    QCOMPARE(state.project()->tracks().at(1).type, drift::TrackType::Video);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).id, QStringLiteral("a1"));
    QCOMPARE(state.project()->tracks().at(1).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).id, QStringLiteral("v1"));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(3.0));
    QCOMPARE(state.project()->tracks().at(2).clips.size(), 0);

    state.undo();
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).id, QStringLiteral("v1"));

    state.setTrackLocked(1, true);
    state.moveClipToNewTrack(1, 0, 2, 4.0);
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(2.0));
}

// A linked audio partner keeps its own track and only shifts in time, so a locked partner track
// refuses the whole move. The inserted track, the clip and the selection all have to come back,
// and the refusal has to say so rather than looking like a dropped drag.
void EditorStateTest::moveClipToNewTrackRefusedByLockedPartnerReportsIt()
{
    AssetLibrary library;
    AppController state(&library);

    // addTrack prepends: Track 0: Audio, Track 1: Video (default)
    state.addTrack(QStringLiteral("audio"));
    const QString linkId = QStringLiteral("pair");

    drift::Clip a1;
    a1.id = QStringLiteral("a1");
    a1.type = drift::ClipType::Audio;
    a1.linkId = linkId;
    a1.timelineStart = drift::secondsToUs(1.0);
    a1.timelineDuration = drift::secondsToUs(2.0);
    state.project()->tracks()[0].clips.append(a1);

    drift::Clip v1;
    v1.id = QStringLiteral("v1");
    v1.type = drift::ClipType::Video;
    v1.linkId = linkId;
    v1.timelineStart = drift::secondsToUs(2.0);
    v1.timelineDuration = drift::secondsToUs(2.0);
    state.project()->tracks()[1].clips.append(v1);

    state.setTrackLocked(0, true);
    // selectClip takes the linked audio partner with it, so the selection spans both tracks.
    state.selectClip(1, 0);
    const QList<ClipRefView> selectionBefore = state.selection();
    QCOMPARE(selectionBefore.size(), 2);
    const QString before = state.project()->contentHash();

    state.moveClipToNewTrack(1, 0, 2, 5.0);

    QCOMPARE(state.project()->contentHash(), before);
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(state.lastMessage(), QStringLiteral("Track is locked"));
    // The selection was shifted for the inserted track, so it has to come back with the project.
    QCOMPARE(state.selection(), selectionBefore);

    // The refusal pushed nothing, so the top of the stack is still setTrackLocked: undoing it
    // unlocks the track and leaves both clips exactly where they were.
    state.undo();
    QVERIFY(!state.project()->tracks().at(0).locked);
    QCOMPARE(state.project()->tracks().size(), 2);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::secondsToUs(2.0));
}

void EditorStateTest::pasteAttributesToMultipleClips()
{
    AssetLibrary library;
    AppController state(&library);

    // Create 3 visual clips
    state.addTextClip(QStringLiteral("Source"), 0.0);
    state.addTextClip(QStringLiteral("Target1"), 4.0);
    state.addTextClip(QStringLiteral("Target2"), 8.0);

    const int track = state.selectedTrack();
    QVERIFY(track >= 0);

    // Set custom transform on clip 0 (Source)
    drift::Clip &sourceClip = state.project()->tracks()[track].clips[0];
    sourceClip.rotation.setKeyframe(0, 45.0);
    sourceClip.opacity.setKeyframe(0, 0.75);
    sourceClip.flipH = true;
    sourceClip.blendMode = drift::BlendMode::Screen;
    sourceClip.positionX.setKeyframe(0, 100.0);
    sourceClip.positionX.setKeyframe(sourceClip.timelineDuration, 200.0);

    // Copy clip 0
    state.selectClip(track, 0);
    state.copySelection();
    QVERIFY(state.canPasteAttributes());

    ClipboardAttributes summary = state.clipboardAttributes();
    QCOMPARE(summary.hasClip, true);
    QCOMPARE(summary.hasTransform, true);

    // Select target clips 1 and 2
    state.selectClip(track, 1);
    state.addToSelection(track, 2);
    QCOMPARE(state.selection().size(), 2);

    summary = state.clipboardAttributes();
    QCOMPARE(summary.targetClipCount, 2);

    // Initial check on Target1 and Target2: their flipH is false, blendMode is normal.
    // Copied out by value: pasteAttributes detaches the clip list, so references
    // taken here would dangle by the time the undo is checked below.
    const drift::Clip t1Before = state.project()->tracks().at(track).clips.at(1);
    const drift::Clip t2Before = state.project()->tracks().at(track).clips.at(2);
    QCOMPARE(t1Before.flipH, false);
    QCOMPARE(t2Before.flipH, false);
    QCOMPARE(t1Before.blendMode, drift::BlendMode::Normal);
    QCOMPARE(t2Before.blendMode, drift::BlendMode::Normal);

    // Paste attributes with transform only
    PasteAttributeOptions options;
    options.transform = true;
    state.pasteAttributes(options);

    // Verify both Target1 and Target2 received the transform
    const drift::Clip &t1After = state.project()->tracks().at(track).clips.at(1);
    const drift::Clip &t2After = state.project()->tracks().at(track).clips.at(2);
    QCOMPARE(t1After.flipH, true);
    QCOMPARE(t2After.flipH, true);
    QCOMPARE(t1After.blendMode, drift::BlendMode::Screen);
    QCOMPARE(t2After.blendMode, drift::BlendMode::Screen);
    QCOMPARE(t1After.positionX.keyframes().size(), 2);
    QCOMPARE(t2After.positionX.keyframes().size(), 2);

    // Verify single undo step restores BOTH targets at once!
    QVERIFY(state.undoAvailable());
    state.undo();

    const drift::Clip &t1Undone = state.project()->tracks().at(track).clips.at(1);
    const drift::Clip &t2Undone = state.project()->tracks().at(track).clips.at(2);
    QCOMPARE(t1Undone.flipH, false);
    QCOMPARE(t2Undone.flipH, false);
    QCOMPARE(t1Undone.blendMode, drift::BlendMode::Normal);
    QCOMPARE(t2Undone.blendMode, drift::BlendMode::Normal);
    QCOMPARE(t1Undone.positionX.keyframes().size(), t1Before.positionX.keyframes().size());
    QCOMPARE(t2Undone.positionX.keyframes().size(), t2Before.positionX.keyframes().size());

    // Redo restores them both
    QVERIFY(state.redoAvailable());
    state.redo();

    const drift::Clip &t1Redone = state.project()->tracks().at(track).clips.at(1);
    const drift::Clip &t2Redone = state.project()->tracks().at(track).clips.at(2);
    QCOMPARE(t1Redone.flipH, true);
    QCOMPARE(t2Redone.flipH, true);
}

// TimelineClipItem is a Repeater delegate over clipsModel() that declares `required property var
// model` and reads its clip through it. Required properties turn off the delegate's context
// object, so whether the roles still arrive is a property of QQmlDelegateModel rather than of
// anything in this repo — and getting it wrong renders every clip blank. Pinned here.
void EditorStateTest::clipsModelFeedsDelegateRequiredProperties()
{
    AssetLibrary library;
    TestController state(&library);
    appendTwoVideoClips(*state.project());
    state.notifyTracksChanged();

    auto *model = qobject_cast<QAbstractItemModel *>(state.clipsModel(0));
    QVERIFY(model);
    QCOMPARE(model->rowCount(), 2);

    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("clipsModel"), model);
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick
Item {
    id: probeRoot
    property var names: []
    property var starts: []
    Repeater {
        model: clipsModel
        delegate: Item {
            required property int index
            required property var model
            Component.onCompleted: {
                probeRoot.names[index] = model.name
                probeRoot.starts[index] = model.start
            }
        }
    }
}
)QML", QUrl());
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));

    const QVariantList names = root->property("names").toList();
    const QVariantList starts = root->property("starts").toList();
    QCOMPARE(names.size(), 2);
    QCOMPARE(names.at(0).toString(), QStringLiteral("Shot 0"));
    QCOMPARE(names.at(1).toString(), QStringLiteral("Shot 1"));
    QCOMPARE(starts.at(1).toDouble(), 2.0);
}

// The whole point of the model: moving one clip must not tell the others they changed, and must
// not name roles that did not move. A reset or a blanket dataChanged would re-run every
// delegate's filmstrip, waveform and fade-canvas bindings across the project.
void EditorStateTest::clipsModelNotifiesOnlyTheClipThatChanged()
{
    AssetLibrary library;
    TestController state(&library);
    appendTwoVideoClips(*state.project());
    state.notifyTracksChanged();

    auto *model = qobject_cast<QAbstractItemModel *>(state.clipsModel(0));
    QVERIFY(model);
    QSignalSpy dataSpy(model, &QAbstractItemModel::dataChanged);
    QSignalSpy resetSpy(model, &QAbstractItemModel::modelReset);

    state.project()->tracks()[0].clips[1].timelineStart = drift::secondsToUs(3.0);
    state.notifyTracksChanged();

    QCOMPARE(resetSpy.count(), 0);
    QCOMPARE(dataSpy.count(), 1);
    const QList<QVariant> args = dataSpy.takeFirst();
    QCOMPARE(args.at(0).toModelIndex().row(), 1);
    QCOMPARE(args.at(1).toModelIndex().row(), 1);
    const QList<int> roles = args.at(2).value<QList<int>>();
    QCOMPARE(roles, QList<int>{TimelineClipsModel::StartRole});
}

// Adding or removing a clip must leave every other delegate on the track standing.
void EditorStateTest::clipsModelInsertsAndRemovesWithoutReset()
{
    AssetLibrary library;
    TestController state(&library);
    appendTwoVideoClips(*state.project());
    state.notifyTracksChanged();

    auto *model = qobject_cast<QAbstractItemModel *>(state.clipsModel(0));
    QVERIFY(model);
    QSignalSpy resetSpy(model, &QAbstractItemModel::modelReset);
    QSignalSpy insertSpy(model, &QAbstractItemModel::rowsInserted);
    QSignalSpy removeSpy(model, &QAbstractItemModel::rowsRemoved);

    drift::Clip extra = state.project()->tracks().at(0).clips.at(0);
    extra.id = QStringLiteral("clip-mid");
    state.project()->tracks()[0].clips.insert(1, extra);
    state.notifyTracksChanged();
    QCOMPARE(resetSpy.count(), 0);
    QCOMPARE(insertSpy.count(), 1);
    QCOMPARE(insertSpy.at(0).at(1).toInt(), 1);
    QCOMPARE(model->rowCount(), 3);
    QCOMPARE(model->index(1, 0).data(TimelineClipsModel::ClipIdRole).toString(), QStringLiteral("clip-mid"));

    state.project()->tracks()[0].clips.removeAt(0);
    state.notifyTracksChanged();
    QCOMPARE(resetSpy.count(), 0);
    QCOMPARE(removeSpy.count(), 1);
    QCOMPARE(removeSpy.at(0).at(1).toInt(), 0);
    QCOMPARE(model->rowCount(), 2);
    QCOMPARE(model->index(0, 0).data(TimelineClipsModel::ClipIdRole).toString(), QStringLiteral("clip-mid"));

    // A reorder cannot be expressed as inserts and removes around fixed rows.
    auto &clips = state.project()->tracks()[0].clips;
    clips.swapItemsAt(0, 1);
    state.notifyTracksChanged();
    QCOMPARE(resetSpy.count(), 1);
}

// The fixed qualities are fractions of the project resolution once the panel fits it 1:1;
// "eighth" is the low-spec step below Quarter, and an unknown value leaves the setting alone.
void EditorStateTest::previewQualityEighthRendersAtOneEighth()
{
    AssetLibrary library;
    AppController state(&library);
    PlaybackEngine *playback = state.playback();
    playback->setPreviewRenderSize(state.project()->width(), state.project()->height());

    const QList<QPair<QString, double>> expected{
        {QStringLiteral("full"), 1.0},
        {QStringLiteral("half"), 0.5},
        {QStringLiteral("quarter"), 0.25},
        {QStringLiteral("eighth"), 0.125},
    };
    for (const auto &[quality, scale] : expected) {
        playback->setPreviewQuality(quality);
        QCOMPARE(playback->previewQuality(), quality);
        QCOMPARE(playback->previewRenderScale(), scale);
    }

    playback->setPreviewQuality(QStringLiteral("sixteenth"));
    QCOMPARE(playback->previewQuality(), QStringLiteral("eighth"));
}

// Tile and peak decoding would compete with the preview's decoders for the CPU, so playback
// holds both caches and pausing lets them catch up.
void EditorStateTest::playbackSuspendsThumbnailAndWaveformDecoding()
{
    AssetLibrary library;
    TestController state(&library);
    appendTwoVideoClips(*state.project());
    state.notifyTracksChanged();
    QVERIFY(!state.m_filmstripTiles.isSuspended());
    QVERIFY(!state.m_waveformBlocks.isSuspended());

    state.setPlaying(true);
    if (!state.playback()->isPlaying())
        QSKIP("Playback did not start in this environment");
    QVERIFY(state.m_filmstripTiles.isSuspended());
    QVERIFY(state.m_waveformBlocks.isSuspended());

    state.setPlaying(false);
    QVERIFY(!state.m_filmstripTiles.isSuspended());
    QVERIFY(!state.m_waveformBlocks.isSuspended());
}

// A track whose first clip starts late has a gap from 0, and closing it moves the whole track to
// the start of the timeline, keeping the spacing between its clips.
void EditorStateTest::closeGapBeforeFirstClipMovesTrackToStart()
{
    AssetLibrary library;
    TestController state(&library);
    appendTwoVideoClips(*state.project());
    auto &clips = state.project()->tracks()[0].clips;
    clips[0].timelineStart = drift::secondsToUs(1.5);
    clips[1].timelineStart = drift::secondsToUs(5.0);
    state.notifyTracksChanged();

    auto *model = qobject_cast<TimelineClipsModel *>(state.clipsModel(0));
    QVERIFY(model);
    QCOMPARE(model->decorations().gaps.size(), 2);
    QCOMPARE(model->decorations().gaps.at(0).start, 0.0);
    QCOMPARE(model->decorations().gaps.at(0).end, 1.5);
    QCOMPARE(model->decorations().gaps.at(1).start, 3.5);
    QCOMPARE(model->decorations().gaps.at(1).end, 5.0);

    state.closeGap(0, 0.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::TimeUs(0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(3.5));
    QCOMPARE(model->decorations().gaps.size(), 1);
    QCOMPARE(model->decorations().gaps.at(0).start, 2.0);

    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(1.5));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::secondsToUs(5.0));
}

namespace {
drift::Clip gapClip(const char *id, double start, double dur, drift::ClipType type = drift::ClipType::Video)
{
    drift::Clip clip;
    clip.id = QString::fromLatin1(id);
    clip.type = type;
    clip.timelineStart = drift::secondsToUs(start);
    clip.timelineDuration = drift::secondsToUs(dur);
    clip.srcOut = clip.timelineDuration;
    return clip;
}
double gapClipStart(const drift::Project &project, const char *id)
{
    for (const drift::Track &track : project.tracks())
        for (const drift::Clip &clip : track.clips)
            if (clip.id == QLatin1String(id))
                return drift::usToSeconds(clip.timelineStart);
    return -1;
}
} // namespace

// Music on an unlinked track keeps its timing against the video when the video's gap closes.
void EditorStateTest::closeGapOnAllTracksKeepsUnlinkedAudioInSync()
{
    AssetLibrary library;
    TestController state(&library);
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.number = 1;
    v1.clips = {gapClip("a", 0, 2), gapClip("b", 4, 2)};
    drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    a1.number = 1;
    a1.clips = {gapClip("m1", 0, 2, drift::ClipType::Audio), gapClip("m2", 4, 5, drift::ClipType::Audio)};
    state.project()->tracks() = {v1, a1};
    state.notifyTracksChanged();

    state.closeGapOnAllTracks(0, 2.0);
    QCOMPARE(gapClipStart(*state.project(), "b"), 2.0);
    QCOMPARE(gapClipStart(*state.project(), "m2"), 2.0);
    QCOMPARE(state.lastMessage(), QStringLiteral("Gap closed on 2 track(s)"));

    state.undo();
    QCOMPARE(gapClipStart(*state.project(), "b"), 4.0);
    QCOMPARE(gapClipStart(*state.project(), "m2"), 4.0);
}

void EditorStateTest::closeGapOnAllTracksReportsBlockedAndLockedTracks()
{
    AssetLibrary library;
    TestController state(&library);
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.number = 1;
    v1.clips = {gapClip("a", 0, 2), gapClip("b", 4, 2)};
    drift::Track a2{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    a2.number = 2;
    a2.clips = {gapClip("span", 1, 4, drift::ClipType::Audio), gapClip("tail", 7, 1, drift::ClipType::Audio)};
    drift::Track v2{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    v2.number = 2;
    v2.locked = true;
    v2.clips = {gapClip("held", 5, 1)};
    v1.id = QStringLiteral("t-v1");
    a2.id = QStringLiteral("t-a2");
    v2.id = QStringLiteral("t-v2");
    state.project()->tracks() = {v1, a2, v2};
    state.notifyTracksChanged();

    state.closeGapOnAllTracks(0, 2.0);
    QCOMPARE(gapClipStart(*state.project(), "b"), 2.0);
    QCOMPARE(gapClipStart(*state.project(), "tail"), 7.0);
    QCOMPARE(gapClipStart(*state.project(), "held"), 5.0);
    QCOMPARE(state.lastMessage(), QStringLiteral("Gap closed on 1 track(s). Not moved: Audio 2, Video 2"));
}

// 8.04 s is 8039999 us once truncated to microseconds; the clip ends at exactly 8040000.
void EditorStateTest::closeGapOnAllTracksFindsAClipEndingOnTheGapStart()
{
    AssetLibrary library;
    TestController state(&library);
    const auto clipUs = [](const char *id, drift::TimeUs start, drift::TimeUs dur, drift::ClipType type) {
        drift::Clip clip;
        clip.id = QString::fromLatin1(id);
        clip.type = type;
        clip.timelineStart = start;
        clip.timelineDuration = dur;
        clip.srcOut = dur;
        return clip;
    };
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.number = 1;
    v1.clips = {clipUs("a", 0, 8'040'000, drift::ClipType::Video),
                clipUs("b", 10'000'000, 2'000'000, drift::ClipType::Video)};
    drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    a1.number = 1;
    a1.clips = {clipUs("m", 10'000'000, 3'000'000, drift::ClipType::Audio)};
    state.project()->tracks() = {v1, a1};
    state.notifyTracksChanged();

    state.closeGapOnAllTracks(0, 8.04);
    QCOMPARE(state.lastMessage(), QStringLiteral("Gap closed on 2 track(s)"));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::TimeUs(8'040'000));
    QCOMPARE(state.project()->tracks().at(1).clips.at(0).timelineStart, drift::TimeUs(8'040'000));

    // Also from a millisecond-rounded copy of the end (an MCP reply): 8.04 -> same, 2.033 -> 2033333.
    state.undo();
    state.project()->tracks()[0].clips[0].timelineDuration = 2'033'333;
    state.project()->tracks()[0].clips[0].srcOut = 2'033'333;
    state.notifyTracksChanged();
    state.closeGapOnAllTracks(0, 2.033);
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).timelineStart, drift::TimeUs(2'033'333));
}

// The status line names tracks and clips; a refusal changes nothing and leaves no undo step.
void EditorStateTest::closeGapOnAllTracksRefusesWithNamesAndChangesNothing()
{
    AssetLibrary library;
    TestController state(&library);
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.number = 1;
    v1.clips = {gapClip("a", 0, 2), gapClip("b", 4, 2)};
    state.project()->tracks() = {v1};
    state.notifyTracksChanged();
    const int steps = int(state.undoHistory().size());
    const auto unchanged = [&] {
        QCOMPARE(gapClipStart(*state.project(), "b"), 4.0);
        QCOMPARE(int(state.undoHistory().size()), steps);
    };

    // Locked origin: the track's label, not "Track 0".
    state.project()->tracks()[0].locked = true;
    state.closeGapOnAllTracks(0, 2.0);
    QCOMPARE(state.lastMessage(), QStringLiteral("Video 1 is locked"));
    unchanged();
    state.project()->tracks()[0].locked = false;

    // A clip in the gap on the origin's own group: the clip's name, and the track's label.
    state.project()->tracks()[0].clips[1].name = QStringLiteral("Interview");
    state.project()->tracks()[0].clips[0].timelineDuration = drift::secondsToUs(3.0);
    state.project()->tracks()[0].clips[1].timelineStart = drift::secondsToUs(4.0);
    drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    a1.number = 1;
    drift::Clip over = gapClip("over", 1, 4, drift::ClipType::Audio);
    over.name = QStringLiteral("Voice");
    over.linkId = QStringLiteral("pair");
    a1.clips = {over};
    state.project()->tracks()[0].clips[0].linkId = QStringLiteral("pair");
    state.project()->tracks().append(a1);
    state.notifyTracksChanged();
    state.closeGapOnAllTracks(0, 3.0);
    QVERIFY2(state.lastMessage().contains(QStringLiteral("Voice")) || state.lastMessage().contains(QStringLiteral("Audio 1")),
             qPrintable(state.lastMessage()));
    QVERIFY(!state.lastMessage().contains(QStringLiteral("over")));
    QVERIFY(!state.lastMessage().contains(QStringLiteral("Track 0")));
    unchanged();

    // An adjustment track is never the origin (close_gaps refuses it too).
    drift::Track fx{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    fx.number = 1;
    fx.clips = {gapClip("g1", 0, 1, drift::ClipType::Adjustment), gapClip("g2", 3, 1, drift::ClipType::Adjustment)};
    state.project()->tracks().append(fx);
    state.notifyTracksChanged();
    state.closeGapOnAllTracks(int(state.project()->tracks().size()) - 1, 1.0);
    QVERIFY2(state.lastMessage().contains(QStringLiteral("adjustment track")), qPrintable(state.lastMessage()));
    QVERIFY(!state.lastMessage().contains(QStringLiteral("Track ")));
    unchanged();
}

void EditorStateTest::closeGapOnAllTracksActsOnOpenTimelineOnly()
{
    AssetLibrary library;
    TestController state(&library);
    appendTwoVideoClips(*state.project());
    state.notifyTracksChanged();
    state.newTimeline();
    QVERIFY(!state.activeSequenceId().isEmpty());
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.number = 1;
    v1.clips = {gapClip("ca", 0, 2), gapClip("cb", 4, 2)};
    drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    a1.number = 1;
    a1.clips = {gapClip("cm", 4, 3, drift::ClipType::Audio)};
    state.project()->tracks() = {v1, a1};
    state.notifyTracksChanged();

    state.closeGapOnAllTracks(0, 2.0);
    QCOMPARE(gapClipStart(*state.project(), "cb"), 2.0);
    QCOMPARE(gapClipStart(*state.project(), "cm"), 2.0);
    state.openSequence(QString());
    QCOMPARE(gapClipStart(*state.project(), "clip-0"), 0.0);
    QCOMPARE(gapClipStart(*state.project(), "clip-1"), 2.0);
}

void EditorStateTest::clipsModelDerivesGapsAndOverlaps()
{
    AssetLibrary library;
    TestController state(&library);
    appendTwoVideoClips(*state.project());
    state.project()->tracks()[0].clips[1].timelineStart = drift::secondsToUs(3.0);
    state.notifyTracksChanged();

    auto *model = qobject_cast<TimelineClipsModel *>(state.clipsModel(0));
    QVERIFY(model);
    QCOMPARE(model->decorations().gaps.size(), 1);
    QCOMPARE(model->decorations().gaps.at(0).start, 2.0);
    QCOMPARE(model->decorations().gaps.at(0).end, 3.0);
    QVERIFY(model->decorations().transitions.isEmpty());

    QSignalSpy decorationsSpy(model, &TimelineClipsModel::decorationsChanged);
    state.project()->tracks()[0].clips[1].timelineStart = drift::secondsToUs(1.5);
    state.notifyTracksChanged();
    QCOMPARE(decorationsSpy.count(), 1);
    QVERIFY(model->decorations().gaps.isEmpty());
    QCOMPARE(model->decorations().transitions.size(), 1);
    const TransitionRegion region = model->decorations().transitions.at(0);
    QCOMPARE(region.leftClip, 0);
    QCOMPARE(region.start, 1.5);
    QCOMPARE(region.end, 2.0);
    QVERIFY(!region.hasTransition);

    // An edit that leaves the decorations as they were must not re-announce them.
    state.project()->tracks()[0].clips[1].name = QStringLiteral("Renamed");
    state.notifyTracksChanged();
    QCOMPARE(decorationsSpy.count(), 1);
}

void EditorStateTest::timelineLayoutCullsTilesAndHits()
{
    using namespace timelinelayout;
    const QRectF rect = clipRect(2.0, 3.0, 100.0, 60.0, 1.5, 24.0);
    QCOMPARE(rect, QRectF(201.5, 1.5, 297.0, 57.0));
    // Floored to the minimum width at a low zoom.
    QCOMPARE(clipRect(0.0, 0.01, 10.0, 60.0, 1.5, 24.0).width(), 24.0);

    const Window window = contentWindow(1000.0, 800.0);
    QCOMPARE(window.left, 512.0);
    QCOMPARE(window.right, 2560.0);
    // Scrolling inside a chunk leaves the window alone.
    QCOMPARE(contentWindow(1100.0, 800.0), window);

    // A body 10 000 px wide showing source 10..20 s of a 100 s file: only tiles near the window.
    const TileGrid grid = tileGrid(0.0, 10000.0, 10.0, 20.0, 100.0, window);
    QVERIFY(grid.sourceMapped);
    QCOMPARE(grid.pxPerSourceSec, 1000.0);
    QCOMPARE(grid.stripOriginX, -10000.0);
    QCOMPARE(grid.firstTile, int(std::floor((512.0 + 10000.0) / 120.0)));
    QCOMPARE(grid.lastTile, int(std::floor((2560.0 + 10000.0) / 120.0)));
    QCOMPARE(frameForTile(grid, grid.firstTile, 100.0, 8), 0);
    // 0.12 s per tile rounds down past the finest level, which clamps.
    QCOMPARE(tileLevel(grid), -3);

    const Span span = waveformSpan(400.0, 5000.0, window);
    QCOMPARE(span.left, 112.0);
    QCOMPARE(span.width, 2048.0);

    const QRectF clip(100.0, 0.0, 200.0, 40.0);
    QCOMPARE(hitZone(clip, {200.0, 20.0}, 14.0, 10.0), Zone::Body);
    QCOMPARE(hitZone(clip, {105.0, 20.0}, 14.0, 10.0), Zone::Hover);
    QCOMPARE(hitZone(clip, {95.0, 20.0}, 14.0, 10.0), Zone::Hover);
    QCOMPARE(hitZone(clip, {80.0, 20.0}, 14.0, 10.0), Zone::None);

    QCOMPARE(volumeLineFraction(0.0), 0.0);
    QCOMPARE(volumeLineFraction(2.0), 1.0);
    QVERIFY(qAbs(volumeLineFraction(1.0) - 30.0 / 36.0) < 1e-9);
    QCOMPARE(volumeFromLineFraction(0.0), 0.0);
    QVERIFY(qAbs(volumeFromLineFraction(volumeLineFraction(0.5)) - 0.5) < 1e-9);
    QVERIFY(volumeFromLineFraction(1.0) > 1.99 && volumeFromLineFraction(1.0) <= 2.0);
}

// The QML overlay exists only for the clips that need trim handles: the selected ones.
void EditorStateTest::trackItemOverlaysFollowSelection()
{
    AssetLibrary library;
    TestController state(&library);
    appendTwoVideoClips(*state.project());
    state.notifyTracksChanged();

    TimelineViewState view;
    TimelineTrackItem item;
    item.setViewState(&view);
    item.setEditor(&state);
    item.setClipsModel(state.clipsModel(0));
    item.setTrackIndex(0);

    QAbstractItemModel *active = item.activeClips();
    QCOMPARE(active->rowCount(), 0);

    state.selectClip(0, 1);
    QCOMPARE(active->rowCount(), 1);
    QCOMPARE(active->index(0, 0).data(ActiveClipsModel::SourceIndexRole).toInt(), 1);

    // A clip inserted ahead of it shifts the index the overlay addresses it by.
    QSignalSpy changed(active, &QAbstractItemModel::dataChanged);
    drift::Clip extra = state.project()->tracks().at(0).clips.at(0);
    extra.id = QStringLiteral("clip-head");
    state.project()->tracks()[0].clips.prepend(extra);
    state.notifyTracksChanged();
    QVERIFY(changed.count() > 0);
    QCOMPARE(active->rowCount(), 1);
    const QString activeId = active->index(0, 0).data(TimelineClipsModel::ClipIdRole).toString();
    const int sourceIndex = active->index(0, 0).data(ActiveClipsModel::SourceIndexRole).toInt();
    QCOMPARE(state.project()->tracks().at(0).clips.at(sourceIndex).id, activeId);
}

// The clips are drawn, not items, so a screen reader only finds them through the track item's
// accessible interface: one button per drawn clip, named and selectable like the old delegates.
void EditorStateTest::trackItemExposesDrawnClipsToAccessibility()
{
    struct PolishableTrackItem : TimelineTrackItem
    {
        using TimelineTrackItem::updatePolish;
    };

    TimelineTrackItem::installAccessibility();
    AssetLibrary library;
    TestController state(&library);
    appendTwoVideoClips(*state.project());
    state.notifyTracksChanged();

    TimelineViewState view;
    view.setPxPerSecond(100.0);
    view.setViewX(0.0);
    view.setViewW(1000.0);
    PolishableTrackItem item;
    item.setSize(QSizeF(1000.0, 40.0));
    item.setViewState(&view);
    item.setEditor(&state);
    item.setClipsModel(state.clipsModel(0));
    item.setTrackIndex(0);
    item.updatePolish();

    QAccessibleInterface *track = QAccessible::queryAccessibleInterface(&item);
    QVERIFY(track);
    QCOMPARE(track->childCount(), 2);
    QAccessibleInterface *second = track->child(1);
    QVERIFY(second);
    QCOMPARE(second->role(), QAccessible::Button);
    QCOMPARE(second->text(QAccessible::Name), QStringLiteral("Shot 1, track 1"));
    QCOMPARE(track->indexOfChild(second), 1);
    QVERIFY(!second->state().selected);

    QAccessibleActionInterface *action = second->actionInterface();
    QVERIFY(action);
    action->doAction(QAccessibleActionInterface::pressAction());
    QVERIFY(state.selectionContains(0, 1));
    QVERIFY(second->state().selected);
}

// tracks() is the panel's layout data and nothing more. Everything an inspector opens has to
// keep coming through clipAt(), which is the view the MCP tools and every inspector read.
void EditorStateTest::tracksCarriesLayoutOnlyWhileClipAtStaysFull()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());

    const TrackClipEntry layoutClip = state.tracks().at(0).clips.at(0);
    QCOMPARE(layoutClip.id, state.project()->tracks().at(0).clips.at(0).id);
    QVERIFY(layoutClip.adjustmentKind.isEmpty());

    const ClipView fullClip = state.clipAt(0, 0);
    QCOMPARE(fullClip.id, layoutClip.id);
    QVERIFY(!fullClip.stabilizeMode.isEmpty());
    QVERIFY(!fullClip.mask.shape.isEmpty());
    QVERIFY(!fullClip.animIn.kind.isEmpty());
}


// A follower pair behind the fixture's linked clip, so ripple has something to move on both tracks.
static void appendFollowerPair(drift::Project &project)
{
    for (int t = 0; t < 2; ++t) {
        drift::Clip follower = project.tracks().at(t).clips.at(0);
        follower.id = t == 0 ? QStringLiteral("follow-video") : QStringLiteral("follow-audio");
        follower.linkId = QStringLiteral("link-2");
        follower.timelineStart = drift::secondsToUs(4.0);
        follower.timelineDuration = drift::secondsToUs(2.0);
        follower.srcIn = 0;
        follower.srcOut = drift::secondsToUs(2.0);
        project.tracks()[t].clips.append(follower);
    }
}

void EditorStateTest::splitLeftKeepsLinkedAudioInSync()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    appendFollowerPair(*state.project());
    state.setRippleEnabled(true);

    state.splitClipLeftAt(0, 0, 1.0);
    const drift::Project &p = *state.project();
    for (int t = 0; t < 2; ++t) {
        const drift::Clip &kept = p.tracks().at(t).clips.at(0);
        QCOMPARE(kept.id, t == 0 ? QStringLiteral("clip-video") : QStringLiteral("clip-audio"));
        QCOMPARE(kept.timelineStart, 0);
        QCOMPARE(kept.timelineDuration, drift::secondsToUs(3.0));
        QCOMPARE(kept.srcIn, drift::secondsToUs(1.0));
        QCOMPARE(kept.linkId, QStringLiteral("link-1"));
        QCOMPARE(p.tracks().at(t).clips.at(1).timelineStart, drift::secondsToUs(3.0));
    }

    state.undo();
    for (int t = 0; t < 2; ++t) {
        QCOMPARE(state.project()->tracks().at(t).clips.at(0).timelineDuration, drift::secondsToUs(4.0));
        QCOMPARE(state.project()->tracks().at(t).clips.at(1).timelineStart, drift::secondsToUs(4.0));
    }
}

void EditorStateTest::splitRightKeepsLinkedAudioInSync()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    appendFollowerPair(*state.project());
    state.setRippleEnabled(true);

    state.splitClipRightAt(1, 0, 3.0);
    const drift::Project &p = *state.project();
    for (int t = 0; t < 2; ++t) {
        const drift::Clip &kept = p.tracks().at(t).clips.at(0);
        QCOMPARE(kept.timelineDuration, drift::secondsToUs(3.0));
        QCOMPARE(kept.srcOut, drift::secondsToUs(3.0));
        QCOMPARE(p.tracks().at(t).clips.at(1).timelineStart, drift::secondsToUs(3.0));
    }

    // Without ripple nothing behind the cut moves.
    state.undo();
    state.setRippleEnabled(false);
    state.splitClipRightAt(0, 0, 3.0);
    for (int t = 0; t < 2; ++t) {
        QCOMPARE(state.project()->tracks().at(t).clips.at(0).timelineDuration, drift::secondsToUs(3.0));
        QCOMPARE(state.project()->tracks().at(t).clips.at(1).timelineStart, drift::secondsToUs(4.0));
    }
}

// Ctrl suspends snapping on a trim: the preview and the commit both keep the raw edge.
void EditorStateTest::edgeTrimSnapCanBeSuspended()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    state.setSnapEnabled(true);
    state.setPlayheadSeconds(2.5);

    QCOMPARE(state.previewTrimRight(0, 0, 2.51).duration, 2.5);
    const TrimPreview raw = state.previewTrimRight(0, 0, 2.51, false);
    QVERIFY(qAbs(raw.duration - 2.51) < 1e-6);

    state.beginTrimGesture(0, 0, 1);
    state.commitTrim(0, 0, 1, 2.51, false);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineDuration, drift::secondsToUs(2.51));
}

// #249: dragging a clip edge with "Close gaps when trimming" on used to leave the gap behind.
void EditorStateTest::edgeTrimRipplesFollowers()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    appendFollowerPair(*state.project());
    state.setRippleEnabled(true);

    const TrimPreview preview = state.previewTrimRight(0, 0, 3.0);
    QCOMPARE(preview.rippleDelta, -1.0);
    QStringList previewIds = preview.rippleIds;
    previewIds.sort();
    QCOMPARE(previewIds, (QStringList{QStringLiteral("follow-audio"), QStringLiteral("follow-video")}));

    state.trimClipRight(0, 0, 3.0);
    for (int t = 0; t < 2; ++t) {
        QCOMPARE(state.project()->tracks().at(t).clips.at(0).timelineDuration, drift::secondsToUs(3.0));
        QCOMPARE(state.project()->tracks().at(t).clips.at(1).timelineStart, drift::secondsToUs(3.0));
    }

    // Extending pushes the followers back out instead of stopping at them.
    state.trimClipRight(0, 0, 4.0);
    for (int t = 0; t < 2; ++t) {
        QCOMPARE(state.project()->tracks().at(t).clips.at(0).timelineDuration, drift::secondsToUs(4.0));
        QCOMPARE(state.project()->tracks().at(t).clips.at(1).timelineStart, drift::secondsToUs(4.0));
    }

    // The left edge stays put and the clip's content slides under it.
    state.trimClipLeft(1, 0, 1.0);
    for (int t = 0; t < 2; ++t) {
        const drift::Clip &kept = state.project()->tracks().at(t).clips.at(0);
        QCOMPARE(kept.timelineStart, 0);
        QCOMPARE(kept.timelineDuration, drift::secondsToUs(3.0));
        QCOMPARE(kept.srcIn, drift::secondsToUs(1.0));
        QCOMPARE(state.project()->tracks().at(t).clips.at(1).timelineStart, drift::secondsToUs(3.0));
    }

    // Without ripple the trim leaves the gap, as before.
    AppController plain(&library);
    appendLinkedVideoAudioPair(*plain.project());
    appendFollowerPair(*plain.project());
    plain.setRippleEnabled(false);
    QVERIFY(plain.previewTrimRight(0, 0, 3.0).rippleIds.isEmpty());
    plain.trimClipRight(0, 0, 3.0);
    plain.trimClipLeft(0, 0, 1.0);
    for (int t = 0; t < 2; ++t) {
        QCOMPARE(plain.project()->tracks().at(t).clips.at(0).timelineStart, drift::secondsToUs(1.0));
        QCOMPARE(plain.project()->tracks().at(t).clips.at(1).timelineStart, drift::secondsToUs(4.0));
    }
}

// #60: the timeline's ripple delete closed each removed clip's range track by track, so a linked
// pair's followers moved once for the video range and again for the audio one.
static drift::Clip *clipWithId(drift::Project &project, const QString &id)
{
    for (drift::Track &track : project.tracks())
        for (drift::Clip &clip : track.clips)
            if (clip.id == id)
                return &clip;
    return nullptr;
}

void EditorStateTest::rippleDeleteMovesLinkedFollowersOnce()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    appendFollowerPair(*state.project());
    for (int t = 0; t < 2; ++t)
        state.project()->tracks()[t].clips[1].timelineStart = drift::secondsToUs(10.0);
    state.setRippleEnabled(true);

    state.selectClip(0, 0);
    state.deleteSelectedClip();
    const drift::Project &p = *state.project();
    for (int t = 0; t < 2; ++t) {
        QCOMPARE(p.tracks().at(t).clips.size(), 1);
        QCOMPARE(p.tracks().at(t).clips.at(0).timelineStart, drift::secondsToUs(6.0));
    }
    QVERIFY(state.lastMessageSeverity() != QLatin1String("warning"));

    state.undo();
    for (int t = 0; t < 2; ++t) {
        QCOMPARE(state.project()->tracks().at(t).clips.size(), 2);
        QCOMPARE(state.project()->tracks().at(t).clips.at(1).timelineStart, drift::secondsToUs(10.0));
    }
    state.redo();
    for (int t = 0; t < 2; ++t) {
        QCOMPARE(state.project()->tracks().at(t).clips.size(), 1);
        QCOMPARE(state.project()->tracks().at(t).clips.at(0).timelineStart, drift::secondsToUs(6.0));
    }
}

void EditorStateTest::rippleDeleteClosesOverlappingRangesByTheirUnion()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    drift::Project &project = *state.project();
    project.tracks().removeAt(1);
    drift::Clip &first = project.tracks()[0].clips[0];
    first.linkId.clear();
    drift::Clip second = first;
    second.id = QStringLiteral("second");
    second.timelineStart = drift::secondsToUs(2.0);
    drift::Clip later = first;
    later.id = QStringLiteral("later");
    later.timelineStart = drift::secondsToUs(10.0);
    project.tracks()[0].clips.append(second);
    project.tracks()[0].clips.append(later);
    state.setRippleEnabled(true);

    state.selectClip(0, 0);
    state.addToSelection(0, 1);
    state.deleteSelectedClip();
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    // [0,4) and [2,6) close as [0,6): 10 s - 6 s, not 10 s - 8 s.
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).timelineStart, drift::secondsToUs(4.0));
}

void EditorStateTest::rippleDeleteMovesTracksJoinedThroughAThirdTrack()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    appendFollowerPair(*state.project());
    drift::Project &project = *state.project();
    for (int t = 0; t < 2; ++t)
        project.tracks()[t].clips[1].timelineStart = drift::secondsToUs(6.0);
    // A second audio track, joined to the first (not to the video track) by a pair of its own, and
    // a clip after it that nothing links: the old close moved the partner but left this one behind.
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip bridge = project.tracks().at(1).clips.at(1);
    bridge.id = QStringLiteral("bridge");
    bridge.linkId = QStringLiteral("link-3");
    bridge.timelineStart = drift::secondsToUs(9.0);
    bridge.timelineDuration = drift::secondsToUs(1.0);
    bridge.srcOut = drift::secondsToUs(1.0);
    project.tracks()[1].clips.append(bridge);
    drift::Clip partner = bridge;
    partner.id = QStringLiteral("third-partner");
    drift::Clip loner = bridge;
    loner.id = QStringLiteral("third-loner");
    loner.linkId.clear();
    loner.timelineStart = drift::secondsToUs(11.0);
    project.tracks()[2].clips.append(partner);
    project.tracks()[2].clips.append(loner);
    state.setRippleEnabled(true);

    state.selectClip(0, 0);
    state.deleteSelectedClip();
    drift::Project &p = *state.project();
    QCOMPARE(clipWithId(p, QStringLiteral("follow-video"))->timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(clipWithId(p, QStringLiteral("follow-audio"))->timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(clipWithId(p, QStringLiteral("bridge"))->timelineStart, drift::secondsToUs(5.0));
    QCOMPARE(clipWithId(p, QStringLiteral("third-partner"))->timelineStart, drift::secondsToUs(5.0));
    QCOMPARE(clipWithId(p, QStringLiteral("third-loner"))->timelineStart, drift::secondsToUs(7.0));
}

// Where the agent's delete_clips refuses, the timeline still deletes, keeps the gap and says why.
void EditorStateTest::rippleDeleteKeepsTheGapWhenAClipIsInTheWay()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    appendFollowerPair(*state.project());
    drift::Project &project = *state.project();
    for (int t = 0; t < 2; ++t)
        project.tracks()[t].clips[1].timelineStart = drift::secondsToUs(6.0);
    // The audio half is shorter; an unlinked clip sits inside the rest of the video's range, away
    // from its edges (a clip at an edge keeps its part and the rest closes).
    drift::Clip &audio = project.tracks()[1].clips[0];
    audio.timelineDuration = drift::secondsToUs(2.0);
    audio.srcOut = drift::secondsToUs(2.0);
    audio.linkLoose = true;
    project.tracks()[0].clips[0].linkLoose = true;
    drift::Clip bed = audio;
    bed.id = QStringLiteral("bed");
    bed.name = QStringLiteral("Bed");
    bed.linkId.clear();
    bed.linkLoose = false;
    bed.timelineStart = drift::secondsToUs(2.5);
    bed.timelineDuration = drift::secondsToUs(1.0);
    bed.srcOut = drift::secondsToUs(1.0);
    project.tracks()[1].clips.insert(1, bed);
    state.setRippleEnabled(true);

    state.selectClip(0, 0);
    state.deleteSelectedClip();
    drift::Project &p = *state.project();
    QVERIFY(!clipWithId(p, QStringLiteral("clip-video")));
    QVERIFY(!clipWithId(p, QStringLiteral("clip-audio")));
    QCOMPARE(clipWithId(p, QStringLiteral("bed"))->timelineStart, drift::secondsToUs(2.5));
    QCOMPARE(clipWithId(p, QStringLiteral("follow-video"))->timelineStart, drift::secondsToUs(6.0));
    QCOMPARE(clipWithId(p, QStringLiteral("follow-audio"))->timelineStart, drift::secondsToUs(6.0));
    QCOMPARE(state.lastMessageSeverity(), QStringLiteral("warning"));
    QVERIFY(state.lastMessage().contains(QStringLiteral("Bed")));

    state.undo();
    QVERIFY(clipWithId(*state.project(), QStringLiteral("clip-video")));
    QVERIFY(clipWithId(*state.project(), QStringLiteral("clip-audio")));
}

void EditorStateTest::rippleDeleteKeepsTheGapWhenALinkedTrackIsLocked()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    appendFollowerPair(*state.project());
    drift::Project &project = *state.project();
    for (int t = 0; t < 2; ++t)
        project.tracks()[t].clips[1].timelineStart = drift::secondsToUs(6.0);
    // A locked track joined to the group only through the followers' link.
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip partner = project.tracks().at(1).clips.at(1);
    partner.id = QStringLiteral("locked-partner");
    project.tracks()[2].clips.append(partner);
    project.tracks()[2].locked = true;
    // The lock check matches tracks by id, which a saved project always has.
    for (int t = 0; t < project.tracks().size(); ++t)
        project.tracks()[t].id = QStringLiteral("track-%1").arg(t);
    state.setRippleEnabled(true);

    state.selectClip(0, 0);
    state.deleteSelectedClip();
    drift::Project &p = *state.project();
    QVERIFY(!clipWithId(p, QStringLiteral("clip-video")));
    QVERIFY(!clipWithId(p, QStringLiteral("clip-audio")));
    // The old close moved the locked partner through its link, and the lock check then threw the
    // whole delete away.
    QCOMPARE(clipWithId(p, QStringLiteral("follow-video"))->timelineStart, drift::secondsToUs(6.0));
    QCOMPARE(clipWithId(p, QStringLiteral("follow-audio"))->timelineStart, drift::secondsToUs(6.0));
    QCOMPARE(clipWithId(p, QStringLiteral("locked-partner"))->timelineStart, drift::secondsToUs(6.0));
    QCOMPARE(state.lastMessageSeverity(), QStringLiteral("warning"));
}

// A crossfade is an overlap: the neighbour still covers part of the deleted clip's range, and only
// the rest closes. Closing the whole range would have run into the neighbour and kept the gap.
void EditorStateTest::rippleDeleteOfACrossfadedClipClosesOnlyItsOwnPart()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    drift::Project &project = *state.project();
    project.tracks().removeAt(1);
    drift::Clip &first = project.tracks()[0].clips[0];
    first.linkId.clear();
    drift::Clip faded = first;
    faded.id = QStringLiteral("faded");
    faded.timelineStart = drift::secondsToUs(3.0);
    faded.timelineDuration = drift::secondsToUs(5.0);
    faded.srcOut = drift::secondsToUs(5.0);
    drift::Clip later = first;
    later.id = QStringLiteral("later");
    later.timelineStart = drift::secondsToUs(8.0);
    later.timelineDuration = drift::secondsToUs(2.0);
    later.srcOut = drift::secondsToUs(2.0);
    project.tracks()[0].clips.append(faded);
    project.tracks()[0].clips.append(later);
    state.setRippleEnabled(true);

    state.selectClip(0, 1);
    state.deleteSelectedClip();
    drift::Project &p = *state.project();
    QVERIFY(!clipWithId(p, QStringLiteral("faded")));
    QCOMPARE(clipWithId(p, QStringLiteral("clip-video"))->timelineStart, 0);
    QCOMPARE(clipWithId(p, QStringLiteral("later"))->timelineStart, drift::secondsToUs(4.0));
    QVERIFY(state.lastMessageSeverity() != QLatin1String("warning"));
}

// A clip left at either edge of the deleted range, sharing that edge, keeps its part too.
void EditorStateTest::rippleDeleteTrimsAtSharedEdges()
{
    for (const bool keepHead : {true, false}) {
        AssetLibrary library;
        AppController state(&library);
        appendLinkedVideoAudioPair(*state.project());
        drift::Project &project = *state.project();
        project.tracks().removeAt(1);
        drift::Clip &deleted = project.tracks()[0].clips[0];
        deleted.linkId.clear();
        drift::Clip kept = deleted;
        kept.id = QStringLiteral("kept");
        kept.timelineStart = keepHead ? 0 : drift::secondsToUs(2.0);
        kept.timelineDuration = drift::secondsToUs(2.0);
        kept.srcOut = drift::secondsToUs(2.0);
        drift::Clip later = kept;
        later.id = QStringLiteral("later");
        later.timelineStart = drift::secondsToUs(6.0);
        project.tracks()[0].clips.insert(1, kept);
        project.tracks()[0].clips.append(later);
        state.setRippleEnabled(true);

        state.selectClip(0, 0);
        state.deleteSelectedClip();
        drift::Project &p = *state.project();
        QVERIFY(!clipWithId(p, QStringLiteral("clip-video")));
        // Only the 2 s the kept clip doesn't cover close; a kept tail moves up with the rest.
        QCOMPARE(clipWithId(p, QStringLiteral("kept"))->timelineStart, 0);
        QCOMPARE(clipWithId(p, QStringLiteral("later"))->timelineStart, drift::secondsToUs(4.0));
        QVERIFY(state.lastMessageSeverity() != QLatin1String("warning"));
    }
}

// The crossfade is on the video track only: the group closes the part free on every track.
void EditorStateTest::rippleDeleteOfACrossfadedLinkedPairClosesTheFreePart()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    appendFollowerPair(*state.project());
    drift::Project &project = *state.project();
    // The pair moves to [4,8), its followers to 8; an unlinked title crossfades into the video.
    for (int t = 0; t < 2; ++t) {
        project.tracks()[t].clips[0].timelineStart = drift::secondsToUs(4.0);
        project.tracks()[t].clips[1].timelineStart = drift::secondsToUs(8.0);
    }
    drift::Clip title = project.tracks().at(0).clips.at(0);
    title.id = QStringLiteral("title");
    title.linkId.clear();
    title.timelineStart = 0;
    title.timelineDuration = drift::secondsToUs(5.0);
    title.srcOut = drift::secondsToUs(5.0);
    project.tracks()[0].clips.insert(0, title);
    state.setRippleEnabled(true);

    state.selectClip(0, 1);
    state.deleteSelectedClip();
    drift::Project &p = *state.project();
    QVERIFY(!clipWithId(p, QStringLiteral("clip-video")));
    QVERIFY(!clipWithId(p, QStringLiteral("clip-audio")));
    QCOMPARE(clipWithId(p, QStringLiteral("title"))->timelineStart, 0);
    QCOMPARE(clipWithId(p, QStringLiteral("follow-video"))->timelineStart, drift::secondsToUs(5.0));
    QCOMPARE(clipWithId(p, QStringLiteral("follow-audio"))->timelineStart, drift::secondsToUs(5.0));
    QVERIFY(state.lastMessageSeverity() != QLatin1String("warning"));
}

// Groups close on their own: a locked track in one leaves another, unrelated one free to close.
void EditorStateTest::rippleDeleteClosesEachGroupOnItsOwn()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    appendFollowerPair(*state.project());
    drift::Project &project = *state.project();
    for (int t = 0; t < 2; ++t)
        project.tracks()[t].clips[1].timelineStart = drift::secondsToUs(6.0);
    // A locked track joined to the pair's group through the followers' link.
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip partner = project.tracks().at(1).clips.at(1);
    partner.id = QStringLiteral("locked-partner");
    project.tracks()[2].clips.append(partner);
    project.tracks()[2].locked = true;
    // An unrelated track with a clip to delete and one after it.
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip lone = project.tracks().at(0).clips.at(1);
    lone.id = QStringLiteral("lone");
    lone.linkId.clear();
    lone.timelineStart = 0;
    drift::Clip after = lone;
    after.id = QStringLiteral("after");
    after.timelineStart = drift::secondsToUs(4.0);
    project.tracks()[3].clips.append(lone);
    project.tracks()[3].clips.append(after);
    for (int t = 0; t < project.tracks().size(); ++t)
        project.tracks()[t].id = QStringLiteral("track-%1").arg(t);
    state.setRippleEnabled(true);

    state.selectClip(0, 0);
    state.addToSelection(3, 0);
    state.deleteSelectedClip();
    drift::Project &p = *state.project();
    QVERIFY(!clipWithId(p, QStringLiteral("clip-video")));
    QVERIFY(!clipWithId(p, QStringLiteral("lone")));
    QCOMPARE(clipWithId(p, QStringLiteral("follow-video"))->timelineStart, drift::secondsToUs(6.0));
    QCOMPARE(clipWithId(p, QStringLiteral("after"))->timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(state.lastMessageSeverity(), QStringLiteral("warning"));
}

// Two kept clips at the head of the range, the later one listed first: the trim needs a second pass.
void EditorStateTest::rippleDeleteTrimsPastSeveralKeptClips()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());
    drift::Project &project = *state.project();
    project.tracks().removeAt(1);
    drift::Clip &deleted = project.tracks()[0].clips[0];
    deleted.linkId.clear();
    deleted.timelineDuration = drift::secondsToUs(10.0);
    deleted.srcOut = drift::secondsToUs(10.0);
    drift::Clip second = deleted;
    second.id = QStringLiteral("second");
    second.timelineStart = drift::secondsToUs(2.0);
    second.timelineDuration = drift::secondsToUs(2.0);
    second.srcOut = drift::secondsToUs(2.0);
    drift::Clip first = second;
    first.id = QStringLiteral("first");
    first.timelineStart = 0;
    drift::Clip later = second;
    later.id = QStringLiteral("later");
    later.timelineStart = drift::secondsToUs(12.0);
    project.tracks()[0].clips.append(second);
    project.tracks()[0].clips.append(first);
    project.tracks()[0].clips.append(later);
    state.setRippleEnabled(true);

    state.selectClip(0, 0);
    state.deleteSelectedClip();
    drift::Project &p = *state.project();
    QVERIFY(!clipWithId(p, QStringLiteral("clip-video")));
    // [4,10) closes.
    QCOMPARE(clipWithId(p, QStringLiteral("later"))->timelineStart, drift::secondsToUs(6.0));
    QVERIFY(state.lastMessageSeverity() != QLatin1String("warning"));
}

// The group that can't close comes first; the one after it still closes, and undo/redo keep both.
void EditorStateTest::rippleDeleteClosesALaterGroupAfterARefusal()
{
    AssetLibrary library;
    AppController state(&library);
    drift::Project &project = *state.project();
    appendLinkedVideoAudioPair(project);
    project.tracks().removeAt(1);
    drift::Clip &blocked = project.tracks()[0].clips[0];
    blocked.linkId.clear();
    // The deleted clip and one left inside its range: refused.
    drift::Clip inside = blocked;
    inside.id = QStringLiteral("inside");
    inside.name = QStringLiteral("Inside");
    inside.timelineStart = drift::secondsToUs(1.0);
    inside.timelineDuration = drift::secondsToUs(1.0);
    inside.srcOut = drift::secondsToUs(1.0);
    drift::Clip stays = inside;
    stays.id = QStringLiteral("stays");
    stays.timelineStart = drift::secondsToUs(6.0);
    project.tracks()[0].clips.append(inside);
    project.tracks()[0].clips.append(stays);
    // An unrelated track with a clip to delete and one after it.
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip lone = stays;
    lone.id = QStringLiteral("lone");
    lone.timelineStart = 0;
    drift::Clip after = stays;
    after.id = QStringLiteral("after");
    after.timelineStart = drift::secondsToUs(3.0);
    project.tracks()[1].clips.append(lone);
    project.tracks()[1].clips.append(after);
    // Deletes walk tracks from the last one, so the refused group goes first.
    project.tracks().swapItemsAt(0, 1);
    state.setRippleEnabled(true);

    state.selectClip(1, 0);
    state.addToSelection(0, 0);
    state.deleteSelectedClip();
    QCOMPARE(clipWithId(*state.project(), QStringLiteral("stays"))->timelineStart, drift::secondsToUs(6.0));
    QCOMPARE(clipWithId(*state.project(), QStringLiteral("after"))->timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(state.lastMessageSeverity(), QStringLiteral("warning"));
    QVERIFY(state.lastMessage().contains(QStringLiteral("Inside")));

    state.undo();
    QVERIFY(clipWithId(*state.project(), QStringLiteral("clip-video")));
    QCOMPARE(clipWithId(*state.project(), QStringLiteral("after"))->timelineStart, drift::secondsToUs(3.0));
    state.redo();
    QVERIFY(!clipWithId(*state.project(), QStringLiteral("clip-video")));
    QCOMPARE(clipWithId(*state.project(), QStringLiteral("stays"))->timelineStart, drift::secondsToUs(6.0));
    QCOMPARE(clipWithId(*state.project(), QStringLiteral("after"))->timelineStart, drift::secondsToUs(2.0));
}

// #249: a fixed 150 ms pull was under a pixel when zoomed out, so snapping looked switched off.
void EditorStateTest::snapRadiusFollowsZoom()
{
    AssetLibrary library;
    AppController state(&library);
    appendLinkedVideoAudioPair(*state.project());

    QCOMPARE(state.snapTime(4.125), 4.0);
    state.setSnapRadius(8.0, 1000.0); // 8 ms
    QCOMPARE(state.snapTime(4.125), 4.125);
    state.setSnapRadius(8.0, 10.0); // 800 ms
    QCOMPARE(state.snapTime(4.5), 4.0);
}

void EditorStateTest::splitLeftRightKeepOuterFades()
{
    AssetLibrary library;
    AppController state(&library);
    state.addAdjustmentClip(0.0, 10.0);
    state.project()->tracks()[0].clips[0].fadeInUs = drift::secondsToUs(1.0);
    state.project()->tracks()[0].clips[0].fadeOutUs = drift::secondsToUs(2.0);

    // A trim keeps the fade on the edge that moved, like dragging that edge would.
    state.splitClipLeftAt(0, 0, 4.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).fadeInUs, drift::secondsToUs(1.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).fadeOutUs, drift::secondsToUs(2.0));
    state.undo();
    state.splitClipRightAt(0, 0, 4.0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).fadeInUs, drift::secondsToUs(1.0));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).fadeOutUs, drift::secondsToUs(2.0));
}

void EditorStateTest::audioTrackTakesTransitions()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTrack(QStringLiteral("audio"));
    int audio = -1;
    for (int t = 0; t < state.project()->tracks().size(); ++t)
        if (state.project()->tracks().at(t).type == drift::TrackType::Audio)
            audio = t;
    QVERIFY(audio >= 0);
    for (int i = 0; i < 2; ++i) {
        drift::Clip c;
        c.id = QStringLiteral("a%1").arg(i);
        c.type = drift::ClipType::Audio;
        c.timelineStart = drift::secondsToUs(2.0 * i);
        c.timelineDuration = drift::secondsToUs(2.0);
        c.srcOut = c.timelineDuration;
        state.project()->tracks()[audio].clips.append(c);
    }
    state.addTransition(audio, 0, QStringLiteral("crossfade"), 0.4);
    QCOMPARE(state.project()->tracks().at(audio).transitions.size(), 1);
    // Clips pulled apart lose it, as on any other track.
    state.project()->tracks()[audio].clips[1].timelineStart = drift::secondsToUs(3.0);
    state.addTextClip(QStringLiteral("x"), 0.0); // any edit runs finishEdit
    QCOMPARE(state.project()->tracks().at(audio).transitions.size(), 0);
}

void EditorStateTest::videoTransitionMirrorsToLinkedAudio()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTrack(QStringLiteral("audio"));
    drift::Project &p = *state.project();
    int vt = -1, at = -1;
    for (int t = 0; t < p.tracks().size(); ++t)
        (p.tracks().at(t).type == drift::TrackType::Audio ? at : vt) = t;
    QVERIFY(vt >= 0 && at >= 0);
    for (int i = 0; i < 2; ++i) {
        drift::Clip v;
        v.id = QStringLiteral("v%1").arg(i);
        v.linkId = QStringLiteral("link-%1").arg(i);
        v.type = drift::ClipType::Video;
        v.suppressEmbeddedAudio = true;
        v.timelineStart = drift::secondsToUs(2.0 * i);
        v.timelineDuration = drift::secondsToUs(2.0);
        v.srcOut = v.timelineDuration;
        drift::Clip a = v;
        a.id = QStringLiteral("a%1").arg(i);
        a.type = drift::ClipType::Audio;
        a.suppressEmbeddedAudio = false;
        p.tracks()[vt].clips.append(v);
        p.tracks()[at].clips.append(a);
    }
    state.addTransition(vt, 0, QStringLiteral("crossfade"), 0.6);
    QCOMPARE(state.project()->tracks().at(at).transitions.size(), 1);
    QCOMPARE(state.project()->tracks().at(at).transitions.at(0).fromClipId, QStringLiteral("a0"));
    QCOMPARE(state.project()->tracks().at(at).transitions.at(0).durationUs, drift::secondsToUs(0.6));

    const QString id = state.project()->tracks().at(vt).transitions.at(0).id;
    state.setTransitionDuration(vt, id, 0.3);
    QCOMPARE(state.project()->tracks().at(at).transitions.at(0).durationUs, drift::secondsToUs(0.3));
    state.removeTransition(vt, id);
    QCOMPARE(state.project()->tracks().at(at).transitions.size(), 0);
    state.undo();
    QCOMPARE(state.project()->tracks().at(at).transitions.size(), 1);

    // Opting out leaves the audio alone.
    state.removeTransition(vt, id);
    state.addTransition(vt, 0, QStringLiteral("crossfade"), 0.5, false);
    QCOMPARE(state.project()->tracks().at(vt).transitions.size(), 1);
    QCOMPARE(state.project()->tracks().at(at).transitions.size(), 0);
}

void EditorStateTest::colorGradeCreatedOnFirstDragIsOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.selectClip(0, 0);
    const int tracksBefore = state.project()->tracks().size();
    const int undoBefore = state.undoIndex();

    state.color()->beginEdit(QStringLiteral("x"));
    state.color()->setParam(QStringLiteral("exposure"), 1.0);
    state.color()->commitEdit();

    const QList<drift::Effect> grades = videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 0));
    QCOMPARE(grades.size(), 1);
    QCOMPARE(grades.at(0).catalogId, QStringLiteral("color.grade"));
    QCOMPARE(grades.at(0).parameters.value(QStringLiteral("exposure")).toDouble(), 1.0);
    QCOMPARE(state.undoIndex(), undoBefore + 1);

    state.undo();
    QVERIFY(videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 0)).isEmpty());
    QCOMPARE(state.project()->tracks().size(), tracksBefore);
    QCOMPARE(state.undoIndex(), undoBefore);
}

void EditorStateTest::colorApplyToAllReplacesExistingGrade()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    const auto gradesOf = [&](int clipIndex) {
        return videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, clipIndex));
    };
    const auto gradeCount = [&](int clipIndex) {
        int count = 0;
        for (const drift::Effect &effect : gradesOf(clipIndex))
            count += effect.catalogId == QStringLiteral("color.grade");
        return count;
    };

    state.selectClip(0, 0);
    state.color()->beginEdit(QStringLiteral("a"));
    state.color()->setParam(QStringLiteral("exposure"), 0.5);
    state.color()->commitEdit();

    state.selectClip(0, 1);
    state.color()->beginEdit(QStringLiteral("b"));
    state.color()->setParam(QStringLiteral("exposure"), -1.0);
    state.color()->commitEdit();
    QCOMPARE(gradeCount(1), 1);

    state.selectClip(0, 0);
    const int undoBefore = state.undoIndex();
    QCOMPARE(state.color()->applyToAll(false), 1);
    QCOMPARE(state.undoIndex(), undoBefore + 1);

    QCOMPARE(gradeCount(1), 1);
    const drift::Effect copied = gradesOf(1).at(0);
    QCOMPARE(copied.parameters.value(QStringLiteral("exposure")).toDouble(), 0.5);

    state.undo();
    QCOMPARE(gradeCount(1), 1);
    QCOMPARE(gradesOf(1).at(0).parameters.value(QStringLiteral("exposure")).toDouble(), -1.0);
}

void EditorStateTest::colorBypassLeavesUndoAndDirtyUntouched()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.selectClip(0, 0);
    state.color()->beginEdit(QStringLiteral("x"));
    state.color()->setParam(QStringLiteral("exposure"), 1.0);
    state.color()->commitEdit();

    state.projectFile()->setDirty(false);
    const int undoBefore = state.undoIndex();
    state.color()->setBypass(true);
    QVERIFY(state.color()->bypass());
    QCOMPARE(state.undoIndex(), undoBefore);
    QVERIFY(!state.projectFile()->hasUnsavedChanges());

    state.color()->setBypass(false);
    QVERIFY(!state.color()->bypass());
    QCOMPARE(state.undoIndex(), undoBefore);
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
}

void EditorStateTest::setEffectTextParamRejectsNonTextParams()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.selectClip(0, 0);
    state.color()->beginEdit(QStringLiteral("x"));
    state.color()->setParam(QStringLiteral("exposure"), 0.25);
    state.color()->commitEdit();

    const QList<drift::Effect> effects = videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 0));
    int grade = -1;
    for (int i = 0; i < effects.size(); ++i) {
        if (effects.at(i).catalogId == QStringLiteral("color.grade"))
            grade = i;
    }
    QVERIFY(grade >= 0);

    QVERIFY(!state.setEffectTextParam(0, 0, grade, QStringLiteral("exposure"), QStringLiteral("1")));
    QVERIFY(state.setEffectTextParam(0, 0, grade, QStringLiteral("look"), QStringLiteral("warm_tone")));
    QCOMPARE(videoEffectsOf(*state.project(), mediaClip(*state.project(), 0, 0)).at(grade)
                 .parameters.value(QStringLiteral("look")).toString(),
             QStringLiteral("warm_tone"));
}

namespace {

struct TrackingFixture
{
    AppController *state = nullptr;
    drift::TimeUs frame = 0;

    explicit TrackingFixture(AppController *s) : state(s)
    {
        appendTwoVideoClips(*state->project());
        state->project()->tracks()[0].clips[0].path = QStringLiteral("/tmp/does-not-need-to-exist.mp4");
        frame = drift::frameDurationUs(state->project()->fps());
    }

    const drift::Clip *clipById(const QString &id, int *track = nullptr, int *index = nullptr) const
    {
        for (int t = 0; t < state->project()->tracks().size(); ++t) {
            for (int c = 0; c < state->project()->tracks().at(t).clips.size(); ++c) {
                if (state->project()->tracks().at(t).clips.at(c).id == id) {
                    if (track)
                        *track = t;
                    if (index)
                        *index = c;
                    return &state->project()->tracks().at(t).clips.at(c);
                }
            }
        }
        return nullptr;
    }

    drift::MotionTracker &tracker(const QString &hostId, const QString &trackerId) const
    {
        int t = 0;
        int c = 0;
        clipById(hostId, &t, &c);
        for (drift::MotionTracker &m : state->project()->tracks()[t].clips[c].motionTrackers) {
            if (m.id == trackerId)
                return m;
        }
        Q_UNREACHABLE();
    }

    QString addMask(const QString &hostId)
    {
        int t = 0;
        int c = 0;
        clipById(hostId, &t, &c);
        drift::Mask mask;
        mask.shape = drift::MaskShape::Rectangle;
        drift::addLinkedMask(*state->project(), t, c, mask);
        return drift::linkedMaskAdjustments(*state->project(), 0, 0).isEmpty()
                   ? QString()
                   : state->project()->tracks().at(drift::linkedMaskAdjustments(*state->project(), 0, 0).first().trackIndex)
                         .clips.at(drift::linkedMaskAdjustments(*state->project(), 0, 0).first().clipIndex).id;
    }
};

} // namespace

// A constant-velocity point track collapses to the two end keys.
void EditorStateTest::trackingTranslationDrivesMaskKeys()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString maskId = fx.addMask(QStringLiteral("clip-0"));
    QVERIFY(!maskId.isEmpty());

    const QString id = state.tracking()->addPointTracker(0, 0, 0.5, 0.5);
    QVERIFY(!id.isEmpty());
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    for (int k = 1; k < 30; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5 + 0.01 * k, 0.5), 0.95f, false});

    state.tracking()->setTarget(0, 0, id, maskId, QStringLiteral("mask"));
    const drift::Mask &mask = fx.clipById(maskId)->mask;
    const auto x = mask.keyframes.value(QStringLiteral("x")).keyframes();
    QCOMPARE(x.size(), 2);
    QCOMPARE(x.firstKey(), drift::TimeUs(0));
    QCOMPARE(x.lastKey(), 29 * fx.frame);
    QVERIFY(qAbs(x.first().value - 0.5) < 1e-9);
    QVERIFY(qAbs(x.last().value - 0.79) < 1e-6);
    QCOMPARE(mask.keyframes.value(QStringLiteral("y")).keyframes().size(), 2);
    QVERIFY(mask.keyframes.value(QStringLiteral("rotation")).isEmpty());
    QCOMPARE(state.tracking()->trackers(0, 0).first().targets.size(), 1);
}

void EditorStateTest::trackingPlanarConvertsRectangleToFreeform()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString maskId = fx.addMask(QStringLiteral("clip-0"));
    QVERIFY(!maskId.isEmpty());

    const QString id = state.tracking()->addPlanarTracker(
        0, 0, QList<QPointF>{QPointF(0.3, 0.3), QPointF(0.7, 0.3), QPointF(0.7, 0.7), QPointF(0.3, 0.7)});
    QVERIFY(!id.isEmpty());
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    for (int k = 1; k < 30; ++k)
        tracker.homographies.insert(k * fx.frame, {1, 0, 0.01 * k, 0, 1, 0, 0, 0, 1});

    state.tracking()->setTarget(0, 0, id, maskId, QStringLiteral("mask"));
    const drift::Mask &mask = fx.clipById(maskId)->mask;
    QCOMPARE(mask.shape, drift::MaskShape::Freeform);
    QCOMPARE(mask.vertices.size(), 4);
    QCOMPARE(mask.pathKeys.size(), 2);
    QVERIFY(qAbs(mask.pathKeys.last().at(0).p.x() - (0.2 + 0.29)) < 1e-6);
    QVERIFY(qAbs(mask.pathKeys.last().at(0).p.y() - 0.2) < 1e-6);
}

void EditorStateTest::trackingCorrectPlanarCornersAwayFromReference()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);

    const QList<QPointF> reference{QPointF(0.3, 0.3), QPointF(0.7, 0.3), QPointF(0.7, 0.7), QPointF(0.3, 0.7)};
    const QString id = state.tracking()->addPlanarTracker(0, 0, reference);
    QVERIFY(!id.isEmpty());
    const drift::TimeUs referenceUs = fx.tracker(QStringLiteral("clip-0"), id).referenceUs;
    const std::array<double, 9> identity{1, 0, 0, 0, 1, 0, 0, 0, 1};
    fx.tracker(QStringLiteral("clip-0"), id).homographies.insert(referenceUs + fx.frame, {1, 0, 0.1, 0, 1, 0.05, 0, 0, 1});

    state.setPlayheadSeconds(drift::usToSeconds(fx.frame));
    const QList<QPointF> moved{QPointF(0.55, 0.45), QPointF(0.95, 0.45), QPointF(0.95, 0.85), QPointF(0.55, 0.85)};
    state.tracking()->correctPlanarCorners(0, 0, id, moved);

    const drift::MotionTracker &after = fx.tracker(QStringLiteral("clip-0"), id);
    QCOMPARE(after.homographies.size(), 2);
    QVERIFY(after.homographies.value(referenceUs) == identity);
    const std::array<double, 9> corrected = after.homographies.value(referenceUs + fx.frame);
    for (int i = 0; i < reference.size(); ++i) {
        const QPointF mapped = drift::tracking::applyHomography(corrected, reference.at(i));
        QVERIFY(qAbs(mapped.x() - moved.at(i).x()) < 1e-6);
        QVERIFY(qAbs(mapped.y() - moved.at(i).y()) < 1e-6);
    }
}

void EditorStateTest::trackingDrivesStandaloneAdjustmentMaskInCanvasSpace()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);

    const double canvasW = state.project()->width();
    state.project()->tracks()[0].clips[0].positionX.setKeyframe(0, 100.0 + canvasW / 4.0);
    state.project()->tracks()[0].clips[0].scaleX.setKeyframe(0, 0.5);

    drift::Track layer;
    layer.type = drift::TrackType::Adjustment;
    drift::Clip adjustment;
    adjustment.id = QStringLiteral("adjustment");
    adjustment.name = QStringLiteral("Blur layer");
    adjustment.type = drift::ClipType::Adjustment;
    adjustment.adjustmentKind = drift::AdjustmentKind::VideoEffects;
    adjustment.timelineStart = 0;
    adjustment.timelineDuration = drift::secondsToUs(2.0);
    adjustment.mask.shape = drift::MaskShape::Ellipse;
    adjustment.mask.x = 0.3;
    adjustment.mask.y = 0.5;
    adjustment.mask.w = 0.2;
    adjustment.mask.h = 0.2;
    layer.clips.append(adjustment);
    state.project()->tracks().append(layer);

    const QList<drift::TrackerCandidate> candidates = state.tracking()->targetCandidates(0, 0);
    QVERIFY(std::any_of(candidates.begin(), candidates.end(), [](const drift::TrackerCandidate &c) {
        return c.clipId == QStringLiteral("adjustment") && c.kind == QStringLiteral("mask");
    }));

    const QString id = state.tracking()->addPointTracker(0, 0, 0.5, 0.5);
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    for (int k = 1; k < 30; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5 + 0.01 * k, 0.5), 0.95f, false});

    state.tracking()->setTarget(0, 0, id, QStringLiteral("adjustment"), QStringLiteral("mask"));
    const drift::Mask &mask = fx.clipById(QStringLiteral("adjustment"))->mask;
    const auto x = mask.keyframes.value(QStringLiteral("x")).keyframes();
    QCOMPARE(x.size(), 2);
    QVERIFY(qAbs(x.first().value - 0.3) < 1e-6);
    // 0.29 of the host's width, which is half the canvas.
    QVERIFY(qAbs(x.last().value - (0.3 + 0.29 / 2.0)) < 1e-6);
    QVERIFY(qAbs(mask.keyframes.value(QStringLiteral("y")).keyframes().last().value - 0.5) < 1e-6);
}

void EditorStateTest::trackingCorrectionDropsStaleSamplesAndReappliesTargets()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString maskId = fx.addMask(QStringLiteral("clip-0"));

    const QString id = state.tracking()->addPointTracker(0, 0, 0.5, 0.5);
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    for (int k = 1; k < 30; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5 + 0.01 * k, 0.5), 0.95f, false});
    tracker.points[0].samples.insert(25 * fx.frame, drift::TrackSample{QPointF(0.2, 0.2), 1.0f, true});
    state.tracking()->setTarget(0, 0, id, maskId, QStringLiteral("mask"));

    state.setPlayheadUs(10 * fx.frame);
    state.tracking()->setTrackerPoint(0, 0, id, 0, 0.9, 0.5);

    const auto &samples = fx.tracker(QStringLiteral("clip-0"), id).points[0].samples;
    QVERIFY(samples.value(10 * fx.frame).userKey);
    QVERIFY(!samples.contains(11 * fx.frame));
    QVERIFY(!samples.contains(24 * fx.frame));
    QVERIFY(samples.contains(25 * fx.frame));
    QVERIFY(samples.contains(26 * fx.frame));
    QVERIFY(samples.contains(9 * fx.frame));

    const drift::Mask &mask = fx.clipById(maskId)->mask;
    const auto x = mask.keyframes.value(QStringLiteral("x")).keyframes();
    QVERIFY(x.contains(10 * fx.frame));
    QVERIFY(qAbs(x.value(10 * fx.frame).value - 0.9) < 1e-6);
}

// The Masking panel's list: rows diffed by mask id, shape-key state following the playhead.
void EditorStateTest::maskStackModelListsRolesAndShapeKeys()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    MaskStackModel *model = state.masking()->stackModel();

    model->refresh();
    QCOMPARE(model->rowCount(), 0);
    QVERIFY(!model->hasEnabled());

    state.selectClip(0, 0);
    state.masking()->addPolygonMask(0, 0, QList<drift::MaskVertexView>{maskVertex(0.2, 0.2), maskVertex(0.8, 0.2),
                                                       maskVertex(0.5, 0.8)});
    model->refresh();
    QCOMPARE(model->rowCount(), 1);
    const auto roleOf = [model](const char *name) {
        return model->roleNames().key(QByteArray(name));
    };
    QCOMPARE(model->data(model->index(0), roleOf("shape")).toString(), QStringLiteral("freeform"));
    QVERIFY(model->data(model->index(0), roleOf("selected")).toBool());
    QVERIFY(model->hasEnabled());
    const QString id = model->data(model->index(0), roleOf("id")).toString();
    QVERIFY(!id.isEmpty());
    QCOMPARE(model->shapeKeyCount(), 0);
    QVERIFY(model->refineMaskId().isEmpty());

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    const int track = pinned.constFirst().trackIndex;
    const int clip = pinned.constFirst().clipIndex;

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    QSignalSpy changed(model, &QAbstractItemModel::dataChanged);
    state.masking()->setMaskProperty(track, clip, QStringLiteral("enabled"), false);
    model->refresh();
    QCOMPARE(resets.size(), 0);
    QVERIFY(changed.size() >= 1);
    QVERIFY(!model->hasEnabled());
    QVERIFY(!model->data(model->index(0), roleOf("enabled")).toBool());

    state.masking()->setMaskPathAnimated(track, clip, true);
    model->refresh();
    QCOMPARE(model->shapeKeyCount(), 1);
    QCOMPARE(model->data(model->index(0), roleOf("pathKeyCount")).toInt(), 1);
    QCOMPARE(model->data(model->index(0), roleOf("shapeKeyTimes")).toList().size(), 1);
    QVERIFY(model->playheadOnShapeKey());
    QVERIFY(!model->earlierShapeKey());
    QVERIFY(!model->laterShapeKey());

    state.setPlayheadSeconds(1.0);
    QVERIFY(!model->playheadOnShapeKey());
    QVERIFY(model->earlierShapeKey());
    model->toggleShapeKey(id);
    model->refresh();
    QCOMPARE(model->shapeKeyCount(), 2);
    QVERIFY(model->playheadOnShapeKey());

    state.setPlayheadSeconds(0.5);
    QVERIFY(model->earlierShapeKey());
    QVERIFY(model->laterShapeKey());
    model->stepShapeKey(false);
    QCOMPARE(state.playheadSeconds(), 1.0);
    model->stepShapeKey(true);
    QCOMPARE(state.playheadSeconds(), 0.0);
    model->stepShapeKey(true);
    QCOMPARE(state.playheadSeconds(), 0.0);

    state.setPlayheadSeconds(1.0);
    model->toggleShapeKey(id);
    model->refresh();
    QCOMPARE(model->shapeKeyCount(), 1);

    state.masking()->removeMask(track, clip);
    model->refresh();
    QCOMPARE(model->rowCount(), 0);
    QCOMPARE(model->shapeKeyCount(), 0);
}

// The Tracking panel's list: selection stays on an existing row; candidates() drops what is driven.
void EditorStateTest::trackerListModelKeepsSelectionAndFiltersCandidates()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    TrackerListModel *model = state.tracking()->trackerList();

    model->refresh(0, 0);
    QCOMPARE(model->rowCount(), 0);
    QVERIFY(model->selectedId().isEmpty());

    const QString maskId = fx.addMask(QStringLiteral("clip-0"));
    const QString first = state.tracking()->addPointTracker(0, 0, 0.4, 0.4);
    const QString second = state.tracking()->addPointTracker(0, 0, 0.6, 0.6);
    QVERIFY(!first.isEmpty() && !second.isEmpty());
    QSignalSpy selection(model, &TrackerListModel::selectedIdChanged);
    model->refresh(0, 0);
    QCOMPARE(model->rowCount(), 2);
    QCOMPARE(model->selectedId(), first);
    QCOMPARE(selection.size(), 1);

    model->setSelectedId(second);
    model->refresh(0, 0);
    QCOMPARE(model->selectedId(), second);

    const int idRole = model->roleNames().key("id");
    const int targetsRole = model->roleNames().key("targets");
    QSet<QString> ids;
    for (int i = 0; i < model->rowCount(); ++i)
        ids.insert(model->data(model->index(i), idRole).toString());
    QCOMPARE(ids, QSet<QString>({first, second}));

    bool maskOffered = false;
    for (const drift::TrackerCandidate &c : model->candidates(first))
        maskOffered = maskOffered || c.clipId == maskId;
    QVERIFY(maskOffered);

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    QSignalSpy changed(model, &QAbstractItemModel::dataChanged);
    state.tracking()->setTarget(0, 0, first, maskId, QStringLiteral("mask"));
    model->refresh(0, 0);
    QCOMPARE(resets.size(), 0);
    QVERIFY(changed.size() >= 1);
    int firstRow = -1;
    for (int i = 0; i < model->rowCount(); ++i) {
        if (model->data(model->index(i), idRole).toString() == first)
            firstRow = i;
    }
    QVERIFY(firstRow >= 0);
    QCOMPARE(model->data(model->index(firstRow), targetsRole).value<QList<drift::TrackerTargetView>>().size(), 1);
    for (const drift::TrackerCandidate &c : model->candidates(first))
        QVERIFY(c.clipId != maskId);
    bool stillOffered = false;
    for (const drift::TrackerCandidate &c : model->candidates(second))
        stillOffered = stillOffered || c.clipId == maskId;
    QVERIFY(stillOffered);

    const TrackingController::FrameView frame = state.tracking()->frameView(0, 0, second, 0.0);
    const double expected = frame.points.isEmpty() ? 0.0 : frame.points.first().patternW * 100.0;
    QCOMPARE(model->patternPercent(second, 0.0), expected);
    QCOMPARE(model->patternPercent(QStringLiteral("nope"), 0.0), 0.0);

    state.tracking()->removeTracker(0, 0, second, false);
    model->refresh(0, 0);
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->selectedId(), first);

    model->refresh(-1, -1);
    QCOMPARE(model->rowCount(), 0);
    QVERIFY(model->selectedId().isEmpty());
}

void EditorStateTest::segmentationNearestPointPicksTheClosestWithinTolerance()
{
    const QList<QPointF> points{QPointF(0.5, 0.5), QPointF(0.52, 0.5), QPointF(0.9, 0.9)};
    QCOMPARE(drift::segplan::nearestPointIndex(points, 0.505, 0.5, 8, 1000, 500), 0);
    QCOMPARE(drift::segplan::nearestPointIndex(points, 0.519, 0.5, 8, 1000, 500), 1);
    QCOMPARE(drift::segplan::nearestPointIndex(points, 0.7, 0.7, 8, 1000, 500), -1);
    QCOMPARE(drift::segplan::nearestPointIndex(points, 0.9, 0.9 + 6.0 / 500, 8, 1000, 500), 2);
    QCOMPARE(drift::segplan::nearestPointIndex(points, 0.9, 0.9 + 9.0 / 500, 8, 1000, 500), -1);
    QCOMPARE(drift::segplan::nearestPointIndex({}, 0.5, 0.5, 8, 1000, 500), -1);
}

void EditorStateTest::trackingFrameKeepsAGhostMarkerOffTheTrackedSpan()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);

    const QString id = state.tracking()->addPointTracker(0, 0, 0.5, 0.5);
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    for (int k = 1; k <= 10; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5 + 0.01 * k, 0.5), 0.95f, false});

    const auto pointAt = [&](int frameIndex) {
        return state.tracking()->frameView(0, 0, id, drift::usToSeconds(frameIndex * fx.frame)).points.first();
    };
    QVERIFY(pointAt(5).has);
    QVERIFY(!pointAt(5).ghost);
    const TrackingController::FramePoint past = pointAt(20);
    QVERIFY(!past.has);
    QVERIFY(past.ghost);
    QVERIFY(qAbs(past.x - 0.6) < 1e-9);
}

void EditorStateTest::maskingBrushOpacityCapsASingleStroke()
{
    QImage image(200, 100, QImage::Format_Grayscale8);
    image.fill(0);
    const QVector<QPointF> line{QPointF(20, 50), QPointF(180, 50)};
    drift::masking::paintBrushStroke(image, line, 10, 1.0, 0.3, false);
    QVERIFY(qAbs(qGray(image.pixel(100, 50)) - 77) <= 3);
    QCOMPARE(qGray(image.pixel(100, 5)), 0);

    drift::masking::paintBrushStroke(image, line, 10, 1.0, 1.0, true);
    QVERIFY(qGray(image.pixel(100, 50)) < 5);
}

void EditorStateTest::maskingClearWithoutBrushMaskCreatesNothing()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.selectClip(0, 0);

    QVERIFY(!state.masking()->hasSelectedBrushMask(0, 0));
    state.masking()->brushFill(0, 0, true);
    QVERIFY(state.masking()->waitForBrushSaves());
    QCOMPARE(drift::linkedMaskAdjustments(*state.project(), 0, 0).size(), 0);

    state.masking()->brushFill(0, 0, false);
    QVERIFY(state.masking()->waitForBrushSaves());
    QCOMPARE(drift::linkedMaskAdjustments(*state.project(), 0, 0).size(), 1);
    QVERIFY(state.masking()->hasSelectedBrushMask(0, 0));
}

void EditorStateTest::maskingUndoWaitsForBrushSave()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.selectClip(0, 0);

    state.masking()->brushStroke(0, 0, QList<QPointF>{QPointF(0.2, 0.5), QPointF(0.8, 0.5)}, false);
    state.undo();
    QVERIFY(!state.masking()->brushSaving());
    QCOMPARE(drift::linkedMaskAdjustments(*state.project(), 0, 0).size(), 0);
}

void EditorStateTest::maskingSweepDropsUnreferencedBrushMattes()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestMatteSweep"));
    const auto restoreNames = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("recentProjects"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });
    QSettings().remove(QStringLiteral("recentProjects"));

    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.selectClip(0, 0);

    state.masking()->brushStroke(0, 0, QList<QPointF>{QPointF(0.2, 0.5), QPointF(0.4, 0.5)}, false);
    QVERIFY(state.masking()->waitForBrushSaves());
    state.masking()->brushStroke(0, 0, QList<QPointF>{QPointF(0.6, 0.5), QPointF(0.8, 0.5)}, false);
    QVERIFY(state.masking()->waitForBrushSaves());

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(*state.project(), 0, 0);
    const QString current = state.project()->tracks().at(pinned.constFirst().trackIndex)
                                .clips.at(pinned.constFirst().clipIndex).mask.mediaPath;
    QCOMPARE(state.masking()->sessionBrushMattes().size(), 2);
    QString stale;
    for (const QString &path : std::as_const(state.masking()->sessionBrushMattes())) {
        if (path != QFileInfo(current).absoluteFilePath())
            stale = path;
    }
    QVERIFY(QFileInfo::exists(stale));

    // A matte from an earlier session may belong to a project that left the recent list.
    const QString foreign = QDir(drift::matteCacheDir()).filePath(QStringLiteral("earlier-session.png"));
    QImage(4, 4, QImage::Format_Grayscale8).save(foreign, "PNG");
    const auto removeForeign = qScopeGuard([&] { QFile::remove(foreign); });

    // The earlier matte is still what undo restores, so history keeps it alive.
    state.projectFile()->sweepBrushMattes();
    QVERIFY(QFileInfo::exists(stale));

    state.m_undoStack.clear();
    state.projectFile()->sweepBrushMattes();
    QVERIFY(!QFileInfo::exists(stale));
    QVERIFY(QFileInfo::exists(current));
    QVERIFY(QFileInfo::exists(foreign));
}

void EditorStateTest::trackingFollowClipOffsetsTransformKeys()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);

    drift::Clip follower;
    follower.id = QStringLiteral("follower");
    follower.type = drift::ClipType::Image;
    follower.name = QStringLiteral("Label");
    follower.timelineStart = 0;
    follower.timelineDuration = drift::secondsToUs(2.0);
    follower.srcOut = follower.timelineDuration;
    setTestRect(follower, 100.0, 50.0, 200.0, 100.0);
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks()[1].clips.append(follower);

    const QString id = state.tracking()->addPointTracker(0, 0, 0.5, 0.5);
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    for (int k = 1; k < 30; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5 + 0.01 * k, 0.5 + 0.005 * k), 0.95f, false});

    state.tracking()->setTarget(0, 0, id, QStringLiteral("follower"), QStringLiteral("followClip"));
    // New followers centre on the tracked point (0.5, 0.5 of a full-canvas host) at the reference.
    const drift::Clip *centred = fx.clipById(QStringLiteral("follower"));
    QVERIFY(qAbs(centred->positionX.keyframes().first().value - state.project()->width() / 2.0) < 1e-6);
    QVERIFY(qAbs(centred->positionY.keyframes().first().value - state.project()->height() / 2.0) < 1e-6);

    // Keep offset starts from the pose stored when the target was added, not the centred keys.
    state.tracking()->setTargetCenter(0, 0, id, QStringLiteral("follower"), false);
    const drift::Clip *moved = fx.clipById(QStringLiteral("follower"));
    const auto &x = moved->positionX.keyframes();
    const auto &y = moved->positionY.keyframes();
    QCOMPARE(x.size(), 2);
    QCOMPARE(y.size(), 2);
    QVERIFY(qAbs(x.first().value - 200.0) < 1e-6);
    QVERIFY(qAbs(x.last().value - (200.0 + 0.29 * state.project()->width())) < 1e-3);
    QVERIFY(qAbs(y.last().value - (100.0 + 0.145 * state.project()->height())) < 1e-3);
    QVERIFY(moved->scaleX.keyframes().size() <= 1);

    // Removing the target takes the baked motion with it, leaving the follower at its own pose.
    state.tracking()->removeTarget(0, 0, id, QStringLiteral("follower"));
    const drift::Clip *restored = fx.clipById(QStringLiteral("follower"));
    QCOMPARE(restored->positionX.keyframes().size(), 1);
    QCOMPARE(restored->positionY.keyframes().size(), 1);
    QVERIFY(qAbs(restored->positionX.keyframes().first().value - 200.0) < 1e-6);
    QVERIFY(qAbs(restored->positionY.keyframes().first().value - 100.0) < 1e-6);
}

namespace {

// Where the anchor of a tracker sits on the canvas at frame k, in canvas pixels, given the tracked
// position there (normalized to the clip frame).
QPointF canvasPixels(AppController &state, const drift::Clip &host, drift::TimeUs t, QPointF normalized)
{
    const QPointF c = drift::hostFrameToCanvas(*state.project(), host, t, normalized);
    return QPointF(c.x() * state.project()->width(), c.y() * state.project()->height());
}

double distance(QPointF a, QPointF b)
{
    return std::hypot(a.x() - b.x(), a.y() - b.y());
}

} // namespace

void EditorStateTest::trackingStabilizeClipHoldsTheAnchor()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const double W = state.project()->width();
    const double H = state.project()->height();

    const QString id = state.tracking()->addPointTracker(0, 0, 0.5, 0.5);
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    for (int k = 1; k < 30; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5 + 0.01 * k, 0.5 + 0.005 * k), 0.95f, false});

    const QPointF reference(0.5 * W, 0.5 * H);
    state.tracking()->setStabilize(QStringLiteral("clip-0"), id, QStringLiteral("clip"));
    const drift::Clip *host = fx.clipById(QStringLiteral("clip-0"));
    QCOMPARE(host->motionTrackers.first().targets.size(), 1);
    QVERIFY(host->motionTrackers.first().targets.first().mode == drift::TrackerTarget::Mode::Stabilize);
    // The tracked clip moved against the track: two end keys, scale and rotation untouched.
    QCOMPARE(host->positionX.keyframes().size(), 2);
    QVERIFY(host->scaleX.isEmpty());
    for (int k = 0; k < 30; ++k) {
        const QPointF sample = k == 0 ? QPointF(0.5, 0.5) : QPointF(0.5 + 0.01 * k, 0.5 + 0.005 * k);
        QVERIFY2(distance(canvasPixels(state, *host, k * fx.frame, sample), reference) < 0.6, qPrintable(QString::number(k)));
    }

    // Center in frame puts the anchor on the canvas centre (the host's own rest pose is full-canvas).
    state.tracking()->setTargetCenter(QStringLiteral("clip-0"), id, QStringLiteral("clip-0"), true);
    host = fx.clipById(QStringLiteral("clip-0"));
    for (int k = 0; k < 30; ++k) {
        const QPointF sample = k == 0 ? QPointF(0.5, 0.5) : QPointF(0.5 + 0.01 * k, 0.5 + 0.005 * k);
        QVERIFY(distance(canvasPixels(state, *host, k * fx.frame, sample), QPointF(W / 2, H / 2)) < 0.6);
    }

    // Removing the target puts the clip back on its rest pose.
    state.tracking()->removeTarget(QStringLiteral("clip-0"), id, QStringLiteral("clip-0"));
    host = fx.clipById(QStringLiteral("clip-0"));
    QCOMPARE(host->positionX.keyframes().size(), 1);
    QCOMPARE(host->positionY.keyframes().size(), 1);
    QVERIFY(qAbs(host->positionX.evaluateAt(10 * fx.frame) - W / 2.0) < 1e-6);
    QVERIFY(qAbs(host->positionY.evaluateAt(10 * fx.frame) - H / 2.0) < 1e-6);
    QVERIFY(host->motionTrackers.first().targets.isEmpty());

    // Applying and removing are each one undo step.
    state.tracking()->setStabilize(QStringLiteral("clip-0"), id, QStringLiteral("clip"));
    QVERIFY(fx.clipById(QStringLiteral("clip-0"))->positionX.keyframes().size() == 2);
    state.undo();
    QVERIFY(fx.clipById(QStringLiteral("clip-0"))->motionTrackers.first().targets.isEmpty());
}

void EditorStateTest::trackingStabilizeClipFollowsRotationAndZoom()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const double W = state.project()->width();
    const double H = state.project()->height();

    const QString id = state.tracking()->addPointTracker(0, 0, 0.4, 0.5);
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    tracker.solve = drift::MotionTracker::Solve::TranslateRotate;
    drift::TrackPoint second = tracker.points[0];
    second.samples.clear();
    second.samples.insert(tracker.referenceUs, drift::TrackSample{QPointF(0.6, 0.5), 1.0f, true});
    tracker.points.append(second);

    // The pair spins about the frame centre and drifts.
    const auto moved = [&](QPointF ref, int k) {
        const double a = qDegreesToRadians(0.5 * k);
        const QPointF d(ref.x() * W - W / 2, ref.y() * H - H / 2);
        const QPointF r(d.x() * std::cos(a) - d.y() * std::sin(a), d.x() * std::sin(a) + d.y() * std::cos(a));
        return QPointF((W / 2 + r.x() + 2.0 * k) / W, (H / 2 + r.y() + 1.0 * k) / H);
    };
    for (int k = 1; k < 30; ++k) {
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{moved(QPointF(0.4, 0.5), k), 0.95f, false});
        tracker.points[1].samples.insert(k * fx.frame, drift::TrackSample{moved(QPointF(0.6, 0.5), k), 0.95f, false});
    }

    state.tracking()->setStabilize(QStringLiteral("clip-0"), id, QStringLiteral("clip"));
    const drift::Clip *host = fx.clipById(QStringLiteral("clip-0"));
    QVERIFY(!host->rotation.isEmpty());
    for (int k = 0; k < 30; ++k) {
        for (const QPointF &ref : {QPointF(0.4, 0.5), QPointF(0.6, 0.5)}) {
            const QPointF at = k == 0 ? ref : moved(ref, k);
            QVERIFY2(distance(canvasPixels(state, *host, k * fx.frame, at), QPointF(ref.x() * W, ref.y() * H)) < 0.6,
                     qPrintable(QString::number(k)));
        }
    }

    // Zoom scales about the anchor (the pair's midpoint, the frame centre here): the anchor stays put.
    // The 0.05 degree rotation tolerance of the keys, seen from twice as far, allows a couple of pixels.
    state.tracking()->setTargetZoom(QStringLiteral("clip-0"), id, QStringLiteral("clip-0"), 2.0);
    host = fx.clipById(QStringLiteral("clip-0"));
    QVERIFY(qAbs(host->scaleX.evaluateAt(10 * fx.frame) - 2.0) < 2.0 / W);
    QVERIFY(qAbs(host->scaleY.evaluateAt(10 * fx.frame) - 2.0) < 2.0 / H);
    for (int k = 0; k < 30; ++k) {
        const QPointF anchor = k == 0 ? QPointF(0.5, 0.5) : (moved(QPointF(0.4, 0.5), k) + moved(QPointF(0.6, 0.5), k)) / 2.0;
        QVERIFY2(distance(canvasPixels(state, *host, k * fx.frame, anchor), QPointF(W / 2, H / 2)) < 1.0,
                 qPrintable(QString::number(k)));
    }

    // Zoom is clamped, and removing the target drops the scale keys with the rest.
    state.tracking()->setTargetZoom(QStringLiteral("clip-0"), id, QStringLiteral("clip-0"), 9.0);
    QCOMPARE(fx.clipById(QStringLiteral("clip-0"))->motionTrackers.first().targets.first().zoom, 4.0);
    state.tracking()->removeTarget(QStringLiteral("clip-0"), id, QStringLiteral("clip-0"));
    host = fx.clipById(QStringLiteral("clip-0"));
    QVERIFY(qAbs(host->scaleX.evaluateAt(10 * fx.frame) - 1.0) < 1e-6);
    QVERIFY(qAbs(host->rotation.evaluateAt(10 * fx.frame)) < 1e-6);
}

void EditorStateTest::trackingStabilizeFillZoomCoversTheCanvas()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const double W = state.project()->width();
    const double H = state.project()->height();

    const QString id = state.tracking()->addPointTracker(0, 0, 0.5, 0.5);
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    for (int k = 1; k < 30; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5 + 0.01 * k, 0.5 + 0.005 * k), 0.95f, false});

    QCOMPARE(state.tracking()->fillZoom(QStringLiteral("clip-0"), id), 1.0);
    state.tracking()->setStabilize(QStringLiteral("clip-0"), id, QStringLiteral("clip"));
    const double fill = state.tracking()->fillZoom(QStringLiteral("clip-0"), id);
    // The clip centre sits 29 % of the width off after the lock, and zoom scales that offset too:
    // 0.29 z <= (z - 1) / 2 gives z = 2.38.
    QVERIFY2(fill > 2.3 && fill < 2.45, qPrintable(QString::number(fill)));

    state.tracking()->autoZoom(QStringLiteral("clip-0"), id);
    const drift::Clip *host = fx.clipById(QStringLiteral("clip-0"));
    QCOMPARE(host->motionTrackers.first().targets.first().zoom, fill);
    for (int k = 0; k < 30; ++k) {
        const drift::TimeUs t = k * fx.frame;
        const QRectF box = drift::clipLayoutAt(*host, t, QSizeF(W, H)).box();
        QVERIFY2(box.x() <= 0.5 && box.y() <= 0.5, qPrintable(QString::number(k)));
        QVERIFY2(box.right() >= W - 0.5 && box.bottom() >= H - 0.5, qPrintable(QString::number(k)));
    }
}

void EditorStateTest::trackingStabilizeIsOnePerClipAndSurvivesJson()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);

    const QString first = state.tracking()->addPointTracker(0, 0, 0.5, 0.5);
    const QString second = state.tracking()->addPointTracker(0, 0, 0.3, 0.3);
    state.tracking()->setStabilize(QStringLiteral("clip-0"), first, QStringLiteral("clip"));
    state.tracking()->setStabilize(QStringLiteral("clip-0"), second, QStringLiteral("clip"));
    QVERIFY(fx.tracker(QStringLiteral("clip-0"), first).targets.isEmpty());
    QCOMPARE(fx.tracker(QStringLiteral("clip-0"), second).targets.size(), 1);

    const QList<drift::TrackerInfo> rows = state.tracking()->trackers(QStringLiteral("clip-0"));
    const drift::TrackerTargetView target = rows.last().targets.first();
    QCOMPARE(target.mode, QStringLiteral("stabilize"));
    QCOMPARE(target.via, QStringLiteral("clip"));
    QCOMPARE(target.zoom, 1.0);

    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), second);
    drift::TrackerTarget &stored = tracker.targets.first();
    stored.via = drift::TrackerTarget::Via::Camera;
    stored.zoom = 1.75;
    stored.centerOnTrack = true;
    stored.restCamera = {1, 2, 3, 4, 5, 6};
    const drift::MotionTracker back = drift::motionTrackerFromJson(drift::toJson(tracker)).value();
    QCOMPARE(back.targets.size(), 1);
    QVERIFY(back.targets.first().mode == drift::TrackerTarget::Mode::Stabilize);
    QVERIFY(back.targets.first().via == drift::TrackerTarget::Via::Camera);
    QCOMPARE(back.targets.first().zoom, 1.75);
    QVERIFY(back.targets.first().centerOnTrack);
    QCOMPARE(back.targets.first().restCamera, (QVector<double>{1, 2, 3, 4, 5, 6}));
    QVERIFY(back.targets.first().hasRest);
}

namespace {

const drift::Clip *cameraClipOf(AppController &state, drift::TimeUs at = 0)
{
    return drift::cameraClipAt(state.project()->tracks(), at);
}

// Where a world point on the canvas plane (given as a canvas pixel) lands through the camera the
// clip describes at `t`.
QPointF throughCamera(AppController &state, const drift::Clip &camera, drift::TimeUs t, QPointF canvasPoint)
{
    const QSizeF canvas(state.project()->width(), state.project()->height());
    const QMatrix4x4 view = drift::cameraViewProjection(drift::sceneCameraFromClip(camera, t, 1.0, canvas), canvas);
    const QVector4D p = view * QVector4D(float(canvasPoint.x()), float(canvasPoint.y()), 0.f, 1.f);
    return QPointF(p.x() / p.w(), p.y() / p.w());
}

// A camera given as the old pan/dolly P, X-Y-Z angles and lens d (a frame about the canvas centre).
drift::SceneCamera3d cameraFromOldNumbers(const QSizeF &canvas, const double p[3], const double rot[3], double d)
{
    const QMatrix4x4 world = drift::cameraWorldFromLegacy(p, rot, d, canvas.width(), canvas.height());
    QMatrix4x4 turn = world;
    turn.setColumn(3, QVector4D(0.f, 0.f, 0.f, 1.f));
    const double nearest[3] = {0.0, 0.0, 0.0};
    double angles[3];
    drift::cameraEulerFromMatrix(turn, nearest, angles);
    drift::SceneCamera3d c;
    c.positionX = world(0, 3);
    c.positionY = world(1, 3);
    c.positionZ = world(2, 3);
    c.rotationX = angles[0];
    c.rotationY = angles[1];
    c.rotationZ = angles[2];
    c.zoom = d;
    return c;
}

} // namespace

void EditorStateTest::trackingStabilizeCameraHoldsAPointTrack()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const double W = state.project()->width();
    const double H = state.project()->height();
    QVERIFY(drift::cameraTrackIndex(state.project()->tracks()) < 0);

    const QString id = state.tracking()->addPointTracker(0, 0, 0.3, 0.4);
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    tracker.solve = drift::MotionTracker::Solve::TranslateRotateScale;
    drift::TrackPoint second = tracker.points[0];
    second.samples.clear();
    second.samples.insert(tracker.referenceUs, drift::TrackSample{QPointF(0.5, 0.4), 1.0f, true});
    tracker.points.append(second);

    // The pair spins about the frame centre, grows and drifts.
    const auto moved = [&](QPointF ref, int k) {
        const double a = qDegreesToRadians(0.5 * k);
        const double scale = 1.0 + 0.004 * k;
        const QPointF d(ref.x() * W - W / 2, ref.y() * H - H / 2);
        const QPointF r(d.x() * std::cos(a) - d.y() * std::sin(a), d.x() * std::sin(a) + d.y() * std::cos(a));
        return QPointF((W / 2 + r.x() * scale + 2.0 * k) / W, (H / 2 + r.y() * scale + 1.0 * k) / H);
    };
    const QPointF left(0.3, 0.4);
    const QPointF right(0.5, 0.4);
    for (int k = 1; k < 30; ++k) {
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{moved(left, k), 0.95f, false});
        tracker.points[1].samples.insert(k * fx.frame, drift::TrackSample{moved(right, k), 0.95f, false});
    }

    state.tracking()->setStabilize(QStringLiteral("clip-0"), id, QStringLiteral("camera"));
    const drift::Clip *host = fx.clipById(QStringLiteral("clip-0"));
    // No camera existed: a track and a clip spanning the tracked clip were made, the clip itself was left alone.
    const drift::Clip *camera = cameraClipOf(state);
    QVERIFY(camera);
    QCOMPARE(camera->timelineStart, host->timelineStart);
    QCOMPARE(camera->timelineEnd(), host->timelineEnd());
    QVERIFY(host->positionX.isEmpty() && host->scaleX.isEmpty() && host->rotation.isEmpty());
    QCOMPARE(host->motionTrackers.first().targets.size(), 1);
    QCOMPARE(host->motionTrackers.first().targets.first().clipId, camera->id);
    for (const drift::TimeUs t : {drift::TimeUs(0), 10 * fx.frame, 29 * fx.frame}) {
        const drift::SceneCamera3d c = drift::sceneCameraFromClip(*camera, t, 1.0, QSizeF(W, H));
        QVERIFY(std::abs(c.rotationX) < 0.05 && std::abs(c.rotationY) < 0.05);
    }
    QVERIFY(!camera->positionZ.isEmpty() && !camera->rotation.isEmpty());

    for (int k = 0; k < 30; ++k) {
        for (const QPointF &ref : {left, right}) {
            const QPointF at = k == 0 ? ref : moved(ref, k);
            const QPointF onScreen = throughCamera(state, *camera, k * fx.frame, QPointF(at.x() * W, at.y() * H));
            QVERIFY2(distance(onScreen, QPointF(ref.x() * W, ref.y() * H)) < 1.0, qPrintable(QString::number(k)));
        }
    }

    // Center in frame puts the pair's midpoint on the canvas centre and keeps its shape.
    state.tracking()->setTargetCenter(QStringLiteral("clip-0"), id, camera->id, true);
    camera = cameraClipOf(state);
    for (int k = 0; k < 30; ++k) {
        const QPointF a = k == 0 ? left : moved(left, k);
        const QPointF b = k == 0 ? right : moved(right, k);
        const QPointF pa = throughCamera(state, *camera, k * fx.frame, QPointF(a.x() * W, a.y() * H));
        const QPointF pb = throughCamera(state, *camera, k * fx.frame, QPointF(b.x() * W, b.y() * H));
        QVERIFY2(distance((pa + pb) / 2.0, QPointF(W / 2, H / 2)) < 1.0, qPrintable(QString::number(k)));
        QVERIFY2(distance(pb - pa, QPointF(0.2 * W, 0.0)) < 1.0, qPrintable(QString::number(k)));
    }

    // Removing the target puts the camera back at rest, and it is one undo step to bring it back.
    state.tracking()->removeTarget(QStringLiteral("clip-0"), id, camera->id);
    camera = cameraClipOf(state);
    QVERIFY(camera);
    for (int k = 0; k < 30; k += 7) {
        const drift::SceneCamera3d rest = drift::sceneCameraFromClip(*camera, k * fx.frame, 1.0, QSizeF(W, H));
        const drift::SceneCamera3d home = drift::defaultSceneCamera(QSizeF(W, H));
        QVERIFY((drift::sceneCameraEye(rest) - drift::sceneCameraEye(home)).length() < 1e-3f);
        QVERIFY(std::abs(rest.rotationX) + std::abs(rest.rotationY) + std::abs(rest.rotationZ) < 1e-6);
    }
    QVERIFY(fx.clipById(QStringLiteral("clip-0"))->motionTrackers.first().targets.isEmpty());
    state.undo();
    QCOMPARE(fx.clipById(QStringLiteral("clip-0"))->motionTrackers.first().targets.size(), 1);
}

void EditorStateTest::trackingStabilizeCameraSolvesAPlanarTrack()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const double W = state.project()->width();
    const double H = state.project()->height();
    const QSizeF canvas(W, H);

    const QList<QPointF> outline{QPointF(0.3, 0.3), QPointF(0.7, 0.3), QPointF(0.7, 0.7), QPointF(0.3, 0.7)};
    const QString id = state.tracking()->addPlanarTracker(0, 0, outline);
    QVERIFY(!id.isEmpty());
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);

    // A camera that pans, pitches, yaws and rolls; the track is what that looks like on a flat
    // picture, so a perfect lock exists.
    const auto known = [&](int k) {
        const double p[3] = {2.0 * k, -1.0 * k, 4.0 * k};
        const double rot[3] = {0.3 * k, -0.2 * k, 0.15 * k};
        return cameraFromOldNumbers(canvas, p, rot, drift::defaultClipPerspective(H));
    };
    using drift::tracking::Homography;
    for (int k = 0; k < 30; ++k) {
        const QMatrix4x4 view = drift::cameraViewProjection(known(k), canvas);
        const Homography worldToCanvas{view(0, 0), view(0, 1), view(0, 3), view(1, 0), view(1, 1), view(1, 3), view(3, 0), view(3, 1), view(3, 3)};
        Homography back;
        QVERIFY(drift::tracking::invertHomography(worldToCanvas, &back));
        const Homography toPixels{W, 0, 0, 0, H, 0, 0, 0, 1};
        const Homography worldShift{1, 0, 0, 0, 1, 0, 0, 0, 1};
        const Homography toNormalized{1 / W, 0, 0, 0, 1 / H, 0, 0, 0, 1};
        using drift::tracking::composeHomography;
        Homography h = composeHomography(toNormalized, composeHomography(worldShift, composeHomography(back, toPixels)));
        for (double &e : h)
            e /= h[8];
        tracker.homographies.insert(k * fx.frame, h);
    }

    state.tracking()->setStabilize(QStringLiteral("clip-0"), id, QStringLiteral("camera"));
    QVERIFY(!state.lastMessage().contains(QStringLiteral("can't match")));
    const drift::Clip *camera = cameraClipOf(state);
    QVERIFY(camera);
    QVERIFY(!camera->rotationX.isEmpty() && !camera->rotationY.isEmpty() && !camera->rotation.isEmpty()
            && !camera->positionZ.isEmpty());
    for (int k = 0; k < 30; ++k) {
        const drift::tracking::Homography &h = tracker.homographies.value(k * fx.frame);
        for (const QPointF &ref : outline) {
            const QPointF at = drift::tracking::applyHomography(h, ref);
            const QPointF onScreen = throughCamera(state, *camera, k * fx.frame, QPointF(at.x() * W, at.y() * H));
            QVERIFY2(distance(onScreen, QPointF(ref.x() * W, ref.y() * H)) < 1.0, qPrintable(QString::number(k)));
        }
    }
    // The lock is the inverse of the known motion, so the solved camera is that motion.
    const drift::SceneCamera3d last = drift::sceneCameraFromClip(*camera, 29 * fx.frame, 1.0, canvas);
    QVERIFY2((drift::sceneCameraEye(last) - drift::sceneCameraEye(known(29))).length() < 3.0f,
             qPrintable(QStringLiteral("last %1,%2,%3 rot %4,%5,%6 known %7,%8,%9 rot %10,%11,%12")
                 .arg(last.positionX).arg(last.positionY).arg(last.positionZ).arg(last.rotationX).arg(last.rotationY).arg(last.rotationZ)
                 .arg(known(29).positionX).arg(known(29).positionY).arg(known(29).positionZ).arg(known(29).rotationX).arg(known(29).rotationY).arg(known(29).rotationZ)));
    const QMatrix4x4 lastView = drift::cameraViewProjection(last, canvas);
    const QMatrix4x4 knownView = drift::cameraViewProjection(known(29), canvas);
    for (const QVector3D point : {QVector3D(300, 200, 0), QVector3D(1500, 900, 0), QVector3D(960, 540, 0)}) {
        const QVector4D a = lastView.map(QVector4D(point, 1.f));
        const QVector4D b = knownView.map(QVector4D(point, 1.f));
        QVERIFY(distance(QPointF(a.x() / a.w(), a.y() / a.w()), QPointF(b.x() / b.w(), b.y() / b.w())) < 1.0);
    }
}

void EditorStateTest::trackingStabilizeCameraFillZoomCoversTheCanvas()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const double W = state.project()->width();
    const double H = state.project()->height();

    const QString id = state.tracking()->addPointTracker(0, 0, 0.5, 0.5);
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    for (int k = 1; k < 30; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5 + 0.01 * k, 0.5 + 0.005 * k), 0.95f, false});

    state.tracking()->setStabilize(QStringLiteral("clip-0"), id, QStringLiteral("camera"));
    const double fill = state.tracking()->fillZoom(QStringLiteral("clip-0"), id);
    // Same geometry as the clip lock: 0.29 z <= (z - 1) / 2 gives z = 2.38.
    QVERIFY2(fill > 2.3 && fill < 2.45, qPrintable(QString::number(fill)));

    state.tracking()->autoZoom(QStringLiteral("clip-0"), id);
    QCOMPARE(fx.clipById(QStringLiteral("clip-0"))->motionTrackers.first().targets.first().zoom, fill);
    const drift::Clip *camera = cameraClipOf(state);
    for (int k = 0; k < 30; ++k) {
        const drift::TimeUs t = k * fx.frame;
        const QPointF topLeft = throughCamera(state, *camera, t, QPointF(0, 0));
        const QPointF bottomRight = throughCamera(state, *camera, t, QPointF(W, H));
        QVERIFY2(topLeft.x() <= 0.5 && topLeft.y() <= 0.5 && bottomRight.x() >= W - 0.5 && bottomRight.y() >= H - 0.5,
                 qPrintable(QString::number(k)));
    }
}

void EditorStateTest::trackingClearSamplesKeepsUserKeysAndEarlierSamples()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);

    const QString id = state.tracking()->addPointTracker(0, 0, 0.5, 0.5);
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    for (int k = 1; k < 30; ++k) {
        tracker.points[0].samples.insert(k * fx.frame,
                                         drift::TrackSample{QPointF(0.5, 0.5), 0.9f, k == 20});
    }
    state.setPlayheadUs(10 * fx.frame);
    state.tracking()->clearSamples(0, 0, id, true);
    const auto &samples = fx.tracker(QStringLiteral("clip-0"), id).points[0].samples;
    QCOMPARE(samples.size(), 12);
    QVERIFY(samples.contains(20 * fx.frame));
    QVERIFY(samples.contains(10 * fx.frame));
    QVERIFY(!samples.contains(11 * fx.frame));

    state.tracking()->clearSamples(0, 0, id, false);
    QCOMPARE(fx.tracker(QStringLiteral("clip-0"), id).points[0].samples.size(), 3);
}

void EditorStateTest::trackingSurvivesProjectRoundTrip()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString maskId = fx.addMask(QStringLiteral("clip-0"));
    const QString id = state.tracking()->addPointTracker(0, 0, 0.4, 0.6);
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    tracker.points[0].samples.insert(5 * fx.frame, drift::TrackSample{QPointF(0.41, 0.6), 0.8f, false});
    tracker.targets.append(drift::TrackerTarget{maskId, drift::TrackerTarget::Mode::Mask, false, false, {}, 0, drift::TrackerTarget::Via::Clip, 1.0, {}});

    const auto loadedParsed = drift::Project::fromJson(state.project()->toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::MotionTracker &back = loaded.tracks().at(0).clips.at(0).motionTrackers.first();
    QCOMPARE(back.id, id);
    QCOMPARE(back.points.first().samples.size(), 2);
    QCOMPARE(back.targets.size(), 1);
    QCOMPARE(back.targets.first().clipId, maskId);
}

// End to end through a real file: a textured square moves 3 px a frame, tracked from its first
// frame forward and from its last frame backward (the backward run decodes in chunks).
void EditorStateTest::trackingFollowsMovingSquareBothWays()
{
    if (!Exporter::videoCodecById(QStringLiteral("h264")).value(QStringLiteral("available")).toBool())
        QSKIP("No H.264 encoder available in this FFmpeg build");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("square.mp4"));
    const QSize size(320, 180);
    constexpr int frames = 30;
    QImage texture(40, 40, QImage::Format_RGB888);
    for (int y = 0; y < 40; ++y) {
        for (int x = 0; x < 40; ++x)
            texture.setPixel(x, y, qRgb((x * 37 + y * 11) % 256, (x * 5 + y * 71) % 256, ((x ^ y) * 29) % 256));
    }
    drift::MatteWriter writer;
    const auto opened = writer.open(path, size, 30, 1, drift::MatteWriter::Mode::Colour);
    QVERIFY2(opened.has_value(), opened ? "" : qPrintable(opened.error()));
    for (int k = 0; k < frames; ++k) {
        QImage image(size, QImage::Format_RGB888);
        image.fill(QColor(90, 90, 90));
        QPainter p(&image);
        p.drawImage(60 + 3 * k, 70, texture);
        p.end();
        const auto written = writer.writeFrame(image);
        QVERIFY2(written.has_value(), written ? "" : qPrintable(written.error()));
    }
    const auto finished = writer.finish();
    QVERIFY2(finished.has_value(), finished ? "" : qPrintable(finished.error()));

    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    state.project()->setFps(30);
    state.project()->setResolution(size.width(), size.height());
    drift::Clip &clip = state.project()->tracks()[0].clips[0];
    clip.path = path;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.srcIn = 0;
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks()[0].clips.removeAt(1);
    const drift::TimeUs frame = drift::frameDurationUs(30);

    const auto run = [&](const QString &id, bool forward) {
        state.tracking()->track(0, 0, id, forward, false);
        QVERIFY(state.tracking()->busy());
        QTRY_VERIFY_WITH_TIMEOUT(!state.tracking()->busy(), 60000);
    };
    const auto check = [&](const QString &id, int from, int to) {
        const auto &samples = fx.tracker(QStringLiteral("clip-0"), id).points[0].samples;
        for (int k = from; k <= to; ++k) {
            const auto it = samples.constFind(k * frame);
            QVERIFY2(it != samples.constEnd(), qPrintable(QStringLiteral("frame %1 missing").arg(k)));
            const double px = (80 + 3 * k + 0.5) - (it->pos.x() * size.width());
            const double py = (90 + 0.5) - (it->pos.y() * size.height());
            QVERIFY2(std::hypot(px, py) < 1.0, qPrintable(QStringLiteral("frame %1 off by %2 px").arg(k).arg(std::hypot(px, py))));
        }
    };

    state.setPlayheadUs(0);
    const QString forward = state.tracking()->addPointTracker(0, 0, 80.5 / size.width(), 90.5 / size.height());
    run(forward, true);
    check(forward, 1, frames - 1);

    state.setPlayheadUs((frames - 1) * frame);
    const QString backward = state.tracking()->addPointTracker(0, 0, (80.5 + 3 * (frames - 1)) / size.width(), 90.5 / size.height());
    run(backward, false);
    check(backward, 0, frames - 2);
}

namespace {

// The square from trackingFollowsMovingSquareBothWays: 3 px a frame, starting at x = 60.
bool writeMovingSquareClip(const QString &path, QSize size, int frames, QString *error)
{
    QImage texture(40, 40, QImage::Format_RGB888);
    for (int y = 0; y < 40; ++y) {
        for (int x = 0; x < 40; ++x)
            texture.setPixel(x, y, qRgb((x * 37 + y * 11) % 256, (x * 5 + y * 71) % 256, ((x ^ y) * 29) % 256));
    }
    drift::MatteWriter writer;
    if (const auto opened = writer.open(path, size, 30, 1, drift::MatteWriter::Mode::Colour); !opened) {
        if (error)
            *error = opened.error();
        return false;
    }
    for (int k = 0; k < frames; ++k) {
        QImage image(size, QImage::Format_RGB888);
        image.fill(QColor(90, 90, 90));
        QPainter p(&image);
        p.drawImage(60 + 3 * k, 70, texture);
        p.end();
        if (const auto written = writer.writeFrame(image); !written) {
            if (error)
                *error = written.error();
            return false;
        }
    }
    const auto finished = writer.finish();
    if (!finished && error)
        *error = finished.error();
    return finished.has_value();
}

} // namespace

// One frame tracked from the playhead overwrites that frame only; the samples further on stay.
void EditorStateTest::trackingSingleFrameStepKeepsLaterSamples()
{
    if (!Exporter::videoCodecById(QStringLiteral("h264")).value(QStringLiteral("available")).toBool())
        QSKIP("No H.264 encoder available in this FFmpeg build");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("square.mp4"));
    const QSize size(320, 180);
    constexpr int frames = 30;
    QString error;
    QVERIFY2(writeMovingSquareClip(path, size, frames, &error), qPrintable(error));

    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    state.project()->setFps(30);
    state.project()->setResolution(size.width(), size.height());
    drift::Clip &clip = state.project()->tracks()[0].clips[0];
    clip.path = path;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.srcIn = 0;
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks()[0].clips.removeAt(1);
    const drift::TimeUs frame = drift::frameDurationUs(30);

    QSignalSpy busy(state.tracking(), &TrackingController::busyChanged);
    state.setPlayheadUs(0);
    const QString id = state.tracking()->addPointTracker(0, 0, 80.5 / size.width(), 90.5 / size.height());
    state.tracking()->track(0, 0, id, true, false);
    QTRY_VERIFY_WITH_TIMEOUT(busy.count() >= 2, 60000);
    const int before = fx.tracker(QStringLiteral("clip-0"), id).points[0].samples.size();
    QVERIFY(before >= frames);

    state.setPlayheadUs(10 * frame);
    state.tracking()->track(0, 0, id, true, true);
    QTRY_VERIFY_WITH_TIMEOUT(busy.count() >= 4, 60000);
    const auto &samples = fx.tracker(QStringLiteral("clip-0"), id).points[0].samples;
    QCOMPARE(samples.size(), before);
    QVERIFY(samples.contains((frames - 1) * frame));
}

// A run that fails before its first batch still erases the later samples, so undo must bring
// them back. The fixture's clip path does not exist, so the first decode fails deterministically.
void EditorStateTest::trackingUndoRevertsOnlyTheTracker()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString id = state.tracking()->addPointTracker(0, 0, 0.5, 0.5);
    drift::MotionTracker &tracker = fx.tracker(QStringLiteral("clip-0"), id);
    for (int k = 1; k < 30; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5, 0.5), 0.9f, false});
    const int before = fx.tracker(QStringLiteral("clip-0"), id).points[0].samples.size();

    QSignalSpy busy(state.tracking(), &TrackingController::busyChanged);
    state.setPlayheadUs(0);
    state.tracking()->track(0, 0, id, true, false);
    QTRY_VERIFY_WITH_TIMEOUT(busy.count() >= 2, 10000);
    QVERIFY(!state.tracking()->busy());
    QVERIFY(fx.tracker(QStringLiteral("clip-0"), id).points[0].samples.size() < before);

    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(fx.tracker(QStringLiteral("clip-0"), id).points[0].samples.size(), before);
    QVERIFY(fx.tracker(QStringLiteral("clip-0"), id).points[0].samples.contains(15 * fx.frame));
}

void EditorStateTest::trackerShortcutsAreRegistered()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestTrackerShortcuts"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("shortcuts"));
        QSettings().remove(QStringLiteral("keymap"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });
    QSettings().remove(QStringLiteral("shortcuts"));
    QSettings().remove(QStringLiteral("keymap"));

    AssetLibrary library;
    AppController state(&library);
    QCOMPARE(state.shortcutFor(QStringLiteral("tracking.trackForward")), QStringLiteral("Ctrl+T"));
    QCOMPARE(state.shortcutFor(QStringLiteral("tracking.trackBackward")), QStringLiteral("Ctrl+Shift+T"));
    QCOMPARE(state.shortcutFor(QStringLiteral("tracking.trackFrameForward")), QStringLiteral("Ctrl+Shift+Right"));
    QCOMPARE(state.shortcutFor(QStringLiteral("tracking.trackFrameBackward")), QStringLiteral("Ctrl+Shift+Left"));
    QVERIFY(state.shortcutFor(QStringLiteral("tracking.trackBoth")).isEmpty());
    QCOMPARE(state.shortcutFor(QStringLiteral("tracking.trackerTool")), QStringLiteral("T"));

    QStringList registered;
    QSet<QString> trackerKeys;
    for (const drift::KeymapAction &action : state.actions()) {
        registered.append(action.id);
        if (action.scope == QLatin1String("tracking"))
            trackerKeys.insert(action.shortcut);
    }
    for (const char *id : {"tracking.trackForward", "tracking.trackBackward", "tracking.trackFrameForward",
                           "tracking.trackFrameBackward", "tracking.trackBoth"})
        QVERIFY2(registered.contains(QLatin1String(id)), id);
    trackerKeys.remove(QString());
    // Only the global scope has to stay clear of the tracker keys: a panel scope may reuse a chord.
    for (const drift::KeymapAction &action : state.actions()) {
        if (action.scope != QLatin1String("global"))
            continue;
        QVERIFY2(!trackerKeys.contains(action.shortcut), qPrintable(action.id));
    }

    const auto trackerAction = [&state](int key, Qt::KeyboardModifiers mods) {
        return state.keymap()->actionFor(QStringLiteral("tracking"), state.shortcutChord(key, int(mods)));
    };
    QCOMPARE(trackerAction(Qt::Key_Right, Qt::ControlModifier | Qt::ShiftModifier),
             QStringLiteral("tracking.trackFrameForward"));
    QCOMPARE(trackerAction(Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier),
             QStringLiteral("tracking.trackFrameBackward"));
    QCOMPARE(state.actionForArrowChord(Qt::Key_Left, Qt::ControlModifier), QStringLiteral("jumpBackFar"));
    QVERIFY(state.actionForArrowChord(Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier).isEmpty());
}

// Every action the keymap page lists has to be bindable. setShortcut() refuses an id that
// defaultShortcuts() has no key for, and it reports that refusal the same way it reports success
// (an empty string), so the row captures a chord, says nothing, and stores nothing. An action that
// is unbound by default therefore still needs an entry here, with an empty chord.
void EditorStateTest::everyListedActionCanBeBound()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestBindableActions"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("shortcuts"));
        QSettings().remove(QStringLiteral("keymap"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });
    QSettings().remove(QStringLiteral("shortcuts"));
    QSettings().remove(QStringLiteral("keymap"));

    AssetLibrary library;
    AppController state(&library);

    // No default uses a function key, so this can never be refused for clashing with one.
    const QString probe = QStringLiteral("Ctrl+Alt+Shift+F12");
    const QList<drift::KeymapAction> actions = state.actions();
    QVERIFY(!actions.isEmpty());
    for (const drift::KeymapAction &action : actions) {
        const QString id = action.id;
        QVERIFY(!id.isEmpty());
        const QString was = state.shortcutFor(id);
        QCOMPARE(state.setShortcut(id, probe), QString());
        QVERIFY2(state.shortcutFor(id) == probe, qPrintable(id));
        state.setShortcut(id, was);
        QCOMPARE(state.shortcutFor(id), was);
    }
}

void EditorStateTest::trackingClipIdOverloadsMatchTheIndexCalls()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString host = QStringLiteral("clip-0");

    QVERIFY(state.tracking()->addPointTracker(QStringLiteral("missing"), 0.5, 0.5).isEmpty());
    QVERIFY(state.tracking()->trackers(QStringLiteral("missing")).isEmpty());

    const QString id = state.tracking()->addPointTracker(host, 0.5, 0.5);
    QVERIFY(!id.isEmpty());
    QCOMPARE(state.tracking()->trackers(host).size(), 1);

    state.tracking()->setTrackerProperty(host, id, QStringLiteral("solve"), QStringLiteral("translateRotate"));
    QCOMPARE(fx.tracker(host, id).solve, drift::MotionTracker::Solve::TranslateRotate);

    state.tracking()->addTrackerPoint(host, id, 0.6, 0.6);
    QCOMPARE(fx.tracker(host, id).points.size(), 2);

    drift::MotionTracker &tracker = fx.tracker(host, id);
    for (int k = 1; k < 10; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5, 0.5), 0.9f, false});
    state.setPlayheadUs(5 * fx.frame);
    state.tracking()->clearSamples(host, id, true);
    QVERIFY(!fx.tracker(host, id).points[0].samples.contains(8 * fx.frame));
    QVERIFY(fx.tracker(host, id).points[0].samples.contains(3 * fx.frame));

    const QString maskId = fx.addMask(host);
    state.tracking()->setTarget(host, id, maskId, QStringLiteral("mask"));
    QCOMPARE(fx.tracker(host, id).targets.size(), 1);
    state.tracking()->setTargetCenter(host, id, maskId, false);
    state.tracking()->apply(host, id);
    state.tracking()->removeTarget(host, id, maskId);
    QCOMPARE(fx.tracker(host, id).targets.size(), 0);

    state.tracking()->removeTracker(host, id, false);
    QVERIFY(state.tracking()->trackers(host).isEmpty());
}

void EditorStateTest::maskStackModelCarriesTrackerRoles()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString host = QStringLiteral("clip-0");
    const QString maskId = fx.addMask(host);
    state.selectClip(0, 0);
    MaskStackModel *model = state.masking()->stackModel();
    model->refresh();
    QCOMPARE(model->rowCount(), 1);

    const QHash<int, QByteArray> roles = model->roleNames();
    for (const char *name : {"trackerId", "trackState", "solve"})
        QVERIFY2(roles.values().contains(name), name);
    QVERIFY(model->rowAt(0).trackerId.isEmpty());
    QCOMPARE(model->rowAt(0).trackState, QStringLiteral("none"));

    const QString id = state.tracking()->addPointTracker(host, 0.5, 0.5);
    state.tracking()->setTarget(host, id, maskId, QStringLiteral("mask"));
    model->refresh();
    QCOMPARE(model->rowAt(0).trackerId, id);
    QCOMPARE(model->rowAt(0).trackState, QStringLiteral("none"));
    QCOMPARE(model->rowAt(0).solve, QStringLiteral("translate"));

    drift::MotionTracker &tracker = fx.tracker(host, id);
    for (int k = 1; k < 30; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5, 0.5), 0.9f, false});
    model->refresh();
    QCOMPARE(model->rowAt(0).trackState, QStringLiteral("partial"));

    for (int k = 30; k < 60; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5, 0.5), 0.9f, false});
    model->refresh();
    QCOMPARE(model->rowAt(0).trackState, QStringLiteral("full"));

    state.tracking()->setTrackerProperty(host, id, QStringLiteral("solve"), QStringLiteral("translateRotate"));
    model->refresh();
    QCOMPARE(model->rowAt(0).solve, QStringLiteral("translateRotate"));
}

void EditorStateTest::maskingBlurAreaMovesMaskToEffectLayerInOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString host = QStringLiteral("clip-0");
    const double canvasW = state.project()->width();
    const double canvasH = state.project()->height();
    state.project()->tracks()[0].clips[0].positionX.setKeyframe(0, 100.0 + canvasW / 4.0);
    state.project()->tracks()[0].clips[0].scaleX.setKeyframe(0, 0.5);

    const QString maskId = fx.addMask(host);
    {
        int t = 0;
        int c = 0;
        fx.clipById(maskId, &t, &c);
        drift::Mask &mask = state.project()->tracks()[t].clips[c].mask;
        mask.shape = drift::MaskShape::Ellipse;
        mask.x = 0.25;
        mask.y = 0.5;
        mask.w = 0.2;
        mask.h = 0.4;
        mask.feather = 7.0;
    }

    const QString id = state.tracking()->addPointTracker(host, 0.25, 0.5);
    drift::MotionTracker &tracker = fx.tracker(host, id);
    for (int k = 1; k < 30; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.25 + 0.01 * k, 0.5), 0.95f, false});
    state.tracking()->setTarget(host, id, maskId, QStringLiteral("mask"));

    const int tracksBefore = state.project()->tracks().size();
    state.setPlayheadUs(0);
    const QString layerId =
        state.masking()->moveMaskToEffectLayer(maskId, QStringLiteral("builtin.effects.gaussian_blur"));
    QVERIFY(!layerId.isEmpty());

    const drift::Clip *layer = fx.clipById(layerId);
    QVERIFY(layer);
    QCOMPARE(layer->type, drift::ClipType::Adjustment);
    QCOMPARE(layer->adjustmentKind, drift::AdjustmentKind::VideoEffects);
    QCOMPARE(layer->mask.shape, drift::MaskShape::Ellipse);
    QCOMPARE(layer->mask.feather, 7.0);
    QCOMPARE(layer->effects.size(), 1);
    QCOMPARE(layer->effects.first().catalogId, QStringLiteral("builtin.effects.gaussian_blur"));
    int hostTrack = 0;
    const drift::Clip *hostClip = fx.clipById(host, &hostTrack);
    QCOMPARE(layer->timelineStart, hostClip->timelineStart);
    QCOMPARE(layer->timelineDuration, hostClip->timelineDuration);

    // The host sits at x = 100 and is half the canvas wide, so its 0.25 is canvas (100 + 0.25 * W / 2) / W.
    const drift::KeyframeTrack<double> xTrack = layer->mask.keyframes.value(QStringLiteral("x"));
    const auto &xKeys = xTrack.keyframes();
    QVERIFY(xKeys.size() >= 2);
    QVERIFY(qAbs(xKeys.first().value - (100.0 + 0.25 * canvasW / 2.0) / canvasW) < 1e-6);
    QVERIFY(qAbs(xKeys.last().value - xKeys.first().value - 0.29 * 0.5) < 1e-6);
    QVERIFY(qAbs(layer->mask.w - 0.2 * 0.5) < 1e-6);
    QVERIFY(qAbs(layer->mask.h - 0.4) < 1e-6);
    Q_UNUSED(canvasH);

    QVERIFY(!fx.clipById(maskId));
    QCOMPARE(state.tracking()->trackers(host).first().targets.first().clipId, layerId);
    QVERIFY(drift::linkedMaskAdjustments(*state.project(), hostTrack, 0).isEmpty());
    QVERIFY(hostTrack > 0);
    QCOMPARE(state.selectedClipData().id, layerId);

    state.undo();
    QVERIFY(fx.clipById(maskId));
    QVERIFY(!fx.clipById(layerId));
    QCOMPARE(state.project()->tracks().size(), tracksBefore);
    QCOMPARE(state.tracking()->trackers(host).first().targets.first().clipId, maskId);
    QCOMPARE(fx.clipById(maskId)->mask.shape, drift::MaskShape::Ellipse);
}

void EditorStateTest::maskingBlurAreaRefusesCutouts()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    int t = 0;
    int c = 0;
    fx.clipById(QStringLiteral("clip-0"), &t, &c);
    const drift::ClipRef added = drift::addLinkedMask(
        *state.project(), t, c, drift::fullFrameMediaMask(QStringLiteral("/tmp/cutout-matte.mp4")));
    const QString cutoutId = state.project()->tracks().at(added.trackIndex).clips.at(added.clipIndex).id;
    const int tracks = state.project()->tracks().size();

    QVERIFY(state.masking()->moveMaskToEffectLayer(cutoutId, QStringLiteral("builtin.effects.gaussian_blur")).isEmpty());
    QVERIFY(fx.clipById(cutoutId));
    QCOMPARE(state.project()->tracks().size(), tracks);
    QVERIFY(!state.undoAvailable());
}

void EditorStateTest::trackingEnsureMaskTrackerReusesAndIsOneUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString host = QStringLiteral("clip-0");
    const QString maskId = fx.addMask(host);
    {
        int t = 0;
        int c = 0;
        fx.clipById(maskId, &t, &c);
        state.project()->tracks()[t].clips[c].mask.x = 0.3;
        state.project()->tracks()[t].clips[c].mask.y = 0.6;
    }
    QVERIFY(state.tracking()->trackerForTarget(maskId).isEmpty());

    const QString id = state.tracking()->ensureMaskTracker(maskId, -1.0, -1.0);
    QVERIFY(!id.isEmpty());
    QCOMPARE(state.tracking()->trackerForTarget(maskId), id);
    const drift::MotionTracker &tracker = fx.tracker(host, id);
    QCOMPARE(tracker.targets.size(), 1);
    QCOMPARE(tracker.targets.first().clipId, maskId);
    QCOMPARE(tracker.targets.first().mode, drift::TrackerTarget::Mode::Mask);
    QVERIFY(qAbs(tracker.points[0].samples.first().pos.x() - 0.3) < 1e-9);
    QVERIFY(qAbs(tracker.points[0].samples.first().pos.y() - 0.6) < 1e-9);

    QCOMPARE(state.tracking()->ensureMaskTracker(maskId, 0.1, 0.1), id);
    QCOMPARE(state.tracking()->trackers(host).size(), 1);

    state.undo();
    QVERIFY(state.tracking()->trackers(host).isEmpty());
    QVERIFY(state.tracking()->trackerForTarget(maskId).isEmpty());
    QVERIFY(fx.clipById(maskId));
}

void EditorStateTest::trackingDraggingATrackedMaskWritesAUserKey()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString host = QStringLiteral("clip-0");
    const QString maskId = fx.addMask(host);
    {
        int t = 0;
        int c = 0;
        fx.clipById(maskId, &t, &c);
        state.project()->tracks()[t].clips[c].mask.x = 0.5;
        state.project()->tracks()[t].clips[c].mask.y = 0.5;
    }
    const QString id = state.tracking()->addPointTracker(host, 0.5, 0.5);
    drift::MotionTracker &tracker = fx.tracker(host, id);
    for (int k = 1; k < 30; ++k)
        tracker.points[0].samples.insert(k * fx.frame, drift::TrackSample{QPointF(0.5 + 0.01 * k, 0.5), 0.95f, false});
    state.tracking()->setTarget(host, id, maskId, QStringLiteral("mask"));

    state.setPlayheadUs(10 * fx.frame);
    MaskEditSession *session = state.masking()->editSession();
    QVERIFY(session->begin(maskId, 400, 200));
    session->beginBody(0.5, 0.5);
    session->moveBody(0.6, 0.5, true);
    session->commit();

    const auto &samples = fx.tracker(host, id).points[0].samples;
    QVERIFY(samples.contains(10 * fx.frame));
    QVERIFY(samples.value(10 * fx.frame).userKey);
    QVERIFY(samples.value(10 * fx.frame).pos.x() > 0.55);
    QVERIFY(!samples.contains(20 * fx.frame));
    const auto &xKeys = fx.clipById(maskId)->mask.keyframes.value(QStringLiteral("x"));
    QVERIFY(qAbs(xKeys.evaluateAt(10 * fx.frame) - samples.value(10 * fx.frame).pos.x()) < 1e-6);
}

void EditorStateTest::trackingFollowFromTheFollowersSide()
{
    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString host = QStringLiteral("clip-0");
    state.addTextClip(QStringLiteral("Tag"), 0.0);
    QString textId;
    for (const drift::Track &track : state.project()->tracks()) {
        for (const drift::Clip &clip : track.clips) {
            if (clip.type == drift::ClipType::Text)
                textId = clip.id;
        }
    }
    QVERIFY(!textId.isEmpty());
    state.setPlayheadUs(5 * fx.frame);

    const drift::TrackerClipRef below = state.tracking()->videoUnder(textId);
    QCOMPARE(below.clipId, host);
    QCOMPARE(below.name, fx.clipById(host)->name);
    QCOMPARE(state.tracking()->videoUnder(host).track, -1);
    QCOMPARE(state.tracking()->videoUnder(QStringLiteral("missing")).track, -1);
    QCOMPARE(state.tracking()->clipRefById(host).name, fx.clipById(host)->name);

    const QString id = state.tracking()->followWithNewTracker(host, textId, 0.4, 0.5);
    QVERIFY(!id.isEmpty());
    const drift::MotionTracker &tracker = fx.tracker(host, id);
    QCOMPARE(tracker.targets.size(), 1);
    QCOMPARE(tracker.targets.first().clipId, textId);
    QCOMPARE(tracker.targets.first().mode, drift::TrackerTarget::Mode::FollowClip);

    const QList<drift::TrackerDriver> driving = state.tracking()->trackersDriving(textId);
    QCOMPARE(driving.size(), 1);
    QCOMPARE(driving.first().hostClipId, host);
    QCOMPARE(driving.first().trackerId, id);
    QVERIFY(state.tracking()->trackersDriving(host).isEmpty());

    state.undo();
    QVERIFY(state.tracking()->trackersDriving(textId).isEmpty());
    QVERIFY(state.tracking()->trackers(host).isEmpty());

    state.redo();
    state.tracking()->removeTarget(host, id, textId);
    QVERIFY(state.tracking()->trackersDriving(textId).isEmpty());
}

namespace {

QString addCutout(AppController &state, TrackingFixture &fx, const QString &host, bool people = false)
{
    int t = 0;
    int c = 0;
    fx.clipById(host, &t, &c);
    drift::Mask cutout = drift::fullFrameMediaMask(
        QDir(drift::matteCacheDir()).filePath(QStringLiteral("test-cutout-%1.mkv").arg(QUuid::createUuid().toString(QUuid::WithoutBraces))));
    if (people)
        cutout.mediaFgrPath = QDir(drift::matteCacheDir()).filePath(QStringLiteral("test-cutout-fgr.mkv"));
    const drift::ClipRef added = drift::addLinkedMask(*state.project(), t, c, cutout);
    return state.project()->tracks().at(added.trackIndex).clips.at(added.clipIndex).id;
}

} // namespace

// Brush strokes on a selected AI cutout paint a PNG for the playhead's matte frame instead of a
// new matte: gray is the corrected coverage, alpha how much was painted.
void EditorStateTest::maskingBrushFixesACutoutFrameAsAPatch()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString host = QStringLiteral("clip-0");
    const QString cutoutId = addCutout(state, fx, host);
    state.selectClipById(cutoutId);
    MaskingController *masking = state.masking();
    QVERIFY(masking->hasSelectedCutoutMask(0, 0) || masking->hasSelectedCutoutMask(1, 0));
    QVERIFY(!masking->hasCutoutPatchAtPlayhead(cutoutId));

    state.setPlayheadUs(5 * fx.frame);
    const drift::TimeUs mediaUs = masking->cutoutMediaUs(cutoutId);
    QCOMPARE(mediaUs, 5 * fx.frame);

    const auto strokeAcross = [&](double y, bool erase) {
        QVERIFY(masking->strokeBegin(host, 100, y * 200, 400, 200, erase));
        masking->strokeAdd(300, y * 200, 1.0);
        masking->strokeEnd();
        QVERIFY(masking->waitForBrushSaves());
    };
    const auto cutoutMask = [&]() { return fx.clipById(cutoutId)->mask; };
    const int tracksBefore = state.project()->tracks().size();

    strokeAcross(0.25, false);
    QCOMPARE(state.project()->tracks().size(), tracksBefore);
    QCOMPARE(cutoutMask().mediaPatches.size(), 1);
    QCOMPARE(cutoutMask().mediaPatches.firstKey(), mediaUs);
    QVERIFY(cutoutMask().mediaPath.endsWith(QStringLiteral(".mkv")));
    QVERIFY(masking->hasCutoutPatchAtPlayhead(cutoutId));
    const QString first = cutoutMask().mediaPatches.first();
    QImage patch(first);
    QVERIFY(!patch.isNull());
    patch = patch.convertToFormat(QImage::Format_ARGB32);
    QVERIFY(qAlpha(patch.pixel(patch.width() / 2, patch.height() / 4)) > 240);
    QVERIFY(qGray(patch.pixel(patch.width() / 2, patch.height() / 4)) > 240);
    QCOMPARE(qAlpha(patch.pixel(patch.width() / 2, patch.height() * 3 / 4)), 0);

    // An erase stroke elsewhere joins the same frame's patch and leaves the first stroke alone.
    strokeAcross(0.75, true);
    QCOMPARE(cutoutMask().mediaPatches.size(), 1);
    QVERIFY(cutoutMask().mediaPatches.first() != first);
    QImage both = QImage(cutoutMask().mediaPatches.first()).convertToFormat(QImage::Format_ARGB32);
    QVERIFY(qAlpha(both.pixel(both.width() / 2, both.height() / 4)) > 240);
    QVERIFY(qGray(both.pixel(both.width() / 2, both.height() / 4)) > 240);
    QVERIFY(qAlpha(both.pixel(both.width() / 2, both.height() * 3 / 4)) > 240);
    QVERIFY(qGray(both.pixel(both.width() / 2, both.height() * 3 / 4)) < 15);

    // A stroke on another frame keeps its own patch.
    state.setPlayheadUs(9 * fx.frame);
    strokeAcross(0.5, false);
    QCOMPARE(cutoutMask().mediaPatches.size(), 2);
    QVERIFY(cutoutMask().mediaPatches.contains(9 * fx.frame));

    // One undo step per stroke.
    state.undo();
    QCOMPARE(cutoutMask().mediaPatches.size(), 1);
    QVERIFY(!cutoutMask().mediaPatches.contains(9 * fx.frame));

    // Clearing the fix on the frame at the playhead is one undo step as well.
    state.setPlayheadUs(5 * fx.frame);
    masking->clearCutoutPatch(cutoutId);
    QVERIFY(cutoutMask().mediaPatches.isEmpty());
    QVERIFY(!masking->hasCutoutPatchAtPlayhead(cutoutId));
    state.undo();
    QCOMPARE(cutoutMask().mediaPatches.size(), 1);

    // The saved project keeps the fix.
    const auto loadedParsed = drift::Project::fromJson(state.project()->toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    int lt = 0;
    int lc = 0;
    QVERIFY(drift::mcpdetail::findClipById(loaded, cutoutId, &lt, &lc));
    QCOMPARE(loaded.tracks().at(lt).clips.at(lc).mask.mediaPatches.size(), 1);
}

void EditorStateTest::maskingCutoutPatchSurvivesInspectorEdits()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    AssetLibrary library;
    AppController state(&library);
    TrackingFixture fx(&state);
    const QString host = QStringLiteral("clip-0");
    const QString cutoutId = addCutout(state, fx, host);
    int t = 0;
    int c = 0;
    fx.clipById(cutoutId, &t, &c);
    state.project()->tracks()[t].clips[c].mask.mediaPatches.insert(5 * fx.frame, QStringLiteral("/tmp/fix.png"));

    // The inspector hands the mask back as a map that has no patches in it.
    drift::MaskView map = drift::appdetail::maskToView(fx.clipById(cutoutId)->mask);
    map.invert = true;
    state.setClipMask(t, c, map);
    const drift::Mask edited = fx.clipById(cutoutId)->mask;
    QVERIFY(edited.invert);
    QCOMPARE(edited.mediaPatches.size(), 1);
    QCOMPARE(edited.mediaPatches.firstKey(), 5 * fx.frame);
}

// A transition draws both clips across a window centred on the cut, so a bake inside one half
// depends on the clip on the other side, which does not overlap the bake's range.
void EditorStateTest::bakeFingerprintTracksTransitionPartner()
{
    drift::Project project;
    project.setResolution(1280, 720);
    project.setFps(30);
    project.tracks().clear();
    drift::Track track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    track.id = QStringLiteral("t1");
    drift::Clip a = boxShape(QStringLiteral("a"), QRectF(0, 0, 100, 100)); // 0 s – 5 s
    drift::Clip b = boxShape(QStringLiteral("b"), QRectF(0, 0, 100, 100));
    b.timelineStart = drift::secondsToUs(5.0);                                // 5 s – 10 s
    track.clips = {a, b};
    drift::Transition crossfade;
    crossfade.id = QStringLiteral("x");
    crossfade.fromClipId = QStringLiteral("a");
    crossfade.toClipId = QStringLiteral("b");
    crossfade.durationUs = drift::secondsToUs(0.5); // window 4.75 s – 5.25 s
    track.transitions = {crossfade};
    project.tracks().append(track);

    // Frames at 30 fps: the cut is frame 150.
    const QByteArray incomingHalf = drift::bakeFingerprint(project, 150, 156); // 5.0 s – 5.2 s
    const QByteArray outgoingHalf = drift::bakeFingerprint(project, 144, 150); // 4.8 s – 5.0 s
    const QByteArray earlyA = drift::bakeFingerprint(project, 0, 60);          // outside the window
    const QByteArray lateB = drift::bakeFingerprint(project, 240, 300);        // outside the window

    // Editing the outgoing clip stales the bake inside the incoming half...
    project.tracks()[0].clips[0].opacity.setKeyframe(0, 0.5);
    QVERIFY(drift::bakeFingerprint(project, 150, 156) != incomingHalf);
    // ...but not one of B outside the window.
    QCOMPARE(drift::bakeFingerprint(project, 240, 300), lateB);
    project.tracks()[0].clips[0].opacity = a.opacity;
    QCOMPARE(drift::bakeFingerprint(project, 150, 156), incomingHalf);

    // And the other way round.
    project.tracks()[0].clips[1].opacity.setKeyframe(0, 0.5);
    QVERIFY(drift::bakeFingerprint(project, 144, 150) != outgoingHalf);
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), earlyA);
    project.tracks()[0].clips[1].opacity = b.opacity;

    // Disabling the other side drops the transition there, so that stales it too.
    project.tracks()[0].clips[0].enabled = false;
    QVERIFY(drift::bakeFingerprint(project, 150, 156) != incomingHalf);
    project.tracks()[0].clips[0].enabled = true;
    QCOMPARE(drift::bakeFingerprint(project, 150, 156), incomingHalf);
}

// A transition draws only across its window, so its settings count toward a bake only when that
// window overlaps the bake's range, even when one of its clips does. That it exists still counts.
void EditorStateTest::bakeFingerprintTracksTransitionsByWindow()
{
    drift::Project project;
    project.setResolution(1280, 720);
    project.setFps(30);
    project.tracks().clear();
    drift::Track track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    track.id = QStringLiteral("t1");
    drift::Clip a = boxShape(QStringLiteral("a"), QRectF(0, 0, 100, 100)); // 0 s – 5 s
    drift::Clip b = boxShape(QStringLiteral("b"), QRectF(0, 0, 100, 100));
    b.timelineStart = drift::secondsToUs(5.0);                                // 5 s – 10 s
    drift::Clip c = boxShape(QStringLiteral("c"), QRectF(0, 0, 100, 100));
    c.timelineStart = drift::secondsToUs(10.0);                               // 10 s – 15 s
    track.clips = {a, b, c};
    drift::Transition first;
    first.id = QStringLiteral("x");
    first.fromClipId = QStringLiteral("a");
    first.toClipId = QStringLiteral("b");
    first.durationUs = drift::secondsToUs(1.0); // window 4.5 s – 5.5 s
    drift::Transition second;
    second.id = QStringLiteral("y");
    second.fromClipId = QStringLiteral("b");
    second.toClipId = QStringLiteral("c");
    second.durationUs = drift::secondsToUs(1.0); // window 9.5 s – 10.5 s
    track.transitions = {first, second};
    project.tracks().append(track);
    auto transitions = [&]() -> QList<drift::Transition> & { return project.tracks()[0].transitions; };

    const QByteArray middle = drift::bakeFingerprint(project, 180, 240); // 6 s – 8 s, only B, no window
    const QByteArray cut = drift::bakeFingerprint(project, 144, 156);    // 4.8 s – 5.2 s, inside x

    transitions()[0].kindId = QStringLiteral("wipe_left");
    QCOMPARE(drift::bakeFingerprint(project, 180, 240), middle);
    QVERIFY(drift::bakeFingerprint(project, 144, 156) != cut);
    transitions()[0] = first;
    transitions()[0].parameters.insert(QStringLiteral("softness"), 0.3);
    QCOMPARE(drift::bakeFingerprint(project, 180, 240), middle);
    QVERIFY(drift::bakeFingerprint(project, 144, 156) != cut);
    transitions()[0] = first;
    transitions()[0].easingCurve = drift::FadeCurve::Smooth;
    QCOMPARE(drift::bakeFingerprint(project, 180, 240), middle);
    QVERIFY(drift::bakeFingerprint(project, 144, 156) != cut);
    transitions()[0] = first;
    QCOMPARE(drift::bakeFingerprint(project, 144, 156), cut);

    transitions()[1].kindId = QStringLiteral("wipe_left");
    QCOMPARE(drift::bakeFingerprint(project, 180, 240), middle);
    QCOMPARE(drift::bakeFingerprint(project, 144, 156), cut);
    transitions()[1] = second;

    transitions()[0].durationUs = drift::secondsToUs(2.0); // 4 s – 6 s: touches the range's start
    QCOMPARE(drift::bakeFingerprint(project, 180, 240), middle);
    transitions()[0].durationUs = drift::secondsToUs(2.2); // 3.9 s – 6.1 s
    QVERIFY(drift::bakeFingerprint(project, 180, 240) != middle);
    transitions()[0] = first;
    QCOMPARE(drift::bakeFingerprint(project, 180, 240), middle);

    transitions()[1].durationUs = drift::secondsToUs(4.0); // 8 s – 12 s: touches the range's end
    QCOMPARE(drift::bakeFingerprint(project, 180, 240), middle);
    transitions()[1].durationUs = drift::secondsToUs(4.2); // 7.9 s – 12.1 s
    QVERIFY(drift::bakeFingerprint(project, 180, 240) != middle);
    transitions()[1] = second;
    QCOMPARE(drift::bakeFingerprint(project, 180, 240), middle);

    // A far transition still counts by being there: the clip at its cut drops its own audio fade
    // (audioTransitionEdgeFor), and audio-reactive visuals in range read that audio. So taking its
    // window away, or removing it, stales a bake over either of its clips.
    // Sliding C back over B's end keeps y's window (9.9 s – 10 s, still outside the range) but
    // the clips now overlap instead of meeting at a cut, so y no longer takes B's audio fade.
    project.tracks()[0].clips[2].timelineStart = drift::secondsToUs(9.9);
    QVERIFY(drift::bakeFingerprint(project, 180, 240) != middle);
    project.tracks()[0].clips[2].timelineStart = drift::secondsToUs(10.0);
    QCOMPARE(drift::bakeFingerprint(project, 180, 240), middle);
    transitions()[1].durationUs = 0; // a butt cut with no duration has no window
    QVERIFY(drift::bakeFingerprint(project, 180, 240) != middle);
    QVERIFY(drift::bakeFingerprint(project, 144, 156) != cut);
    transitions()[1] = second;
    QCOMPARE(drift::bakeFingerprint(project, 180, 240), middle);
    transitions().removeAt(1);
    QVERIFY(drift::bakeFingerprint(project, 180, 240) != middle);
    QVERIFY(drift::bakeFingerprint(project, 144, 156) != cut);
    // A clip with no transition at either cut is not touched by them: a bake over C alone
    // (11 s – 14 s) doesn't see x come and go.
    const QByteArray onlyC = drift::bakeFingerprint(project, 330, 420);
    transitions().removeAt(0);
    QCOMPARE(drift::bakeFingerprint(project, 330, 420), onlyC);
}

void EditorStateTest::bakeFingerprintTracksRangeEdits()
{
    drift::Project project;
    project.setResolution(1280, 720);
    project.setFps(30);
    project.tracks().clear();
    for (const QString &id : {QStringLiteral("t1"), QStringLiteral("t2")}) {
        drift::Track track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
        track.id = id;
        project.tracks().append(track);
    }
    drift::Clip inside = boxShape(QStringLiteral("in"), QRectF(0, 0, 100, 100));
    drift::Clip outside = boxShape(QStringLiteral("out"), QRectF(0, 0, 100, 100));
    outside.timelineStart = drift::secondsToUs(10.0);
    project.tracks()[0].clips.append(inside);
    project.tracks()[1].clips.append(outside);

    const QByteArray original = drift::bakeFingerprint(project, 0, 60);
    QCOMPARE(original.size(), 32);
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), original);

    project.tracks()[0].clips[0].opacity.setKeyframe(0, 0.5);
    const QByteArray edited = drift::bakeFingerprint(project, 0, 60);
    QVERIFY(edited != original);

    project.tracks()[1].clips[0].opacity.setKeyframe(0, 0.25);
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), edited);

    project.tracks()[0].name = QStringLiteral("renamed");
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), edited);

    project.tracks()[0].clips[0].opacity = inside.opacity;
    project.tracks()[1].clips[0].opacity = outside.opacity;
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), original);

    QVERIFY(drift::bakeFingerprint(project, 0, 60) != drift::bakeFingerprint(project, 300, 360));
    project.setResolution(1920, 1080);
    QVERIFY(drift::bakeFingerprint(project, 0, 60) != original);
}

void EditorStateTest::unsafeProjectIdStaysInItsFolders()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString evilKey = drift::projectPathKey(QStringLiteral("../x"));
    const QString outside = QDir(drift::cacheRoot()).filePath(QStringLiteral("x.driftbake"));
    const QString bakeFile =
        QDir(drift::cacheRoot()).filePath(QStringLiteral("bakes/") + evilKey + QStringLiteral(".driftbake"));
    const auto cleanup = qScopeGuard([&] {
        QFile::remove(outside);
        QFile::remove(bakeFile);
        QDir(QDir(appData).filePath(QStringLiteral("projects/") + evilKey)).removeRecursively();
        QDir(QDir(appData).filePath(QStringLiteral("projects/") + drift::projectPathKey(QStringLiteral("../evil"))))
            .removeRecursively();
        QStandardPaths::setTestModeEnabled(false);
    });

    // Where the unsanitised id "../x" would have pointed the bake file: a file that isn't one.
    QVERIFY(QDir().mkpath(QFileInfo(outside).absolutePath()));
    {
        QFile planted(outside);
        QVERIFY(planted.open(QIODevice::WriteOnly | QIODevice::Truncate));
        planted.write("not a bake");
    }

    AssetLibrary library;
    TestController state(&library);
    drift::Project &project = *state.project();
    drift::Track track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    track.id = QStringLiteral("s1");
    track.clips.append(boxShape(QStringLiteral("in"), QRectF(0, 0, 100, 100)));
    project.tracks().append(track);
    project.setId(QStringLiteral("../x"));
    state.notifyTracksChanged();
    QCOMPARE(readFile(outside), QByteArray("not a bake"));

    project.setWorkAreaInUs(0);
    project.setWorkAreaOutUs(drift::secondsToUs(1.0));
    state.bakes()->bakeWorkArea();
    state.bakes()->cancelBake();
    QTRY_VERIFY_WITH_TIMEOUT(!state.bakes()->busy(), 120000);
    QCOMPARE(readFile(outside), QByteArray("not a bake"));
    QVERIFY(QFile::exists(bakeFile));
    state.bakes()->deleteAllBakes();

    const QString projects = QDir::cleanPath(appData + QStringLiteral("/projects"));
    const QString media = AppController::projectMediaDir(QStringLiteral("../evil"));
    QVERIFY(QDir::cleanPath(media).startsWith(projects + QLatin1Char('/')));
    const QString edited = drift::newEditedMediaPath(QStringLiteral("../evil"), QStringLiteral("video"));
    QVERIFY(QDir::cleanPath(QFileInfo(edited).absolutePath()).startsWith(projects + QLatin1Char('/')));
    QVERIFY(!QFileInfo::exists(QDir(appData).filePath(QStringLiteral("evil"))));
}

void EditorStateTest::bakeFingerprintIgnoresMixAndExportFlags()
{
    drift::Project project;
    project.setResolution(1280, 720);
    project.setFps(30);
    project.tracks().clear();
    for (const QString &id : {QStringLiteral("t1"), QStringLiteral("t2")}) {
        drift::Track track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
        track.id = id;
        project.tracks().append(track);
    }
    drift::Clip outside = boxShape(QStringLiteral("out"), QRectF(0, 0, 100, 100));
    outside.timelineStart = drift::secondsToUs(10.0);
    project.tracks()[0].clips.append(boxShape(QStringLiteral("in"), QRectF(0, 0, 100, 100)));
    project.tracks()[1].clips.append(outside);

    const QByteArray original = drift::bakeFingerprint(project, 0, 60);
    const QByteArray later = drift::bakeFingerprint(project, 300, 360);
    // Heard, not seen: mute, solo and exclude from export on a non-audio track keep the bake fresh.
    project.tracks()[0].muted = true;
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), original);
    project.tracks()[0].solo = true;
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), original);
    project.tracks()[0].excludeFromExport = true;
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), original);
    project.tracks()[1].muted = true;
    project.tracks()[1].solo = true;
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), original);
    // Hiding the track drawn in the range does stale it.
    project.tracks()[0].hidden = true;
    QVERIFY(drift::bakeFingerprint(project, 0, 60) != original);
    project.tracks()[0].hidden = false;
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), original);
    // A track with nothing in the range: hiding it or adding an empty one changes nothing there...
    project.tracks()[1].hidden = true;
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), original);
    drift::Track empty{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    empty.id = QStringLiteral("t3");
    project.tracks().insert(0, empty);
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), original);
    // ...but it does over its own clip's range.
    QVERIFY(drift::bakeFingerprint(project, 300, 360) != later);
    // Muting or soloing an Audio or Video track changes the Timeline mix audio-reactive visuals read,
    // so it does stale a bake whose range holds a clip on it.
    drift::Track audio{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    audio.id = QStringLiteral("a1");
    audio.clips.append(boxShape(QStringLiteral("snd"), QRectF(0, 0, 100, 100)));
    project.tracks().append(audio);
    const QByteArray withAudio = drift::bakeFingerprint(project, 0, 60);
    project.tracks().last().muted = true;
    QVERIFY(drift::bakeFingerprint(project, 0, 60) != withAudio);
    project.tracks().last().muted = false;
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), withAudio);
    project.tracks().last().solo = true;
    QVERIFY(drift::bakeFingerprint(project, 0, 60) != withAudio);
    project.tracks().last().solo = false;
    QCOMPARE(drift::bakeFingerprint(project, 0, 60), withAudio);
}

void EditorStateTest::bakeStaysFreshAfterMuteSoloAndExclude()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftEditorStateTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftEditorStateTest"));
    // cacheRoot() is fixed once per process: always remove the file.
    const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString path = QDir(drift::cacheRoot()).filePath(QStringLiteral("bakes/%1.driftbake").arg(uuid));
    const auto cleanup = qScopeGuard([&] {
        QFile::remove(path);
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });

    AssetLibrary library;
    TestController state(&library);
    state.project()->tracks().clear();
    for (const QString &id : {QStringLiteral("t1"), QStringLiteral("t2")}) {
        drift::Track track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
        track.id = id;
        state.project()->tracks().append(track);
    }
    state.project()->tracks()[0].clips.append(boxShape(QStringLiteral("in"), QRectF(0, 0, 100, 100)));
    state.project()->setId(uuid);
    const int fps = state.project()->fps();
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    {
        auto file = drift::BakeFile::open(path);
        QVERIFY(file);
        const QString id = file->beginBake(0, fps, 2, 2, 1, QByteArrayLiteral("x"),
                                           drift::bakeFingerprint(*state.project(), 0, fps));
        QVERIFY(!id.isEmpty());
        QVERIFY(file->appendGop(id, 0, QByteArray(fps, 'x'), QVector<quint32>(fps, 1)));
        QVERIFY(file->commit());
    }
    state.notifyTracksChanged();
    QCOMPARE(state.bakes()->bakes().size(), 1);
    QVERIFY(state.bakes()->staleBakesIn(0, 1e9).isEmpty());

    state.setTrackMuted(0, true);
    QVERIFY(state.bakes()->staleBakesIn(0, 1e9).isEmpty());
    state.setTrackSolo(0, true);
    QVERIFY(state.bakes()->staleBakesIn(0, 1e9).isEmpty());
    state.setTrackExcludedFromExport(0, true);
    QVERIFY(state.bakes()->staleBakesIn(0, 1e9).isEmpty());
    state.setTrackMuted(1, true);
    state.setTrackSolo(1, true);
    state.setTrackExcludedFromExport(1, true);
    QVERIFY(state.bakes()->staleBakesIn(0, 1e9).isEmpty());

    // Hiding the track with nothing in the bake's range leaves it fresh too.
    state.setTrackHidden(1, true);
    QVERIFY(state.bakes()->staleBakesIn(0, 1e9).isEmpty());
    state.undo();

    state.setTrackHidden(0, true);
    QCOMPARE(state.bakes()->staleBakesIn(0, 1e9).size(), 1);
    state.undo();
    QVERIFY(state.bakes()->staleBakesIn(0, 1e9).isEmpty());
}

// A transform layer covers tracks by position down to its span-end track, so moving that track
// (which has nothing in the range) past an in-range track changes what the layer moves.
void EditorStateTest::bakeFingerprintTracksTransformSpanEndMoves()
{
    drift::Project project;
    project.setResolution(1280, 720);
    project.setFps(30);
    project.tracks().clear();
    drift::Track layer{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    layer.id = QStringLiteral("L");
    layer.adjustmentScope = drift::AdjustmentScope::Range;
    layer.spanEndTrackId = QStringLiteral("E");
    drift::Track a{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    a.id = QStringLiteral("A");
    drift::Track e{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    e.id = QStringLiteral("E");
    drift::Track b{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    b.id = QStringLiteral("B");
    layer.clips.append(boxShape(QStringLiteral("l"), QRectF(0, 0, 100, 100)));
    a.clips.append(boxShape(QStringLiteral("a"), QRectF(0, 0, 100, 100)));
    b.clips.append(boxShape(QStringLiteral("b"), QRectF(0, 0, 100, 100)));
    drift::Clip far = boxShape(QStringLiteral("e"), QRectF(0, 0, 100, 100));
    far.timelineStart = drift::secondsToUs(10.0);
    e.clips.append(far);
    project.tracks() = {layer, a, e, b};
    QVERIFY(project.tracks()[0].isTransformLayer());

    const QByteArray before = drift::bakeFingerprint(project, 0, 60);
    project.tracks().move(2, 3);
    QVERIFY(drift::bakeFingerprint(project, 0, 60) != before);
}

namespace {
void addProResTestAsset(drift::Project &project, AssetLibrary &library, const QString &id, const QString &path)
{
    drift::MediaAsset asset;
    asset.id = id;
    asset.kind = drift::MediaKind::Video;
    asset.path = path;
    asset.name = QFileInfo(path).completeBaseName();
    asset.durationUs = 4 * drift::kUsPerSecond;
    asset.width = 320;
    asset.height = 240;
    asset.fps = 30.0;
    asset.hasAudio = true;
    asset.hasAudioKnown = true;
    project.assets().insert(asset.id, asset);
    project.assetOrder().append(asset.id);

    drift::Clip clip;
    clip.id = QStringLiteral("clip-") + id;
    clip.assetId = id;
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    drift::Track track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .number = 0, .muted = false, .hidden = false, .locked = false, .solo = false, .excludeFromExport = false, .generatedBy = {}, .volume = 1.0, .pan = 0.0, .clipDisplay = drift::Track::ClipDisplay::Both, .showChannelWaveforms = false, .heightScale = 1.0, .lanesCollapsed = false, .adjustmentScope = drift::AdjustmentScope::AllBelow, .parentTrackId = {}, .spanEndTrackId = {}};
    track.id = QStringLiteral("track-") + id;
    track.clips.append(clip);
    project.tracks().append(track);
    library.setProject(&project);
}
} // namespace

void EditorStateTest::convertToProResTranscodesAndRelinks()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("test_clip.mp4"));
    if (!makeSourceLabFixture(source)) {
        QSKIP("ffmpeg not available to make test fixture");
    }

    AssetLibrary library;
    AppController state(&library);
    drift::Project &project = *state.project();
    addProResTestAsset(project, library, QStringLiteral("vid-1"), source);

    QSignalSpy spy(state.bin(), &MediaBinController::proresTranscodeFinished);
    state.bin()->convertToProRes({QStringLiteral("vid-1")});

    QVERIFY(spy.wait(20000));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toInt(), 1); // 1 succeeded
    QCOMPARE(spy.at(0).at(1).toInt(), 0); // 0 failed

    const drift::MediaAsset *updated = project.asset(QStringLiteral("vid-1"));
    QVERIFY(updated != nullptr);
    QVERIFY(updated->path.endsWith(QStringLiteral(".mov")));
    QVERIFY(QFile::exists(updated->path));
    QVERIFY(QFile::exists(source));
    QVERIFY(updated->editFriendly);
    QCOMPARE(updated->codecName, QStringLiteral("prores"));
    QString clipPath;
    for (const drift::Track &track : project.tracks()) {
        for (const drift::Clip &c : track.clips) {
            if (c.assetId == QLatin1String("vid-1"))
                clipPath = c.path;
        }
    }
    QCOMPARE(clipPath, updated->path);
}

void EditorStateTest::convertToProResNeverTouchesExistingFiles()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString movSource = dir.filePath(QStringLiteral("clip_a.mov"));
    const QString mp4Source = dir.filePath(QStringLiteral("clip_b.mp4"));
    if (!makeSourceLabFixture(movSource) || !makeSourceLabFixture(mp4Source))
        QSKIP("ffmpeg not available to make test fixture");
    const QString stray = dir.filePath(QStringLiteral("clip_b.mov"));
    {
        QFile file(stray);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(2 * 1024 * 1024, 'x'));
    }
    const QFileInfo movBefore(movSource);
    const qint64 movSize = movBefore.size();
    const QDateTime movModified = movBefore.lastModified();

    AssetLibrary library;
    AppController state(&library);
    drift::Project &project = *state.project();
    addProResTestAsset(project, library, QStringLiteral("a"), movSource);
    addProResTestAsset(project, library, QStringLiteral("b"), mp4Source);

    QSignalSpy spy(state.bin(), &MediaBinController::proresTranscodeFinished);
    state.bin()->convertToProRes({QStringLiteral("a"), QStringLiteral("b")});

    QVERIFY(spy.wait(30000));
    QCOMPARE(spy.at(0).at(0).toInt(), 2);
    QCOMPARE(spy.at(0).at(1).toInt(), 0);

    const QFileInfo movAfter(movSource);
    QCOMPARE(movAfter.size(), movSize);
    QCOMPARE(movAfter.lastModified(), movModified);
    QCOMPARE(QFileInfo(stray).size(), qint64(2 * 1024 * 1024));

    const drift::MediaAsset *a = project.asset(QStringLiteral("a"));
    const drift::MediaAsset *b = project.asset(QStringLiteral("b"));
    QVERIFY(a && b);
    QVERIFY(a->path != movSource);
    QVERIFY(b->path != stray);
    QVERIFY(a->path != b->path);
    QCOMPARE(a->codecName, QStringLiteral("prores"));
    QCOMPARE(b->codecName, QStringLiteral("prores"));
}

void EditorStateTest::loadVegasProjectViaInterchange()
{
    const QString testVeg = QDir(QStringLiteral(QT_TESTCASE_SOURCEDIR "/data")).filePath(QStringLiteral("sample.veg"));
    if (!QFile::exists(testVeg)) {
        QSKIP("Sample .veg file not present");
    }

    AssetLibrary library;
    AppController state(&library);
    QSignalSpy imported(state.interchange(), &InterchangeController::importFinished);

    state.interchange()->analyze(QUrl::fromLocalFile(testVeg));
    QTRY_VERIFY_WITH_TIMEOUT(!state.interchange()->busy(), 10000);
    QVERIFY(state.interchange()->analysis().ok);
    state.interchange()->importAnalyzed();
    QTRY_COMPARE_WITH_TIMEOUT(imported.count(), 1, 10000);
    QVERIFY(imported.at(0).at(0).toBool());
    QVERIFY(state.tracks().size() >= 1);
    QVERIFY(!state.project()->assets().isEmpty());
}

namespace {
const drift::Clip &secondClip(AppController &state)
{
    return state.project()->tracks().at(0).clips.at(1);
}
} // namespace

// Clip 1 of appendTwoVideoClips spans 2..6 s, so 3 s on the timeline is 1 s into it.
void EditorStateTest::editRuleStaticWithRecordOffSetsStaticValue()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.setRecordKeyframes(false);
    state.setPlayheadSeconds(3.0);
    state.previewSetClipRotation(0, 1, 30.0);
    state.commitPreviewDrag();
    const drift::Clip &clip = secondClip(state);
    QVERIFY(!clip.rotation.isAnimated());
    QVERIFY(clip.rotation.hasStaticValue());
    QCOMPARE(clip.rotation.staticValue(), 30.0);
    QVERIFY(!state.clipAnimatedProperties(0, 1).contains(QStringLiteral("rotation")));
}

void EditorStateTest::editRuleStaticWithRecordOnMakesFirstKey()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.setRecordKeyframes(true);
    const auto restore = qScopeGuard([&state] { state.setRecordKeyframes(false); });
    state.setPlayheadSeconds(3.0);
    state.previewSetClipRotation(0, 1, 30.0);
    state.commitPreviewDrag();
    const drift::Clip &clip = secondClip(state);
    QCOMPARE(clip.rotation.keyframes().keys(), QList<drift::TimeUs>{drift::secondsToUs(1.0)});
    QCOMPARE(clip.rotation.evaluateAt(drift::secondsToUs(1.0)), 30.0);
    QVERIFY(state.clipAnimatedProperties(0, 1).contains(QStringLiteral("rotation")));
}

void EditorStateTest::editRuleOnKeyUpdatesThatKey()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.setRecordKeyframes(false);
    QVERIFY(state.setClipKeyframe(0, 1, QStringLiteral("rotation"), 2.5, 10.0));
    QVERIFY(state.setClipKeyframe(0, 1, QStringLiteral("rotation"), 4.0, 20.0));
    // Within the tolerance of the key at 2.5 s: that key moves, no third one appears.
    state.setPlayheadSeconds(2.5 + drift::usToSeconds(drift::kKeyframeToleranceUs) / 2.0);
    state.previewSetClipRotation(0, 1, 15.0);
    state.commitPreviewDrag();
    const drift::Clip &clip = secondClip(state);
    QCOMPARE(clip.rotation.keyframes().size(), 2);
    QCOMPARE(clip.rotation.keyframes().value(drift::secondsToUs(0.5)).value, 15.0);
}

void EditorStateTest::editRuleBetweenKeysAddsKey()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.setRecordKeyframes(false);
    QVERIFY(state.setClipKeyframe(0, 1, QStringLiteral("rotation"), 2.5, 10.0));
    QVERIFY(state.setClipKeyframe(0, 1, QStringLiteral("rotation"), 4.0, 20.0));
    // Record off, between keys: the edit is never refused, it adds a key at the playhead.
    state.setPlayheadSeconds(3.0);
    state.previewSetClipRotation(0, 1, 40.0);
    state.commitPreviewDrag();
    const drift::Clip &clip = secondClip(state);
    QCOMPARE(clip.rotation.keyframes().size(), 3);
    QCOMPARE(clip.rotation.keyframes().value(drift::secondsToUs(1.0)).value, 40.0);
}

void EditorStateTest::editRuleClampsKeyTimesToClip()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    QVERIFY(state.setClipKeyframe(0, 1, QStringLiteral("rotation"), 10.0, 5.0));
    QVERIFY(state.setClipKeyframe(0, 1, QStringLiteral("opacity"), 0.0, 0.5));
    const drift::Clip &clip = secondClip(state);
    QCOMPARE(clip.rotation.keyframes().keys(), QList<drift::TimeUs>{drift::secondsToUs(4.0)});
    QCOMPARE(clip.opacity.keyframes().keys(), QList<drift::TimeUs>{0});

    state.setRecordKeyframes(true);
    const auto restore = qScopeGuard([&state] { state.setRecordKeyframes(false); });
    state.setPlayheadSeconds(7.0);
    state.previewSetClipScale(0, 1, 2.0, 2.0);
    state.commitPreviewDrag();
    QCOMPARE(secondClip(state).scaleX.keyframes().keys(), QList<drift::TimeUs>{drift::secondsToUs(4.0)});
}

void EditorStateTest::explicitKeyOnStaticPropertyKeysIt()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.setRecordKeyframes(false);
    state.setPlayheadSeconds(3.0);
    state.previewSetClipRotation(0, 1, 30.0);
    state.commitPreviewDrag();
    QVERIFY(state.setClipKeyframe(0, 1, QStringLiteral("rotation"), 3.0, 30.0));
    const drift::Clip &clip = secondClip(state);
    QCOMPARE(clip.rotation.keyframes().keys(), QList<drift::TimeUs>{drift::secondsToUs(1.0)});
    QCOMPARE(clip.rotation.evaluateAt(0), 30.0);
    // Removing the only key falls back to the static value.
    state.removeClipKeyframe(0, 1, QStringLiteral("rotation"), 3.0);
    QVERIFY(!secondClip(state).rotation.isAnimated());
    QCOMPARE(secondClip(state).rotation.evaluateAt(0), 30.0);
}

void EditorStateTest::editRuleKeysOnlyChangedChannels()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.setRecordKeyframes(false);
    state.setPlayheadSeconds(3.0);
    state.previewSetClipPlacement(0, 1, 900.0, 500.0, 1.0, 1.0);
    state.commitPreviewDrag();
    state.setRecordKeyframes(true);
    const auto restore = qScopeGuard([&state] { state.setRecordKeyframes(false); });
    // A resize about the centre: only the scale moves, so only the scale keys.
    state.previewSetClipPlacement(0, 1, 900.0, 500.0, 1.5, 1.5);
    state.commitPreviewDrag();
    const drift::Clip &clip = secondClip(state);
    QVERIFY(clip.scaleX.isAnimated());
    QVERIFY(clip.scaleY.isAnimated());
    QVERIFY(!clip.positionX.isAnimated());
    QVERIFY(!clip.positionY.isAnimated());
    QCOMPARE(clip.positionX.staticValue(), 900.0);
}

void EditorStateTest::editRuleAnchorDragKeysAnchorAndPosition()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.setRecordKeyframes(true);
    const auto restore = qScopeGuard([&state] { state.setRecordKeyframes(false); });
    state.setPlayheadSeconds(3.0);
    // Only the anchor's x and the position's x move, but the four key together.
    const drift::ClipLayout layout = drift::clipLayoutAt(secondClip(state), drift::secondsToUs(1.0),
                                                         QSizeF(state.project()->width(), state.project()->height()));
    state.previewSetClipAnchor(0, 1, layout.anchorX + 100.0, layout.anchorY, layout.posX + 100.0, layout.posY);
    state.commitPreviewDrag();
    const drift::Clip &clip = secondClip(state);
    for (const drift::KeyframeTrack<double> *track : {&clip.anchorX, &clip.anchorY, &clip.positionX, &clip.positionY})
        QCOMPARE(track->keyframes().keys(), QList<drift::TimeUs>{drift::secondsToUs(1.0)});
    QCOMPARE(clip.anchorY.evaluateAt(0), layout.anchorY);
}

void EditorStateTest::typedValueFollowsEditRule()
{
    AssetLibrary library;
    AppController state(&library);
    appendTwoVideoClips(*state.project());
    state.setRecordKeyframes(false);
    // Static: the typed value is the static value, no key.
    QVERIFY(state.setClipPropertyValue(0, 1, QStringLiteral("opacity"), 3.0, 0.5));
    QVERIFY(!secondClip(state).opacity.isAnimated());
    QCOMPARE(secondClip(state).opacity.evaluateAt(0), 0.5);
    // Animated, between keys: a key at the playhead.
    QVERIFY(state.setClipKeyframe(0, 1, QStringLiteral("opacity"), 2.0, 0.2));
    QVERIFY(state.setClipKeyframe(0, 1, QStringLiteral("opacity"), 6.0, 1.0));
    QVERIFY(state.setClipPropertyValue(0, 1, QStringLiteral("opacity"), 3.0, 0.9));
    QCOMPARE(secondClip(state).opacity.keyframes().size(), 3);
    QCOMPARE(secondClip(state).opacity.keyframes().value(drift::secondsToUs(1.0)).value, 0.9);
}

QTEST_MAIN(EditorStateTest)
#include "tst_editorstate.moc"

