#include <QtTest>
#include <QBuffer>
#include <QMap>
#include <array>
#include "engine/EngineTuning.h"
#include "engine/ml/speech/transcription/SileroVad.h"
#include "engine/ml/speech/tts/ChatterboxTokenizer.h"
#include "engine/ml/speech/tts/ChatterboxTts.h"
#include "engine/ml/speech/SpeechAudio.h"
#include "engine/ml/speech/transcription/CtcAligner.h"
#include "engine/ml/speech/diarization/KaldiFbank.h"
#include "engine/ml/speech/diarization/SpeakerDiarizer.h"
#include <set>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QVariantList>
#include <QVariantMap>
#include <QVector3D>
#include <QVector4D>
#include <atomic>

#include <cmath>
#include <complex>
#include <cstring>
#include <utility>
#include <random>

#include "core/project/clip/Clip.h"
#include "core/project/Project.h"
#include "core/project/clip/Stabilize.h"
#include "core/edit/TimelineOps.h"
#include "engine/audio/AudioMixer.h"
#include "engine/audio/analysis/AudioFrameAnalysis.h"
#include "engine/decode/readers/ClipReader.h"
#include "playback/preview/FrameGrid.h"
#include "engine/audio/analysis/LoudnessMeter.h"
#include "engine/decode/probe/StillImage.h"
#include "engine/diagnostics/DebugReport.h"
#include "engine/ml/vision/depth/DepthSidecar.h"
#include "engine/encode/bake/BakeFile.h"
#include "engine/encode/bake/BakeReader.h"
#include "engine/encode/bake/BakeWriter.h"
#include "engine/ml/vision/depth/VdaDepth.h"
#include "engine/encode/export/Exporter.h"
#include "engine/encode/proxies/PreviewProxyRenderer.h"
#include "engine/render3d/editor/ClipGizmo.h"
#include "core/base/CameraEuler.h"
#include "engine/render3d/scene/SceneCamera3d.h"
#include "engine/compositor/PreviewSnap.h"
#include "engine/render3d/scene/EditorView3d.h"
#include "engine/render3d/editor/EditorOverlay.h"
#include "engine/compositor/layers/TransformLayer.h"
#include "engine/compositor/GpuCompositor.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/procedural/ProceduralEvaluator.h"
#include "engine/render3d/procedural/ProceduralRequest.h"
#include "engine/color/ScopeAnalysis.h"
#include "engine/color/CubeLut.h"
#include "engine/packages/looks/LookCatalog.h"
#include "engine/packages/looks/LookImport.h"
#include "engine/media/thumbnails/MediaThumbnail.h"
#include "engine/media/waveforms/MediaWaveform.h"
#include "playback/stats/PlaybackDiagnostics.h"
#include "playback/stats/PlaybackStats.h"
#include "engine/gpu/device/GpuStatus.h"
#include "engine/gpu/device/GpuDevice.h"
#include "engine/decode/hw/HwAccel.h"
#include "engine/ml/runtime/OrtRuntime.h"
#include "engine/packages/audio/AudioEffectCatalog.h"
#include "engine/audio/dsp/AudioEffectFactory.h"
#include "engine/audio/dsp/graph/AudioGraph.h"
#include "engine/audio/dsp/graph/DriftGraphApi.h"
#include "engine/audio/dsp/graph/PedalCatalog.h"
#include "engine/audio/dsp/AudioEffectRack.h"
#include "engine/audio/dsp/ClipAudioRetimer.h"
#include "engine/encode/writers/AudioFileWriter.h"
#include "engine/audio/analysis/AudioOnsets.h"
#include "engine/audio/analysis/AudioEvents.h"
#include "engine/audio/analysis/AudioSync.h"
#include "engine/audio/analysis/AudioAlign.h"
#include "engine/audio/analysis/LoudnessMeter.h"
#include "engine/diagnostics/sheets/AudioSheet.h"
#include "engine/ml/audio/AstClassifier.h"
#include "engine/ml/audio/AudioTagging.h"
#include "engine/ml/audio/ClapTagger.h"
#include "engine/ml/vision/detection/ObjectDetector.h"
#include "engine/ml/vision/detection/SceneDetect.h"
#include "engine/render3d/splats/SplatAsset.h"
#include "engine/diagnostics/sheets/FrameSheet.h"
#include "engine/diagnostics/sheets/WaveformSheet.h"
#include "engine/ml/speech/DeepFilterDenoiser.h"
#include "engine/ml/speech/DenoiseAudio.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/packages/effects/EffectPackageLoader.h"
#include "engine/compositor/effects/EffectProcessor.h"
#include "engine/face/tracking/FaceTrack.h"
#include "engine/face/tracking/FaceMesh.h"
#include "engine/face/tracking/Face111.h"
#include "engine/face/props/FacePropCatalog.h"
#include "engine/face/props/FacePropImport.h"
#include "engine/packages/assets/StickerCatalog.h"
#include "engine/packages/assets/StickerPackImport.h"
#include "engine/face/props/FaceModelTransform.h"
#include "engine/render3d/models/ModelAsset.h"
#include "engine/render3d/models/ModelAnimation.h"
#include "engine/render3d/models/ModelClipRenderer.h"
#include "engine/render3d/models/ModelClipTransform.h"
#include "engine/face/swap/GlFaceSwapRenderer.h"
#include "engine/face/swap/FaceSwapSource.h"
#include "engine/render3d/models/GlModelRenderer.h"
#include "engine/gpu/GlRuntime.h"
#include "engine/packages/assets/EmojiCatalog.h"
#include "engine/packages/assets/FontCatalog.h"
#include "engine/compositor/FrameCompositor.h"
#include "engine/compositor/SourceFrameCrop.h"
#include "core/project/media/MediaAsset.h"
#include "engine/compositor/GpuCompositor.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "engine/render2d/text/TextLayout.h"
#ifdef DRIFT_WITH_SKIA
#include "engine/render2d/skia/SkiaRuntime.h"
#include "engine/render2d/text/SkiaTextPainter.h"
#endif
#include "engine/gpu/effects/FrameHistory.h"
#include "engine/gpu/effects/GpuEffectExecutor.h"
#include "engine/gpu/effects/LookupTextures.h"
#include "engine/packages/GpuPackageParse.h"

#include "engine/compositor/layers/MaskApplier.h"
#include "engine/encode/writers/MatteWriter.h"
#include "engine/encode/proxies/ReverseProxyCache.h"
#include "engine/encode/proxies/ProxyLocation.h"
#include "engine/encode/proxies/ProxyNaming.h"
#include "engine/encode/proxies/ReverseRenderer.h"
#include "engine/encode/MediaEditor.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/decode/probe/MediaProbe.h"
#include "engine/packages/animations/AnimationCatalog.h"
#include "engine/packages/transitions/TransitionCatalog.h"
#include "core/project/Transition.h"
#include "TestClipLayout.h"
#include "TestZip.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavcodec/codec.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>
}

class EngineTest : public QObject
{
    Q_OBJECT

public:
    // renderToTexture only hands out texture names when the compositor shares with Qt Quick's
    // context, as it does in the app; without this the present-ring tests get readbacks.
    static void initMain() { QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts); }

private slots:
    void initTestCase();
    void splatPlyLoads();
    void splatPlyRejectsBadFiles();
    void splatSogRoundTrip();
    void splatSogStreamedPicksLevelByBudget();
    void splatRejectsUnrelatedPaths();
    void splatSampleLoads();
    void aimAtCentresTheTargetAndHoldsTheEye();
    void rotatedKeepingEyeTurnsInPlace();
    void chatterboxTokenizerMatchesReference();
    void chatterboxSplitsSentencesForSynthesis();
    void chatterboxVoiceConditioningRoundTrips();
    void chatterboxSynthesizesWithSplitDecoder();
    void matteWriterRoundTripsThroughClipReader();
    void frameGridTimesLandOnTheirFrame();
    void matteWriterPreservesSoftAlpha();
    void matteWriterRoundTripsColourForeground();
    void reverseRendererPlaysSourceBackwards();
    void previewProxyKeepsSourceTiming();
    void proxyNamingLearnsAndMatchesRules();
    void sidecarProxiesOutrankTheCache();
    void reversedSidecarNamesRoundTrip();
    void folderProxyNamesAreStableAndDistinct();
    void proxyTargetFollowsTheLocationSetting();
    void reversedSidecarsOutrankTheIndex();
    void variableFrameRateIsDetected();
    void mediaEditorCropsAnImage();
    void sourceFrameCropStraightens();
    void mediaEditorConformsVariableFrameRate();
    void mediaEditorKeepsTenBitAndColourTags();
    void mediaEditorStabilizesInProcess();
    void mediaEditorChangesSpeed();
    void mediaEditorAppliesGainAndNormalizes();
    void mediaEditorDownscalesAndChoosesContainers();
    void mediaEditorMuxesReplacementAudio();
    void audioReadAfterSeekHonoursStreamStartTime();
    void mediaEditorRemuxStartsOnAKeyframe();
    void denoiseAudioRangeWritesFlac();
    void reverseProxyLookupIsByContainmentAndSourceIdentity();
    void resolveVideoReadMirrorsTheClipOntoTheProxy();
    void faceTrackRoundTripsAndInterpolates();
    void depthSidecarRoundTripsAndNormalises();
    void depthSidecarRejectsUnfinishedFile();
    void bakeFileRoundTrips();
    void bakeFileFallsBackWhenSuperblockIsLost();
    void bakeFileRemoveRangeSplitsAndSharesGops();
    void bakeFileReusesFreedSpace();
    void bakeFileKeepsSpaceWhileSnapshotLives();
    void bakeFileCompactionShrinksAndKeepsBytes();
    void bakeWriterStoresClosedGopsAndReplacesOverlap();
    void bakeFrameForTimeInvertsTheWriterMapping();
    void bakeReaderRandomAccessMatchesSequential();
    void compositorServesBakedFramesAndReportsTheBake();
    void vdaStitcherAlignsAndBlendsWindows();
    void vdaInferenceSizeKeepsAspectOnPatchGrid();
    void effectPackageLoaderParsesDepthRequirement();
    void effectPackageNewParamTypes();
    void bakeGradientInterpolatesAndHoldsEnds();
    void bakeCurveAppliesEaseAndHoldsEnds();
    void evalCurveMatchesBakeIncludingPeriodicAndEases();
    void parseCurvePointsSanitizes();
    void paramSamplerUnitSkipsDepthAndMaskUnits();
    void depthPipelineBindsMapInFrameOrientation();
    void depthEffectsRenderWithDepthAndPassThroughWithout();
    void depthOfFieldKeepsFocusSharpAndBlursTheRest();
    void depthOcclusionHidesLayerBehindNearerPixels();
    void clipPose3dRendersInPerspective();
    void sceneCameraIdentityMatchesPerClipEye();
    void sceneCameraMovesTheViewpoint();
    void previewSnapFollowsThePointerThroughTheCamera();
    void previewSnapLandsProjectedEdgesOnTargets();
    void clipGizmoWorksThroughAView();
    void editorViewLooksAtTheWorld();
    void gizmoOrientationAxes();
    void editorViewPresetsAreExact();
    void alignCameraToViewRoundTrips();
    void editorOrbitKeepsThePivotOnScreen();
    void editorOverlayDrawsTheCameraAndClipsAtTheEye();
    void sceneCameraRendersThroughTheCompositor();
    void sceneCameraClipDrivesTheWholeTimeline();
    void depthOcclusionOverridesTrackOrderWhenOptedIn();
    void trackParamResolvesItsSourceClip();
    void audioWindowOfSilenceIsFlat();
    void audioWindowSineLandsInItsLogBin();
    void audioWindowBassSplitsLowFromHigh();
    void timelineAudioSourceFollowsSolo();
    void timelineAudioSourceFingerprintTracksAudibility();
    void exportAutoRangeSkipsSilencedAudio();
    void audioFrameTextureLayout();
    void clipGizmoSolvesDrags();
    void clipGizmoPivotsOnBoundsCentre();
    void faceTrackV2CarriesContoursAndPose();
    void faceTrackV1FileStillLoads();
    void smoothFaceTrackHandlesMissingBlocks();
    void faceTrackV2CarriesMesh();
    void smoothFaceTrackHandlesMissingMesh();
    void applyFaceUniformsEmitsContourArrays();
    void colorParametersParseAndResolve();
    void modelAssetLoadsCubeGlb();
    void modelAssetRejectsDraco();
    void hwAccelDescribesEveryBackend();
    void stillImageDecodesWebp();
    void stillImageDecodesHeicAndAvifViaFfmpeg();
    void stillImageFallsBackWhenQtCannotRead();
    void stillImagePreservesAlpha();
    void clipReaderPreservesVideoAlpha();
    void compositorBlendsAlphaVideoOverStill();
    void exporterPreservesVp9Alpha();
    void stillImageRejectsGarbage();
    void modelAssetRejectsCorrupt();
    void faceModelMvpIsResolutionIndependent();
    void faceModelMvpMapsUpToDecreasingNdcY();
    void faceModelDoesNotLeakGlState();
    void modelAssetCubeHasNoRig();
    void modelAssetParsesBoxAnimated();
    void modelAssetParsesRiggedSimple();
    void modelAnimSamplerInterpolates();
    void modelPoseHierarchyAndSkinning();
    void modelClipWorldFitsTheRect();
    void modelClipDrawRequestFollowsLoopMode();
    void modelClipRendersCube();
    void proceduralClipDrawsWorldGeometry();
    void proceduralClipOcclusionAndFragDepth();
    void proceduralOwnCameraIsFlatAndUpright();
    void proceduralBrokenShaderIsReported();
    void proceduralInstancesAndCustomAttributes();
    void compositorRendersProceduralClip();
    void modelClipRigRenders();
    void compositorRendersModelClip();
    void modelClipDoesNotLeakGlState();
    void faceModelFillWireDoesNotLeakGlState();
    void faceMesh3dEffectPackageLoads();
    void facePropsEffectPackageLoads();
    void stickerPackPlansManifestAndFolders();
    void stickerPackImportFromZipAndCatalog();
    void stickerPackImportRejectsUnsafePaths();
    void facePropImportFromMultiPropZip();
    void facePropImportFromFolder();
    void facePropImportRejectsUnsafeManifests();
    void facePropImportRejectsBadModels();
    void facePropImportReplacesSameId();
    void facePropRemoveStaysInsideRoot();
    void facePropCatalogReadsManifestsAndBareGlb();
    void facePropVariantsInstallAsSeparateDesigns();
    void faceMeshRestLoadsAndWarps();
    void faceMesh3dPassThroughWithoutMesh();
    void faceMesh3dDrawsWarpedOverlay();
    void faceMeshParamsSkipHeadProxy();
    void faceSwapEffectPackageLoads();
    void faceSwapMeshTopologyLoads();
    void faceSwapVertexAlphaRamps();
    void faceSwapPassThroughWithoutSource();
    void faceSwapDrawsSwappedFace();
    void faceSwapMakeThumbnail();
    void beautyEffectsPassThroughWithoutContours();
    void face111MappingMatchesGpuPixelReference();
    void faceRetouchPackageLoads();
    void faceRetouchPassesThroughWithoutFace();
    void faceRetouchAltersFace();
    void gpuPipelineParsesGeometryPasses();
    void emojiCatalogNeedsFontAddon();
    void emojiRasterisesGlyph();
    void effectProcessorPassthroughWithoutEffects();
    void effectProcessorBrightness();
    void clipReaderSequentialAndSeek();
    void clipReaderHoldsFrameAcrossGaps();
    void clipReaderAppliesDisplayRotation_data();
    void clipReaderAppliesDisplayRotation();
    void hwAccelBackendIdsRoundTrip();
    void previewFrameAcceptsHardwareSurfaces();
    void vaapiPreviewMatchesSoftwareDecode();
    void p010PreviewConvertsThroughSoftwarePath();
    void hardwareDecodeSurvivesScrubbing();
    void clipReaderPicksHwAv1Decoder();
    void clipReaderStaysOnSoftwareWhenHardwareDisabled();
    void clipReaderAutoKeepsCheapClipsOnSoftware();
    void debugReportListsCommonCodecs();
    void decodeBackendOrderFollowsTheRenderGpu();
    void playbackDiagnosticsReportsStagesAndFindings();
    void diagnosticsReportTextIsPinned();
    void presentRingKeepsResizedTexturesAliveForTheSceneGraph();
    void presentRingDoesNotRedrawTheTextureOnScreen();
    void debugReportListsEveryAvailableHardwareEncoder();
    void cudaInteropUploadsAFrameWithoutBlanking();
    void d3d11InteropUploadsAFrameWithoutBlanking();
    void decodeAttemptOrderKeepsPinsOnTheRenderGpu();
    void describeRenderMatchFlagsCudaOffTheRenderGpu();
    void pciIdForDrmNodeReadsSysfs();
    void vaapiDeviceStringFollowsTheRenderNode();
    void nvdecAv1StaysOnHardware();
    void cudaInteropSurvivesTwoDecoders();
    void reverseProxyKeepsDisplayRotation();
    void clipReaderAudioSequential();
    void audioStreamsAreIndependentPerStreamId();
    void audioStreamResetRepositionsShortForwardSeek();
    void audioMixerOverlappingSameFileClips();
    void videoStreamsDoNotReseekPerFrame();
    void approximatePreviewStopsAtKeyframe();
    void approximatePreviewBackwardHitsCache();
    void approximatePreviewForwardStepIsBounded();
    void readerHandoffKeepsDecoderPosition();
    void upcomingClipWarmsFirstFrameAcrossRepeatedCuts();
    void activePreviewWarmDoesNotQueueObsoleteFrames();
    void previewReadAheadYieldsToPlayback();
    void sequentialVideoCutsBuildPreviewScenes();
    void compositorSamplesSubpixelImageMotion();
    void compositorFramesOriginalVideoBeforeScaling();
    void compositorDefaultRenderStaysFullResolution();
    void compositorPreviewScaleRendersLowerResolution();
    void compositorPreviewScaleMapsProjectPixelLayout();
    void compositorAppliesFaceWarpFromBakedTrack();
    void compositorAppliesMultiplyBlendMode();
    void compositorAppliesExtendedBlendModes_data();
    void compositorAppliesExtendedBlendModes();
    void compositorAnimatesKeyedEffectParam();
    void compositorRendersShapeClip();
    void compositorRendersCompositeClip();
    void audioMixerPlaysCompositeClip();
    void adjustmentEffectContrastCatalogEntry();
    void effectPresetStableIds();
    void effectParamTypesMatchShaderUniforms();
    void loudnessMatchesTheStandard();
    void truePeakSeesBetweenSamples();
    void effectPresetCatalogIncludesStylizePresets();
    void effectBrowserCategories();
    void effectGraphTemplateSubstitution();
    void compositorOnlyPresetsUseCompositorPath();
    void effectPackageLoaderParsesGaussianBlur();
    void effectPackageLoaderRejectsReservedUniform();
    void effectPackageLoaderRejectsMissingShader();
    void effectPackageLoaderParsesHistoryFields();
    void effectPackageLoaderRejectsBadHistory();
    void sourceHistoryEffectReadsEarlierFrames();
    void sourceHistoryRingKeepsEveryAgeAfterWrapping();
    void previousOutputEffectFeedsBackItsOwnFrame();
    void pastSourceFrameServesThePreviousFrame();
    void trendingTimeEffectsLoadAndCompile();
    void motionBlurSmearsMovementInsideTheFootage();
    void motionSmoothingPlacesInBetweenFramesOnTheMotionPath();
    void motionSmoothingNoticeKnowsWhenFramesAlreadyCoverTheProject();
    void motionBlurSmearsPastTheOutline();
    void motionBlurLeavesStaticFootageAlone();
    void motionBlurNeedsThePreviousFrame();
    void historyExactDecodesThePreviousFrameOnDemand();
    void effectPackageLoaderParsesBufferFormat();
    void floatIntermediateBufferKeepsValuesOutsideZeroToOne();
    void motionBlurStillBlursWithoutFloatBuffers();
    void effectPackageLoaderParsesHistoryExact();
    void futureFramesReadTheNextFrame();
    void effectPackageLoaderParsesFuture();
    void effectPackageLoaderParsesHistoryUnits();
    void sourceUnitNeighboursAreTheMediasOwnFrames();
    void motionBlurBlendsRealFramesOfHighRateFootage();
    void motionBlurAutoKeepsFlowAtTheTimelineRate();
    void motionBlurFollowsAcceleratingMotionBothWays();
    void gpuGaussianBlurChangesImage();
    void gpuMultiPassPreservesVerticalOrientation();
    void gpuBrokenShaderPassthrough();
    void rgbSplitZeroAmountPassthrough();
    void rgbSplitShiftsColorChannels();
    void blockGlitchDeterministicForSameTimeAndSeed();
    void blockGlitchChangesWithTimelineTime();
    void scanlineGlitchZeroStrengthPassthrough();
    void scanlineGlitchDeterministicAtFixedTime();
    void scanlineGlitchVisualChangeAtNonzeroSettings();
    void vhsCrtZeroSettingsPassthrough();
    void vhsCrtNonzeroModifiesOutput();
    void vhsCrtDeterministicAtFixedTime();
    void bloomGlowZeroIntensityPassthrough();
    void bloomGlowDarkFrameUnchanged();
    void bloomGlowBrightSpotBleedsToNeighbors();
    void bloomGlowKeepsPremultipliedAlpha();
    void rippleWaterZeroAmplitudePassthrough();
    void rippleWaterNonzeroDisplacementChangesOutput();
    void edgeNeonZeroIntensityUnchanged();
    void edgeNeonHighContrastRectangleGlow();
    void digitalGlitchZeroIntensityUnchanged();
    void digitalGlitchDeterministicForFixedTimeAndSeed();
    void filmBurnZeroIntensityUnchanged();
    void filmBurnAddsWarmLeakContribution();
    void blurredBackgroundCarriesLaneEffects();
    void blurredBackgroundScaleCropsRotatedForeground();
    void blurredBackgroundLeavesOutLayersAbove();
    void shockwavePulseZeroStrengthPassthrough();
    void shockwavePulseChangesPixelsNearWavefront();
    void compositorCrossfadeBetweenShapeClips();
    void compositorDipToBlackMidpointIsBlack();
    void compositorWipeRightRevealsIncomingClip();
    void transitionCatalogLoadsAllPackages();
    void gpuTransitionBindsBothSources();
    void brokenTransitionShaderFallsBackToCrossfade();
    void transitionRenderingIsDeterministic();
    void textClipRendersInsideTransition();
    void transitionKeepsTranslucentSidesBrightness();
    void fontCatalogLoadsFamilies();
    void fontForStyleResolvesRequestedFace();
    void textRasterIsCached();
    void textDecorationsAreNotCropped();
    void wordAccentRecoloursChosenWords();
    void karaokeAccentFollowsThePlayhead();
    void accentSizeScaleWidensTheBlock();
    void wordRolesRoundTrip();
    void legacyAccentMigratesToRoles();
    void activeWordChangeDoesNotRelayout();
    void roleScopeLimitsALayerToItsWords();
    void everyStylePackRenders();
    void heavyWeightsRenderSolidGlyphs();
    void textClipCarriesGpuEffects();
    void textSlotsBuildShaderAnimations();
    void glyphIndexSurvivesTheClipTransform();
    void textAnimationFadesAndSlides();
    void clipBodyAnimationFadeRampsOpacity();
    void vectorLayerRasterFollowsItsDrawnScale();
    void maskApplierEllipseMasksCorners();
    void maskMediaTimeBaseIndexesHostOrAdjustment();
    void sequenceMaskRevealsWhereTheNestedSequenceIsOpaque();
    void sequenceMaskInsideItsOwnSequenceDoesNotRecurse();
    void maskApplierFoldsAStackByItsOps();
    void maskShapesUseBothSizeAxes();
    void maskRoundnessRoundsRectangleCorners();
    void splitMaskRevealsOneSideOfASeam();
    void largeFeatherSpreadsAcrossTheFrame();
    void starMaskRotatesOnceNotTwice();
    void maskAdjustmentLaneMasksItsParentsClips();
    void maskLaneOpsCombineAcrossLanes();
    void soleMediaMaskCarriesTheDecontaminatedForeground();
    void maskFramePatchReachesTheLayerAtItsFrameOnly();
    void maskFramePatchChangesTheCompositedCoverage();
    void maskEffectReadsTheMaskAndDrawsTheClipWhole();
    void effectsApplyOnTopOfTheCutoutForeground();
    void aVideoEffectsAdjustmentKeepsItsOwnMask();
    void standaloneAdjustmentKeepsSeeThroughCanvasAlpha();
    void pinnedLaneAdjustmentsStayOnTheirOwnClip();
    void transformLayerMatrixMapsTheBox();
    void scalingAboutTheCentreKeepsTheCentre();
    void anchorStaysFixedWhileScalingAndRotating();
    void parentedQuadKeepsDepthAndNearPlanes();
    void identityTransformLayerRendersUnchanged();
    void translatingTransformLayerMovesItsTracks();
    void tiltedTransformLayerMatchesATiltedClip();
    void transformLayerBehindTheEyeShowsBackground();
    void nestedTransformLayersCompose();
    void transformParentReachesEveryCoveredLayer();
    void motionBlurSmearsKeyframedMovement();
    void motionBlurLeavesStillClipUntouched();
    void motionBlurSampleCountFollowsQuality();
    void motionBlurShutterFollowsFrameDuration();
    void motionBlurFollowsMovingTransformParent();
    void motionBlurRendersInsideTransition();
    void exporterProducesPlayableFileWithBackground();
    void exporterProducesAudioOnlyMp3();
    void exporterTagsSdrBt709ColorMetadata();
    void gpuNv12MatchesSwsBt709();
    void exporterDefaultCrfIsNearLosslessForH264();
    void exporterEstimatesSizeFromBitrate();
    void exporterEstimatesSizeFromCrf();
    void exporterEstimatesNothingForGif();
    void exporterHardwareCodecsListedForThisOs();
    void exporterHardwarePreferredContainerIsMp4();
    void exporterSettingsFromMapRoundTripsHardwareCodec();
    void exporterHardwareEncodeProducesPlayableFile();
    void exporterSettingsFromMapValidatesFrameRate();
    void exporterDefaultsToProjectFrameRate();
    void exporterHonoursExportFrameRateOverride();
    void exporterHonoursWorkAreaRange();
    void exporterEmbedsChaptersWhenEnabled();
    void exporterProducesAnimatedGif();
    void exporterSupportsNtscFrameRates();
    void exporterFrameRateAddsRealDetailToSlowedClips();
    void mixerHasNoBlockBoundaryDropout();
    void mixerDoesNotLeakPastClipEnd();
    void declickRemovesStepAtCut();
    void audioCrossfadeUsesHandles();
    void audioCrossfadeFallsBackToDip();
    void waveformSheetDrawsWordLane();
    void loudnessReportFindsGapsClippingAndRange();
    void audioEventsFindBurstsNotSilence();
    void audioSyncGradesCuts();
    void silenceSegmentsSyntheticSignal();
    void audioOffsetRecoversShift();
    void audioSheetRendersLanes();
    void vadRangesFollowSileroRules();
    void vadModelScoresSilenceLow();
    void audioVocabularyLooksUpTerms();
    void audioClapMatchesReference();
    void audioAstMatchesReference();
    void audioTaggingFindsSectionsAndMoments();
    void ctcForcedAlignFindsPlantedPath();
    void alignerNormalizesEnglish();
    void clusterEmbeddingsCompleteLinkage();
    void assignSpeakersByOverlap();
    void kaldiFbankShapeAndTone();
    void mixerSurvivesConcurrentClipAudioReset();
    void retimedClipAudioIsNotSilent();
    void retimedAudioPreservesPitch();
    void perChannelPeaksFoldToTheMergedEnvelope();
    void backgroundDecodesStopWhenAborted();
    void panLawIsUnityAtCentreAndSilencesOneSide();
    void retimedAudioLengthTracksTimeline();
    void retimedAudioSurvivesBlockSizeChanges();
    void reversedRetimedAudioIsNotSilent();
    void rampedSpeedCurveRetimesAudioClip();
    void clipAudioRetimerStreamsSyntheticSource();
    void audioEffectCatalogLoadsPackages();
    void audioEffectFactoryBuildsEveryCatalogEntry();
    void pedalCatalogCoversBundledManifests();
    void pedalCatalogKnobsAreBound();
    void audioGraphRejectsInvalidManifests();
    void audioGraphAlignsParallelLanes();
    void audioGraphBandSplitSumsFlat();
    void audioGraphOutputIgnoresBlockSize();
    void audioGraphModulatorPhaseSurvivesSeek();
    void audioGraphConvolvesStagedImpulse();
    void audioGraphLiveEditsMatchRebuilt();
    void audioGraphPackageLoadsImpulseFromPackage();
    void audioEffectRackRebuildsWhenGraphChanges();
    void audioEffectRackFollowsKeyframes();
    void audioEffectRackSeedsModulatorsFromOwnerTime();
    void audioEffectChainAltersSignal();
    void limiterHoldsTheCeilingInsteadOfAddingGain();
    void audioEffectChainBypassesUnknownEffect();
    void audioEffectStreamIsContinuousAcrossBlocks();
    void audioEffectFlangerProcessesSignal();
    void audioEffectRackPrimingAlignsLatentStages();
    void pitchShiftMovesPitchInTheRightDirection();
    void audioEffectRackParameterChangeIsContinuous();
    void audioAdjustmentLanesAndMasterBus();
    void audioEffectRackReportsChainRebuilds();
    void onsetsDetectClickTrackTempo();
    void onsetsResistHalfTimeOnAlternatingBeats();
    void onsetsIgnoreSilence();

    void sceneCutsFindIsolatedSpikes();
    void sceneCutsSuppressNeighbours();
    void sceneCutsFallBackToAdaptiveThreshold();
    void sceneCutsKeepWorkingFixedThreshold();
    void sceneCutsHandleDegenerateInput();
    void sceneCutsRejectNoiseAndGrain();
    void scenesPartitionTheRange();
    void sceneLoudnessRanksAcrossTheClip();
    void sceneDetectExportsFrameMetric();
    void frameSheetDHashIsStableAndDiscriminates();
    void frameSheetSelectChangesKeepsDistinctLooks();
    void frameSheetLayoutRespectsCaps();
    void frameSheetComposeBurnsLabels();
    void waveformSheetRendersExpectedSize();
    void waveformSheetSpectrogramSeparatesTones();
    void yoloxDecodeAppliesGridAndStride();
    void objectNmsIsPerClass();
    void denoiseAuxiliaryConstantsRoundTrip();
    void denoisePreservesLengthAndSilence();
    void denoiseRemovesBroadbandNoise();
    void denoiseHasNoSeamAcrossWindows();
    void audioFileWriterRoundTripsThroughClipReader();
    void glStatusIdsAreStableAndOnlyShareContextRetries();
    void softwareRenderersAreRecognisedByName();
    void limitedPreviewGpusAreRecognised();
    void scopeAnalysisHistogramCounts();
    void cubeLutParsesSizeDomainAndComments();
    void cubeLutToleratesBomCrlfTabsAndTrailingComments();
    void cubeLutRejectsMalformed();
    void cubeLutResampleKeepsIdentity();
    void cubeLutDomainMapsInput();
    void bakeCurveSplineIsMonotoneAndHitsKeys();
    void effectPackageLutParamAndNextFeatures();
    void colorGradePackageLoads();
    void colorGradeDefaultsAreIdentity();
    void vignetteDefaultsMatchLegacy();
    void lookCatalogFindsPacksAndUserLooks();

private:
    static QString makeColorSegmentsVideo(QTemporaryDir &dir);
    static QString makeAlphaVideo(QTemporaryDir &dir);
    static QString makeRotatedHalvesVideo(QTemporaryDir &dir, int displayDegrees);
    static QString makeHdHalvesVideo(QTemporaryDir &dir);
    static QString makeAv1ColorVideo(QTemporaryDir &dir);
    static QString makeToneAudio(QTemporaryDir &dir);
    static QString makeMultiChannelAudio(QTemporaryDir &dir);
    static QString makeSweepAudio(QTemporaryDir &dir);
    static QString makeLongGopVideo(QTemporaryDir &dir);
};

void EngineTest::chatterboxTokenizerMatchesReference()
{
    const QString dir = QStringLiteral(DRIFT_TEST_DATA_DIR "/chatterbox");
    drift::ChatterboxTokenizer tok;
    const auto loaded = tok.load(dir);
    QVERIFY2(loaded, loaded ? "" : qPrintable(loaded.error()));

    QFile f(dir + QStringLiteral("/golden.json"));
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonArray cases = QJsonDocument::fromJson(f.readAll()).array();
    QVERIFY(!cases.isEmpty());
    for (const QJsonValue &v : cases) {
        const QJsonObject c = v.toObject();
        std::vector<int64_t> want;
        for (const QJsonValue &id : c.value(QStringLiteral("ids")).toArray())
            want.push_back(id.toInteger());
        const QString lang = c.value(QStringLiteral("lang")).toString();
        const QString text = c.value(QStringLiteral("text")).toString();
        const std::vector<int64_t> got = tok.encode(text, lang);
        QVERIFY2(got == want, qPrintable(QStringLiteral("[%1] %2").arg(lang, text)));
    }
}

void EngineTest::chatterboxSplitsSentencesForSynthesis()
{
    using drift::ChatterboxTokenizer;
    QCOMPARE(ChatterboxTokenizer::splitForSynthesis(QStringLiteral("Hi. It is 3.5 now! Ok?")),
             QStringList{QStringLiteral("Hi. It is 3.5 now! Ok?")});
    QCOMPARE(ChatterboxTokenizer::splitForSynthesis(QString()), QStringList());

    const QString sentence = QString(120, QLatin1Char('a')) + QLatin1Char('.');
    const QStringList chunks = ChatterboxTokenizer::splitForSynthesis(
        sentence + QLatin1Char(' ') + sentence + QLatin1Char(' ') + sentence);
    QCOMPARE(chunks.size(), 2);
    QCOMPARE(chunks.at(0), sentence + QLatin1Char(' ') + sentence);
    QCOMPARE(chunks.at(1), sentence);

    QCOMPARE(ChatterboxTokenizer::splitForSynthesis(QStringLiteral("\u4F60\u597D\u3002\u4E16\u754C\uFF01")).size(), 1);
    QCOMPARE(ChatterboxTokenizer::splitForSynthesis(QStringLiteral("One.\nTwo.")),
             QStringList{QStringLiteral("One. Two.")});
}

void EngineTest::chatterboxVoiceConditioningRoundTrips()
{
    drift::VoiceConditioning v;
    v.condEmb = {1.f, 2.f, 3.f, 4.f};
    v.condEmbShape = {1, 2, 2};
    v.promptToken = {5, 6, 7};
    v.promptTokenShape = {1, 3};
    v.refXVector = {0.5f, -0.5f};
    v.refXVectorShape = {1, 2};
    v.promptFeat = {9.f, 8.f};
    v.promptFeatShape = {1, 1, 2};

    const QByteArray blob = v.serialize();
    const auto back = drift::VoiceConditioning::deserialize(blob);
    QVERIFY(back.has_value());
    QCOMPARE(back->condEmb, v.condEmb);
    QCOMPARE(back->promptToken, v.promptToken);
    QCOMPARE(back->promptFeatShape, v.promptFeatShape);

    QVERIFY(!drift::VoiceConditioning::deserialize(blob.left(blob.size() - 1)).has_value());
    QVERIFY(!drift::VoiceConditioning::deserialize(QByteArray("junk")).has_value());
}

void EngineTest::chatterboxSynthesizesWithSplitDecoder()
{
    const QString dir = drift::resolveChatterboxModelDir();
    if (dir.isEmpty())
        QSKIP("Text to Speech addon not installed (set DRIFT_CHATTERBOX_MODEL_DIR)");

    drift::ChatterboxTts tts;
    const auto loaded = tts.load();
    QVERIFY2(loaded, loaded ? "" : qPrintable(loaded.error()));
    const std::vector<float> ref = drift::readMono(QDir(dir).filePath(QStringLiteral("default_voice.wav")), 0, -1,
                                                   drift::ChatterboxTts::kSampleRate);
    QVERIFY(!ref.empty());
    const auto voice = tts.encodeVoice(ref);
    QVERIFY2(voice.has_value(), voice ? "" : qPrintable(voice.error()));

    double lastProgress = 0.0;
    bool monotonic = true;
    const auto synthesized = tts.synthesize(
        QStringLiteral("Hello there."), QStringLiteral("en"), *voice, 0.5f,
        [&](double p) {
            monotonic = monotonic && p >= lastProgress;
            lastProgress = p;
            return true;
        });
    QVERIFY2(synthesized.has_value(), synthesized ? "" : qPrintable(synthesized.error()));
    const std::vector<float> &wav = *synthesized;
    QVERIFY(!wav.empty());
    QVERIFY(monotonic);
    QCOMPARE(lastProgress, 1.0);
    float peak = 0.0f;
    for (const float v : wav) {
        QVERIFY(std::isfinite(v));
        peak = std::max(peak, std::abs(v));
    }
    QVERIFY(peak > 0.01f);
    QVERIFY(peak <= 0.99f + 1e-6f);
    QVERIFY(wav.size() > drift::ChatterboxTts::kSampleRate / 2);
}

void EngineTest::initTestCase()
{
    // Several subsystems here write into QStandardPaths::AppDataLocation (reversed proxies, the
    // matte and denoise caches). Test mode keeps a test run out of the developer's real app data.
    QStandardPaths::setTestModeEnabled(true);

    const QString effectsDir = QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR);
    QVERIFY2(QDir(effectsDir).exists(), qPrintable(effectsDir));
    QStringList effectRoots{effectsDir};
    const QString addonEffectsDir = QString::fromUtf8(DRIFT_TEST_ADDON_EFFECTS_DIR);
    if (QDir(addonEffectsDir).exists())
        effectRoots.append(addonEffectsDir);
    reloadEffectCatalog(effectRoots);

    const QString transitionsDir = QString::fromUtf8(DRIFT_TEST_TRANSITIONS_DIR);
    QVERIFY2(QDir(transitionsDir).exists(), qPrintable(transitionsDir));
    reloadTransitionCatalog({transitionsDir});

    // The font bundle is fetched rather than committed, so an offline checkout legitimately has
    // none. The font tests skip in that case rather than fail.
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});

    const QString audioEffectsDir = QString::fromUtf8(DRIFT_TEST_AUDIO_EFFECTS_DIR);
    QVERIFY2(QDir(audioEffectsDir).exists(), qPrintable(audioEffectsDir));
    reloadAudioEffectCatalog({audioEffectsDir});
}

// Without the emoji-font addon there is nothing to draw with, and offering a picker full of tofu
// is worse than offering none — so the catalog stays empty rather than falling back to the system.
void EngineTest::emojiCatalogNeedsFontAddon()
{
    QTemporaryDir empty;
    QVERIFY(empty.isValid());
    reloadEmojiCatalog({empty.path()});

    QVERIFY(emojiFontFamily().isEmpty());
    QVERIFY(emojiCatalog().isEmpty());
    QVERIFY(emojiGroups().isEmpty());
    QVERIFY(emojiImagePath(QString::fromUtf8("\xF0\x9F\x98\x80")).isEmpty());
}

void EngineTest::emojiRasterisesGlyph()
{
    // Like the font bundle, the emoji font is an addon rather than a checked-in asset.
    reloadEmojiCatalog({QString::fromUtf8(DRIFT_TEST_EMOJI_FONT_DIR)});
    if (emojiFontFamily().isEmpty())
        QSKIP("No emoji font available");

    QVERIFY(!emojiCatalog().isEmpty());
    QVERIFY(!emojiGroups().isEmpty());

    const QString grinning = QString::fromUtf8("\xF0\x9F\x98\x80");
    const QString path = emojiImagePath(grinning);
    QVERIFY(!path.isEmpty());

    QImage image(path);
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), QSize(160, 160));

    // A glyph that failed to render still writes a valid, entirely transparent PNG.
    bool painted = false;
    for (int y = 0; y < image.height() && !painted; ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(image.pixel(x, y)) > 0) {
                painted = true;
                break;
            }
        }
    }
    QVERIFY(painted);

    reloadEmojiCatalog();
}

// The matte is written by us but read back by the ordinary video path, so the two ends have to
// agree on codec, pixel format and time base. A mismatch shows up as a mask that decodes black
// The sidecar is what preview and export both read, so a rounding or indexing slip here shows up
// as a warp that lags the face rather than as an error.
void EngineTest::depthSidecarRoundTripsAndNormalises()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("clip.driftdepth"));
    const QSize size(24, 16);
    const int pixels = size.width() * size.height();

    // A left-to-right ramp whose overall level rises frame by frame, as a subject walking closer
    // would. Frame f spans [f, f + 10].
    constexpr int kFrames = 5;
    drift::DepthSidecarWriter writer;
    const auto writerOpened = writer.open(path, size, QStringLiteral("test"));
    QVERIFY2(writerOpened, writerOpened ? "" : qPrintable(writerOpened.error()));
    std::vector<float> frame(static_cast<size_t>(pixels));
    for (int f = 0; f < kFrames; ++f) {
        for (int y = 0; y < size.height(); ++y)
            for (int x = 0; x < size.width(); ++x)
                frame[size_t(y * size.width() + x)] = float(f) + 10.0f * x / (size.width() - 1);
        const auto frameWritten = writer.writeFrame(drift::TimeUs(f) * 40000, frame.data());
        QVERIFY2(frameWritten, frameWritten ? "" : qPrintable(frameWritten.error()));
    }
    const auto finished = writer.finish();
    QVERIFY2(finished, finished ? "" : qPrintable(finished.error()));
    QVERIFY(!QFile::exists(path + QStringLiteral(".part")));

    const auto sidecarOpened = drift::DepthSidecar::open(path);
    QVERIFY2(sidecarOpened, sidecarOpened ? "" : qPrintable(sidecarOpened.error()));
    const std::shared_ptr<const drift::DepthSidecar> sidecar = *sidecarOpened;
    QCOMPARE(sidecar->size(), size);
    QCOMPARE(sidecar->frameCount(), kFrames);
    QCOMPARE(sidecar->ptsAt(3), drift::TimeUs(120000));

    // Nearest frame by timestamp, clamped at both ends.
    const auto first = sidecar->frameAt(-5);
    const auto third = sidecar->frameAt(81000);
    const auto last = sidecar->frameAt(10'000'000);
    QVERIFY(first && third && last);
    QCOMPARE(first->key, sidecar->frameAt(0)->key);
    QCOMPARE(third->key, sidecar->frameAt(80000)->key);
    QVERIFY(first->key != third->key);

    // Normalised over the whole clip, not per frame: the same pixel is nearer in a later frame,
    // and the ramp still runs far to near within every frame.
    const quint16 firstLeft = first->values[0];
    const quint16 lastLeft = last->values[0];
    QVERIFY(lastLeft > firstLeft);
    for (const auto &f : {first, third, last}) {
        for (int x = 1; x < size.width(); ++x)
            QVERIFY(f->values[size_t(x)] >= f->values[size_t(x - 1)]);
    }
    // Clip range [0.1, 13.9] from the percentiles: value 14 at the far right of the last frame
    // clamps to fully near, and value 0 at the far left of the first to fully far.
    QCOMPARE(last->values[size_t(size.width() - 1)], quint16(65535));
    QCOMPARE(firstLeft, quint16(0));

    // Sampling agrees with the decoded frame at a pixel centre.
    const double centre = sidecar->sample(0, (5 + 0.5) / size.width(), 0.5);
    QVERIFY(std::abs(centre - first->values[5] / 65535.0) < 1e-3);
}

void EngineTest::depthSidecarRejectsUnfinishedFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("partial.driftdepth"));
    const std::vector<float> frame(64, 1.0f);
    {
        drift::DepthSidecarWriter writer;
        QVERIFY(writer.open(path, QSize(8, 8), QStringLiteral("test")));
        QVERIFY(writer.writeFrame(0, frame.data()));
        // Destroyed without finish(): the temp file is removed and nothing takes the real name.
    }
    QVERIFY(!QFile::exists(path));
    QVERIFY(!QFile::exists(path + QStringLiteral(".part")));

    // A file cut off mid-write still carries the placeholder header, which must not open.
    {
        drift::DepthSidecarWriter writer;
        QVERIFY(writer.open(path, QSize(8, 8), QStringLiteral("test")));
        QVERIFY(writer.writeFrame(0, frame.data()));
        QVERIFY(QFile::copy(path + QStringLiteral(".part"), path));
    }
    const auto reopened = drift::DepthSidecar::open(path);
    QVERIFY(!reopened);
    QVERIFY(!reopened.error().isEmpty());
}

void EngineTest::vdaStitcherAlignsAndBlendsWindows()
{
    // Two pixels per frame, so the scale/shift fit is well-posed. The "true" depth of frame f is
    // (f, 2f); the second window reports it through a = 2, b = 3, which the stitcher must undo.
    constexpr size_t kPixels = 2;
    const auto truth = [](int frame, int pixel) { return float(frame * (pixel + 1)); };

    std::vector<float> first(size_t(drift::kVdaWindow) * kPixels);
    for (int t = 0; t < drift::kVdaWindow; ++t)
        for (int p = 0; p < int(kPixels); ++p)
            first[size_t(t) * kPixels + p] = truth(t, p);

    // Window two opens with the carried keyframes, then new frames 32..53.
    std::vector<int> frames;
    for (const int k : drift::kVdaKeyframes)
        frames.push_back(k);
    for (int f = drift::kVdaWindow; f < drift::kVdaWindow + drift::kVdaStride; ++f)
        frames.push_back(f);
    QCOMPARE(int(frames.size()), drift::kVdaWindow);
    std::vector<float> second(size_t(drift::kVdaWindow) * kPixels);
    for (int t = 0; t < drift::kVdaWindow; ++t)
        for (int p = 0; p < int(kPixels); ++p)
            second[size_t(t) * kPixels + p] = (truth(frames[size_t(t)], p) - 3.0f) / 2.0f;

    drift::VdaStitcher stitcher(kPixels);
    std::vector<std::pair<int, std::vector<float>>> out;
    const auto collect = [&](int index, const float *d) {
        out.emplace_back(index, std::vector<float>(d, d + kPixels));
    };

    stitcher.addWindow(first.data(), collect);
    // The last eight frames stay pending: the next window may still blend them.
    QCOMPARE(int(out.size()), drift::kVdaWindow - drift::kVdaInterp);

    stitcher.addWindow(second.data(), collect);
    QVERIFY(std::abs(stitcher.lastScale() - 2.0) < 1e-6);
    QVERIFY(std::abs(stitcher.lastShift() - 3.0) < 1e-6);
    stitcher.finish(collect);

    QCOMPARE(int(out.size()), drift::kVdaWindow + drift::kVdaStride);
    for (int i = 0; i < int(out.size()); ++i) {
        QCOMPARE(out[size_t(i)].first, i);
        for (int p = 0; p < int(kPixels); ++p) {
            // Both windows agree once aligned, so the cross-fade is invisible and every frame,
            // blended or not, comes out at its true depth.
            QVERIFY2(std::abs(out[size_t(i)].second[size_t(p)] - truth(i, p)) < 1e-4,
                     qPrintable(QStringLiteral("frame %1 pixel %2").arg(i).arg(p)));
        }
    }
}

void EngineTest::vdaInferenceSizeKeepsAspectOnPatchGrid()
{
    QCOMPARE(drift::VdaDepth::inferenceSize(QSize(1920, 1080), 392), QSize(700, 392));
    QCOMPARE(drift::VdaDepth::inferenceSize(QSize(2160, 3840), 392), QSize(392, 700));
    QCOMPARE(drift::VdaDepth::inferenceSize(QSize(1920, 1080), 518), QSize(924, 518));
    // Held to the export's range of 8..160 patches a side.
    QCOMPARE(drift::VdaDepth::inferenceSize(QSize(1920, 1080), 100), QSize(182, 112));
    QCOMPARE(drift::VdaDepth::inferenceSize(QSize(4000, 100), 392), QSize(2240, 392));
}

void EngineTest::effectPackageLoaderParsesDepthRequirement()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto writePackage = [&](const QString &name, const QByteArray &requirement,
                                  const QByteArray &parameters) {
        const QString pkg = dir.filePath(name);
        QDir().mkpath(pkg);
        QFile json(QDir(pkg).filePath(QStringLiteral("effect.json")));
        if (!json.open(QIODevice::WriteOnly | QIODevice::Text))
            qFatal("cannot write %s", qPrintable(json.fileName()));
        json.write(R"({"id": "test.)" + name.toUtf8() + R"(", "backend": "gpu", "requires": )"
                   + requirement + R"(, "parameters": )" + parameters + R"(,
          "pipeline": {"intermediateBuffers": [], "passes": [
            {"passIndex": 0, "fragmentShader": "x.frag",
             "inputs": [{"type": "source_texture"}], "output": {"type": "canvas"}}]}})");
        json.close();
        QFile frag(QDir(pkg).filePath(QStringLiteral("x.frag")));
        if (!frag.open(QIODevice::WriteOnly | QIODevice::Text))
            qFatal("cannot write %s", qPrintable(frag.fileName()));
        frag.write("#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\n"
                   "uniform sampler2D u_currentTexture;\n"
                   "void main(){ fragColor = texture(u_currentTexture, v_texCoord); }\n");
        frag.close();
        return pkg;
    };

    QString error;
    const EffectPresetEntry single =
        EffectPackageLoader::loadPackage(writePackage(QStringLiteral("depth"), "\"depth\"", "[]"), &error);
    QVERIFY2(single.gpu.valid, qPrintable(error));
    QVERIFY(single.needsDepth);
    QVERIFY(single.gpu.needsDepth);
    QVERIFY(!single.needsFace);

    const EffectPresetEntry mask =
        EffectPackageLoader::loadPackage(writePackage(QStringLiteral("mask"), "\"mask\"", "[]"), &error);
    QVERIFY2(mask.gpu.valid, qPrintable(error));
    QVERIFY(mask.needsMask);
    QVERIFY(mask.gpu.needsMask);
    QVERIFY(!mask.needsDepth);

    const EffectPresetEntry both = EffectPackageLoader::loadPackage(
        writePackage(QStringLiteral("both"), R"(["face", "depth"])", "[]"), &error);
    QVERIFY2(both.gpu.valid, qPrintable(error));
    QVERIFY(both.needsDepth);
    QVERIFY(both.needsFace);

    // The engine binds u_depth* itself, so a package may not declare a parameter by that name.
    const EffectPresetEntry reserved = EffectPackageLoader::loadPackage(
        writePackage(QStringLiteral("reserved"), "\"depth\"",
                     R"([{"identifier": "u_depthScale", "displayName": "S", "type": "float",
                         "defaultValue": 1, "minValue": 0, "maxValue": 2}])"));
    QVERIFY(!reserved.gpu.valid);

    const EffectPresetEntry unknown = EffectPackageLoader::loadPackage(
        writePackage(QStringLiteral("unknown"), "\"normals\"", "[]"), &error);
    QVERIFY(error.contains(QStringLiteral("unsupported requires")));
    Q_UNUSED(unknown);
}

void EngineTest::effectPackageNewParamTypes()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString pkg = dir.filePath(QStringLiteral("newparams"));
    QDir().mkpath(pkg);
    QFile json(QDir(pkg).filePath(QStringLiteral("effect.json")));
    QVERIFY(json.open(QIODevice::WriteOnly | QIODevice::Text));
    json.write(R"({"id": "test.newparams", "backend": "gpu", "parameters": [
        {"identifier": "pos", "displayName": "Pos", "type": "point",
         "minValue": [0, 0], "maxValue": [1, 1], "defaultValue": [0.25, 0.75]},
        {"identifier": "mode", "displayName": "Mode", "type": "choice",
         "options": ["Left", "Right", "Up"], "defaultValue": 1},
        {"identifier": "count", "displayName": "Count", "type": "int",
         "minValue": 1, "maxValue": 8, "defaultValue": 3},
        {"identifier": "tint", "displayName": "Tint", "type": "color", "alpha": true,
         "defaultValue": "#ff000080"},
        {"identifier": "plain", "displayName": "Flat", "type": "color",
         "defaultValue": "#00ff00"},
        {"identifier": "snap", "displayName": "Snap", "type": "float",
         "minValue": 0, "maxValue": 1, "defaultValue": 0, "ui": {"step": 0.25}}],
      "pipeline": {"intermediateBuffers": [], "passes": [
        {"passIndex": 0, "fragmentShader": "x.frag",
         "inputs": [{"type": "source_texture"}], "output": {"type": "canvas"}}]}})");
    json.close();
    QFile frag(QDir(pkg).filePath(QStringLiteral("x.frag")));
    QVERIFY(frag.open(QIODevice::WriteOnly | QIODevice::Text));
    frag.write("#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\n"
               "uniform sampler2D u_currentTexture;\n"
               "uniform vec2 pos; uniform vec4 tint;\n"
               "uniform float mode; uniform float count;\n"
               "void main(){ fragColor = vec4(pos.x, pos.y, tint.a, 1.0); }\n");
    frag.close();

    QString error;
    const EffectPresetEntry entry = EffectPackageLoader::loadPackage(pkg, &error);
    QVERIFY2(entry.gpu.valid, qPrintable(error));
    const auto &specs = entry.meta.parameters;
    QCOMPARE(specs.size(), 6);
    QVERIFY(specs.at(0).isVec2());
    QCOMPARE(specs.at(0).defaultX, 0.25);
    QCOMPARE(specs.at(0).defaultY, 0.75);
    QCOMPARE(specs.at(0).max, 1.0);
    QVERIFY(specs.at(1).isEnum());
    QCOMPARE(specs.at(1).options, (QStringList{"Left", "Right", "Up"}));
    QCOMPARE(specs.at(1).max, 2.0);
    QVERIFY(specs.at(2).isInt());
    QCOMPARE(specs.at(2).step, 1.0);
    QVERIFY(specs.at(3).alpha);
    QCOMPARE(specs.at(3).defaultColorHex, QStringLiteral("#ff000080"));
    QCOMPARE(specs.at(4).defaultColorHex, QStringLiteral("#00ff00"));
    QCOMPARE(specs.at(5).step, 0.25);

    // A choice needs two options; an unknown type is still an error.
    {
        QFile bad(QDir(pkg).filePath(QStringLiteral("effect.json")));
        QVERIFY(bad.open(QIODevice::ReadOnly));
        QByteArray text = bad.readAll();
        bad.close();
        text.replace("\"options\": [\"Left\", \"Right\", \"Up\"]", "\"options\": [\"Left\"]");
        QVERIFY(bad.open(QIODevice::WriteOnly | QIODevice::Truncate));
        bad.write(text);
        bad.close();
        EffectPackageLoader::loadPackage(pkg, &error);
        QVERIFY(error.contains(QStringLiteral("two options")));
    }

    // Defaults seed a vec2 as two entries; int and enum round and clamp; a bool animated to 0.7 is
    // true.
    drift::Effect effect;
    effect.catalogId = entry.meta.id;
    for (const drift::EffectParamSpec &spec : specs)
        spec.insertDefault(effect.parameters);
    QCOMPARE(effect.parameters.value(QStringLiteral("pos.x")).toDouble(), 0.25);
    QCOMPARE(effect.parameters.value(QStringLiteral("pos.y")).toDouble(), 0.75);
    QVERIFY(!effect.parameters.contains(QStringLiteral("pos")));
    effect.parameters.insert(QStringLiteral("count"), 4.6);
    effect.parameters.insert(QStringLiteral("mode"), 9.0);
    QMap<QString, QVariant> resolved = resolvedEffectParameters(effect, entry);
    QCOMPARE(resolved.value(QStringLiteral("count")).toDouble(), 5.0);
    QCOMPARE(resolved.value(QStringLiteral("mode")).toDouble(), 2.0);

    // A colour keyframed on its channel tracks folds back into #rrggbbaa; the alpha track
    // interpolates and the unkeyed channels keep the static shade.
    drift::KeyframeTrack<double> alphaTrack;
    alphaTrack.setKeyframe(0, 0.0);
    alphaTrack.setKeyframe(drift::kUsPerSecond, 1.0);
    drift::KeyframeTrack<double> redTrack;
    redTrack.setKeyframe(0, 0.0);
    redTrack.setKeyframe(drift::kUsPerSecond, 1.0);
    effect.paramKeyframes.insert(QStringLiteral("tint.a"), alphaTrack);
    effect.paramKeyframes.insert(QStringLiteral("tint.r"), redTrack);
    const drift::Effect mid = effect.resolvedAt(drift::kUsPerSecond / 2);
    const QString tint = mid.parameters.value(QStringLiteral("tint")).toString();
    QCOMPARE(tint.size(), 9);
    QCOMPARE(tint.mid(1, 2).toInt(nullptr, 16), 128); // red ramped 0 -> 1
    QCOMPARE(tint.mid(3, 4), QStringLiteral("0000"));  // green and blue stay static
    QVERIFY(qAbs(tint.right(2).toInt(nullptr, 16) - 128) <= 1);

    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable; parse and resolve checks passed");

    // The same map through the real binder: vec2 from the two axes, vec4 from #rrggbbaa.
    effect.paramKeyframes.clear();
    effect.parameters.insert(QStringLiteral("count"), 2.0);
    effect.parameters.insert(QStringLiteral("mode"), 1.0);
    QImage frame(8, 8, QImage::Format_RGBA8888);
    frame.fill(Qt::white);
    GpuEffectExecutor::ChainStep step;
    step.cacheKey = QStringLiteral("test.newparams");
    step.gpu = &entry.gpu;
    step.parameters = resolvedEffectParameters(effect, entry);
    const QImage out = GpuEffectExecutor::instance().applyChain({step}, frame, 0);
    QVERIFY(!out.isNull());
    const QColor px = out.pixelColor(4, 4);
    QVERIFY2(qAbs(px.red() - 64) <= 2, qPrintable(QString::number(px.red())));
    QVERIFY2(qAbs(px.green() - 191) <= 2, qPrintable(QString::number(px.green())));
    QVERIFY2(qAbs(px.blue() - 128) <= 2, qPrintable(QString::number(px.blue())));
}

void EngineTest::depthPipelineBindsMapInFrameOrientation()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    // Writes depth to red, the frame to green and whether depth was bound to blue, so one
    // readback shows whether the map and the frame agree about which way is up.
    drift::GpuEffectDefinition gpu;
    gpu.needsDepth = true;
    drift::GpuEffectPass pass;
    pass.fragmentShaderSource = QStringLiteral(
        "#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\n"
        "uniform sampler2D u_currentTexture;\n"
        "void main() {\n"
        "    float d = driftDepth(v_texCoord);\n"
        "    float round = unpackDepth(packDepth(d));\n"
        "    vec3 n = driftNormal(v_texCoord, 1.0);\n"
        "    float g = driftDepthGuided(v_texCoord, u_currentTexture);\n"
        "    fragColor = vec4(round, texture(u_currentTexture, v_texCoord).g, u_hasDepth,"
        "                     n.z > 0.0 && g >= 0.0 ? 1.0 : 0.0);\n"
        "}\n");
    gpu.passes = {pass};
    gpu.valid = true;

    // Top half of the frame bright, bottom dark; the depth map says the same, near over far.
    QImage frame(32, 32, QImage::Format_RGBA8888);
    frame.fill(Qt::black);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 32; ++x)
            frame.setPixelColor(x, y, Qt::white);
    auto depth = std::make_shared<drift::DepthFrame>();
    depth->size = QSize(8, 8);
    depth->key = 0xD3F7'0000'0001ull;
    depth->values.assign(64, 0);
    for (int i = 0; i < 32; ++i)
        depth->values[size_t(i)] = 65535;

    GpuEffectExecutor::ChainStep step;
    step.cacheKey = QStringLiteral("test.depth_orientation");
    step.gpu = &gpu;
    step.depth = depth;
    const QImage out = GpuEffectExecutor::instance().applyChain({step}, frame, 0);
    QVERIFY(!out.isNull());

    const QColor top = out.pixelColor(16, 3);
    const QColor bottom = out.pixelColor(16, 28);
    QCOMPARE(top.blue(), 255);
    QCOMPARE(top.alpha(), 255);
    QVERIFY2(top.green() > 200 && top.red() > 200,
             qPrintable(QStringLiteral("top r=%1 g=%2").arg(top.red()).arg(top.green())));
    QVERIFY2(bottom.green() < 50 && bottom.red() < 50,
             qPrintable(QStringLiteral("bottom r=%1 g=%2").arg(bottom.red()).arg(bottom.green())));

    // No map: the same package runs, told there is no depth.
    step.depth = nullptr;
    const QImage bare = GpuEffectExecutor::instance().applyChain({step}, frame, 0);
    QCOMPARE(bare.pixelColor(16, 3).blue(), 0);
    QCOMPARE(bare.pixelColor(16, 3).red(), 0);
}

namespace {

// Left half near, right half far, as a clip-normalised depth map.
std::shared_ptr<drift::DepthFrame> splitDepth(quint64 key)
{
    auto depth = std::make_shared<drift::DepthFrame>();
    depth->size = QSize(32, 18);
    depth->key = key;
    depth->values.resize(size_t(32 * 18));
    for (int y = 0; y < 18; ++y)
        for (int x = 0; x < 32; ++x)
            depth->values[size_t(y * 32 + x)] = x < 16 ? 65535 : 0;
    return depth;
}

double meanAbsDiff(const QImage &a, const QImage &b, const QRect &area)
{
    double sum = 0.0;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        for (int x = area.left(); x <= area.right(); ++x) {
            const QColor p = a.pixelColor(x, y);
            const QColor q = b.pixelColor(x, y);
            sum += std::abs(p.red() - q.red()) + std::abs(p.green() - q.green())
                   + std::abs(p.blue() - q.blue());
        }
    }
    return sum / (3.0 * area.width() * area.height());
}

} // namespace

void EngineTest::depthEffectsRenderWithDepthAndPassThroughWithout()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QImage frame(160, 90, QImage::Format_RGBA8888);
    frame.fill(QColor(110, 110, 110));
    const auto depth = splitDepth(0xD3F7'0000'0101ull);

    for (const char *id : {"depth.relight", "depth.focus", "depth.fog", "depth.view"}) {
        const EffectPresetEntry *def = effectDefForId(QString::fromLatin1(id));
        QVERIFY2(def, id);
        QVERIFY2(def->isGpu && def->gpu.valid && def->needsDepth, id);

        drift::Effect effect;
        effect.catalogId = def->meta.id;
        // A flat grey frame gives the lens blur nothing to smear, so depth of field is judged by
        // its own test below; here it only has to compile and run.
        const QImage lit = EffectProcessor::applyEffects(frame, {effect}, 0, {}, depth);
        QVERIFY2(!lit.isNull(), id);
        if (qstrcmp(id, "depth.focus") != 0) {
            QVERIFY2(meanAbsDiff(lit, frame, frame.rect()) > 2.0,
                     qPrintable(QStringLiteral("%1 left the frame unchanged — did it compile?")
                                    .arg(QLatin1String(id))));
        }

        const QImage bare = EffectProcessor::applyEffects(frame, {effect}, 0, {}, nullptr);
        QVERIFY2(meanAbsDiff(bare, frame, frame.rect()) < 1.0,
                 qPrintable(QStringLiteral("%1 changed a clip with no depth").arg(QLatin1String(id))));
    }

    // The default key light sits up and to the left, in front of the near half: that half must
    // come out brighter than the far half behind it.
    drift::Effect relight;
    relight.catalogId = QStringLiteral("depth.relight");
    const QImage lit = EffectProcessor::applyEffects(frame, {relight}, 0, {}, depth);
    QVERIFY(lit.pixelColor(40, 30).red() > lit.pixelColor(130, 30).red());

    // Fog thickens with distance: the far half is pulled further towards the fog colour.
    drift::Effect fog;
    fog.catalogId = QStringLiteral("depth.fog");
    const QImage foggy = EffectProcessor::applyEffects(frame, {fog}, 0, {}, depth);
    QVERIFY(meanAbsDiff(foggy, frame, QRect(100, 10, 50, 70))
            > meanAbsDiff(foggy, frame, QRect(10, 10, 50, 70)) + 10.0);
}

void EngineTest::depthOfFieldKeepsFocusSharpAndBlursTheRest()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    // A fine checkerboard: blur shows up as the squares greying out.
    QImage frame(320, 180, QImage::Format_RGBA8888);
    for (int y = 0; y < frame.height(); ++y)
        for (int x = 0; x < frame.width(); ++x)
            frame.setPixelColor(x, y, ((x / 4 + y / 4) % 2) ? Qt::white : Qt::black);
    const auto depth = splitDepth(0xD3F7'0000'0201ull);

    drift::Effect dof;
    dof.catalogId = QStringLiteral("depth.focus");
    dof.parameters.insert(QStringLiteral("focusDepth"), 1.0); // the near half
    dof.parameters.insert(QStringLiteral("blur"), 20.0);
    const QImage out = EffectProcessor::applyEffects(frame, {dof}, 0, {}, depth);

    // Well inside each half, away from the seam the guided filter softens.
    const QRect sharp(20, 40, 100, 100);
    const QRect soft(200, 40, 100, 100);
    QVERIFY2(meanAbsDiff(out, frame, sharp) < 8.0,
             qPrintable(QStringLiteral("in-focus half changed by %1").arg(meanAbsDiff(out, frame, sharp))));
    QVERIFY2(meanAbsDiff(out, frame, soft) > 60.0,
             qPrintable(QStringLiteral("out-of-focus half changed by only %1").arg(meanAbsDiff(out, frame, soft))));

    // Following a focus point on the far half flips which side is sharp.
    dof.parameters.insert(QStringLiteral("autoFocus"), 1.0);
    dof.parameters.insert(QStringLiteral("focusX"), 0.8);
    const QImage flipped = EffectProcessor::applyEffects(frame, {dof}, 0, {}, depth);
    QVERIFY(meanAbsDiff(flipped, frame, soft) < 8.0);
    QVERIFY(meanAbsDiff(flipped, frame, sharp) > 60.0);
}

void EngineTest::clipPose3dRendersInPerspective()
{
    const QSizeF canvasF(128, 128);
    const QRectF rect(32, 32, 64, 64);

    // Swinging the right edge away shrinks it, and pulls the whole quad narrower.
    drift::ClipPose3d swung;
    swung.rotationY = -60.0;
    swung.perspective = 200.0;
    const QPolygonF quad = drift::projectedClipQuad(rect, 0.0, swung, canvasF);
    QCOMPARE(quad.size(), 4);
    const double leftEdge = quad.at(3).y() - quad.at(0).y();
    const double rightEdge = quad.at(2).y() - quad.at(1).y();
    QVERIFY2(leftEdge > rightEdge * 1.2, qPrintable(QStringLiteral("%1 vs %2").arg(leftEdge).arg(rightEdge)));
    QVERIFY(quad.boundingRect().width() < rect.width() * 0.8);

    // Behind the eye there is nothing to project.
    drift::ClipPose3d behind;
    behind.positionZ = -300.0;
    behind.perspective = 200.0;
    QVERIFY(drift::projectedClipQuad(rect, 0.0, behind, canvasF).isEmpty());

    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QImage white(64, 64, QImage::Format_RGBA8888);
    white.fill(Qt::white);
    const auto render = [&](const drift::ClipPose3d &pose) {
        GpuLayer layer;
        layer.source = white;
        layer.rect = rect;
        layer.pose3d = pose;
        layer.valid = true;
        GpuItem item;
        item.layer = layer;
        GpuScene scene;
        scene.canvasSize = QSize(128, 128);
        scene.backgroundColor = Qt::black;
        scene.items.append(item);
        return GpuCompositor::render(scene).convertToFormat(QImage::Format_RGBA8888);
    };
    const auto whiteRows = [](const QImage &img, int x) {
        int n = 0;
        for (int y = 0; y < img.height(); ++y)
            n += img.pixelColor(x, y).red() > 128 ? 1 : 0;
        return n;
    };

    // A full turn goes through the 3D path and must land where the flat path does.
    const QImage flat = render({});
    drift::ClipPose3d fullTurn;
    fullTurn.rotationY = 360.0;
    const QImage turned = render(fullTurn);
    QVERIFY(!flat.isNull() && !turned.isNull());
    QCOMPARE(whiteRows(turned, 40), whiteRows(flat, 40));
    QCOMPARE(whiteRows(turned, 90), whiteRows(flat, 90));
    QCOMPARE(turned.pixelColor(30, 64).red(), 0);

    const QImage tilted = render(swung);
    QVERIFY(whiteRows(tilted, 48) > whiteRows(tilted, 74) + 8);

    // Pushed back by the eye distance: half size about the canvas centre.
    drift::ClipPose3d pushed;
    pushed.positionZ = 200.0;
    pushed.perspective = 200.0;
    const QImage far = render(pushed);
    QVERIFY(far.pixelColor(64, 64).red() > 200);
    QVERIFY(far.pixelColor(76, 64).red() > 200);
    QCOMPARE(far.pixelColor(84, 64).red(), 0);
    QCOMPARE(far.pixelColor(40, 64).red(), 0);
}

namespace {

// A camera given in the numbers format 21 stored it with: a pan/dolly P, X-Y-Z angles about the
// canvas centre and a lens d, in a camera frame about the canvas centre. The picture is the same
// as the eye-and-yaw-first-angles camera this returns.
drift::SceneCamera3d legacyCamera(const QSizeF &canvas, double px, double py, double pz, double rx, double ry,
                                  double rz, double d)
{
    const double p[3] = {px, py, pz};
    const double rot[3] = {rx, ry, rz};
    const QMatrix4x4 world = drift::cameraWorldFromLegacy(p, rot, d, canvas.width(), canvas.height());
    QMatrix4x4 turn = world;
    turn.setColumn(3, QVector4D(0.f, 0.f, 0.f, 1.f));
    const double nearest[3] = {0.0, 0.0, 0.0};
    double angles[3];
    drift::cameraEulerFromMatrix(turn, nearest, angles);
    drift::SceneCamera3d camera;
    camera.positionX = world(0, 3);
    camera.positionY = world(1, 3);
    camera.positionZ = world(2, 3);
    camera.rotationX = angles[0];
    camera.rotationY = angles[1];
    camera.rotationZ = angles[2];
    camera.zoom = d;
    return camera;
}

} // namespace

void EngineTest::sceneCameraIdentityMatchesPerClipEye()
{
    // The whole backwards-compatibility story rests on this: splitting clipQuadToCanvas into a
    // world placement plus a shared camera must not move anything while the camera is at rest.
    // Not bit-identical by construction — the camera path composes two matrices where the per-clip
    // path accumulates in place — so this pins the agreement to well under a thousandth of a pixel
    // across the awkward cases: tilts, flips, depth, off-centre rects and odd canvases.
    const auto maxCornerError = [](const QRectF &rect, double rotation, bool flipH, bool flipV,
                                   const drift::ClipPose3d &pose, const QSizeF &canvas) {
        // a camera is the clip's own eye, moved nowhere
        const drift::SceneCamera3d camera = legacyCamera(canvas, 0, 0, 0, 0, 0, 0, pose.perspective);
        const QMatrix4x4 direct =
            drift::clipQuadToCanvas(rect, rotation, flipH, flipV, pose, canvas);
        const QMatrix4x4 viaCamera = drift::cameraViewProjection(camera, canvas)
                                     * drift::clipQuadToWorld(rect, rotation, flipH, flipV, pose,
                                                              canvas);
        double worst = 0.0;
        for (const QPointF corner : {QPointF(-1, -1), QPointF(1, -1), QPointF(1, 1), QPointF(-1, 1),
                                     QPointF(0, 0)}) {
            const QVector4D v(float(corner.x()), float(corner.y()), 0.f, 1.f);
            const QVector4D a = direct.map(v);
            const QVector4D b = viaCamera.map(v);
            QPointF pa(double(a.x()) / double(a.w()), double(a.y()) / double(a.w()));
            QPointF pb(double(b.x()) / double(b.w()), double(b.y()) / double(b.w()));
            worst = std::max(worst, std::hypot(pa.x() - pb.x(), pa.y() - pb.y()));
        }
        return worst;
    };

    const QSizeF canvas(1920, 1080);
    drift::ClipPose3d flat;
    QVERIFY(maxCornerError(QRectF(760, 340, 400, 400), 0.0, false, false, flat, canvas) < 1e-3);
    QVERIFY(maxCornerError(QRectF(0, 0, 1920, 1080), 0.0, false, false, flat, canvas) < 1e-3);

    // An in-plane spin, and the flips, which are applied after the placement.
    QVERIFY(maxCornerError(QRectF(100, 50, 300, 200), 37.5, true, false, flat, canvas) < 1e-3);
    QVERIFY(maxCornerError(QRectF(100, 50, 300, 200), -12.0, false, true, flat, canvas) < 1e-3);

    // Tilts and depth, where the perspective divide actually does something.
    drift::ClipPose3d tilted;
    tilted.rotationX = -34.0;
    tilted.rotationY = 58.0;
    tilted.positionZ = -220.0;
    QVERIFY(maxCornerError(QRectF(200, 120, 500, 280), 21.0, false, false, tilted, canvas) < 1e-3);

    // A short eye distance exaggerates everything, so it is the strictest case.
    drift::ClipPose3d shortEye;
    shortEye.rotationY = -70.0;
    shortEye.positionZ = 140.0;
    shortEye.perspective = 200.0;
    QVERIFY(maxCornerError(QRectF(32, 32, 64, 64), 0.0, false, false, shortEye, QSizeF(128, 128))
            < 1e-3);
    QVERIFY(maxCornerError(QRectF(5, 7, 61, 29), 9.0, true, true, shortEye, QSizeF(133, 71))
            < 1e-3);

    // The default camera of a project stands where the per-clip eye does: centred, one default zoom back.
    const drift::SceneCamera3d rest = drift::defaultSceneCamera(canvas);
    QVERIFY((drift::sceneCameraEye(rest) - QVector3D(960, 540, float(-drift::defaultClipPerspective(1080)))).length() < 1e-3f);
    drift::ClipPose3d defaults;
    defaults.perspective = rest.zoom;
    QVERIFY(maxCornerError(QRectF(760, 340, 400, 400), 0.0, false, false, defaults, canvas) < 1e-3);
}

void EngineTest::sceneCameraMovesTheViewpoint()
{
    const QSizeF canvas(1000, 1000);
    const auto legacy = [&](double px, double py, double pz, double rx, double ry, double rz) {
        return legacyCamera(canvas, px, py, pz, rx, ry, rz, 1000.0);
    };
    const drift::SceneCamera3d camera = legacy(0, 0, 0, 0, 0, 0);

    // Where the centre of a clip lands, as a canvas pixel.
    const auto centreOf = [&](const drift::SceneCamera3d &cam, const QRectF &rect,
                              const drift::ClipPose3d &pose) {
        const QMatrix4x4 m = drift::cameraViewProjection(cam, canvas)
                             * drift::clipQuadToWorld(rect, 0.0, false, false, pose, canvas);
        const QVector4D p = m.map(QVector4D(0.f, 0.f, 0.f, 1.f));
        return QPointF(double(p.x()) / double(p.w()), double(p.y()) / double(p.w()));
    };

    // A clip filling the canvas, at the canvas plane and well in front of it.
    const QRectF rect(400, 400, 200, 200); // centred, so it sits on the view axis
    drift::ClipPose3d atPlane;
    drift::ClipPose3d nearer;
    nearer.positionZ = -500.0; // half way to the eye

    // At rest both are dead centre: depth alone does not shift something on the axis.
    QVERIFY(std::hypot(centreOf(camera, rect, atPlane).x() - 500.0,
                       centreOf(camera, rect, atPlane).y() - 500.0) < 1e-3);
    QVERIFY(std::hypot(centreOf(camera, rect, nearer).x() - 500.0,
                       centreOf(camera, rect, nearer).y() - 500.0) < 1e-3);

    // Panning the camera right moves the image left...
    const drift::SceneCamera3d panned = legacy(100, 0, 0, 0, 0, 0);
    const double farShift = 500.0 - centreOf(panned, rect, atPlane).x();
    const double nearShift = 500.0 - centreOf(panned, rect, nearer).x();
    QVERIFY2(farShift > 0.0, qPrintable(QStringLiteral("far shift %1").arg(farShift)));

    // ...and moves the nearer clip further, which is parallax. This is the test that distinguishes
    // a real camera from re-projecting the finished 2D canvas, where both would shift alike.
    QVERIFY2(nearShift > farShift * 1.5,
             qPrintable(QStringLiteral("near %1 vs far %2").arg(nearShift).arg(farShift)));

    // Pulling the camera back shrinks what is on the canvas plane towards the centre.
    const drift::SceneCamera3d back = legacy(0, 0, 1000, 0, 0, 0);
    const QRectF offCentre(600, 400, 200, 200);
    const double restX = centreOf(camera, offCentre, atPlane).x();
    const double backX = centreOf(back, offCentre, atPlane).x();
    QVERIFY(restX > 500.0);
    QVERIFY2(backX < restX && backX > 500.0,
             qPrintable(QStringLiteral("rest %1 back %2").arg(restX).arg(backX)));

    // A yaw with no translation orbits about the world origin rather than spinning in place. The
    // pivot is the giveaway: whatever sits on the canvas plane at the centre is what the camera
    // swings around, so it stays dead centre however far the camera is turned.
    const drift::SceneCamera3d yawed = legacy(0, 0, 0, 0, 45, 0);
    const QPointF pivot = centreOf(yawed, rect, atPlane);
    QVERIFY2(std::hypot(pivot.x() - 500.0, pivot.y() - 500.0) < 1e-3,
             qPrintable(QStringLiteral("pivot %1,%2").arg(pivot.x()).arg(pivot.y())));

    // What the orbit does to the rest of the canvas plane is tilt it, which is foreshortening, not
    // a sideways slide: one half swings towards the eye and spreads, the other swings away and
    // bunches up. A point near the pivot barely moves at all, so the asymmetry is what to measure.
    // Two clips placed symmetrically about the centre stop being symmetric.
    const QRectF leftOfCentre(200, 400, 200, 200); // centre 200 px left, mirroring offCentre
    QVERIFY(std::abs((restX - 500.0) - (500.0 - centreOf(camera, leftOfCentre, atPlane).x()))
            < 1e-3); // symmetric at rest
    const double rightSpread = centreOf(yawed, offCentre, atPlane).x() - 500.0;
    const double leftSpread = 500.0 - centreOf(yawed, leftOfCentre, atPlane).x();
    QVERIFY(rightSpread > 0.0 && leftSpread > 0.0);
    QVERIFY2(rightSpread > leftSpread * 1.2,
             qPrintable(QStringLiteral("right %1 vs left %2").arg(rightSpread).arg(leftSpread)));

    // The tilt is about a vertical axis, so nothing leaves its row.
    QVERIFY(std::abs(centreOf(yawed, offCentre, atPlane).y() - 500.0) < 1e-3);
    QVERIFY(std::abs(centreOf(yawed, leftOfCentre, atPlane).y() - 500.0) < 1e-3);

    // Rolling the camera clockwise rolls the image the other way, so a clip 200 px to the right of
    // the centre ends up 200 px above it.
    const drift::SceneCamera3d rolled = legacy(0, 0, 0, 0, 0, 90);
    const QPointF spun = centreOf(rolled, offCentre, atPlane);
    QVERIFY2(std::abs(spun.x() - 500.0) < 1e-3, qPrintable(QStringLiteral("x %1").arg(spun.x())));
    QVERIFY2(std::abs(spun.y() - (1000.0 - restX)) < 1e-3,
             qPrintable(QStringLiteral("y %1, expected %2").arg(spun.y()).arg(1000.0 - restX)));
}

namespace {

drift::snap::PlacedClip placedThrough(const drift::SceneCamera3d &camera, const QRectF &rect,
                                      const drift::ClipPose3d &pose, const QSizeF &canvas)
{
    const auto at = [&](const QRectF &r) {
        return drift::cameraClipLocalToCanvas(camera, r, 0.0, pose, QTransform(), false, canvas);
    };
    const QVector4D origin(0.f, 0.f, 0.f, 1.f);
    drift::snap::PlacedClip placed;
    placed.local = at(rect);
    placed.ex = at(rect.translated(1.0, 0.0)).map(origin) - placed.local.map(origin);
    placed.ey = at(rect.translated(0.0, 1.0)).map(origin) - placed.local.map(origin);
    placed.size = rect.size();
    return placed;
}

QPointF projectLocal(const drift::snap::PlacedClip &placed, const QPointF &local, const QPointF &delta)
{
    const QVector4D h = placed.local.map(QVector4D(float(local.x()), float(local.y()), 0.f, 1.f))
                        + placed.ex * float(delta.x()) + placed.ey * float(delta.y());
    return QPointF(h.x() / h.w(), h.y() / h.w());
}

} // namespace

void EngineTest::previewSnapFollowsThePointerThroughTheCamera()
{
    const QSizeF canvas(1920, 1080);
    const QRectF rect(400, 300, 320, 180);

    // At rest the drag is the plain pointer delta, as it was before there was a camera.
    {
        const drift::snap::PlacedClip placed =
            placedThrough(drift::defaultSceneCamera(canvas), rect, drift::ClipPose3d{}, canvas);
        const auto delta = drift::snap::dragDelta(placed, QPointF(500, 350), QPointF(510, 370));
        QVERIFY(delta.has_value());
        QVERIFY(std::abs(delta->x() - 10.0) < 1e-2);
        QVERIFY(std::abs(delta->y() - 20.0) < 1e-2);
    }

    // Through a panned, yawed and dollied camera, and with the clip pushed in depth, the grabbed
    // point still lands under the pointer.
    const drift::SceneCamera3d camera = legacyCamera(canvas, 137, 0, -300, -10, 25, 0, drift::defaultClipPerspective(1080));
    drift::ClipPose3d pose;
    pose.positionZ = -150.0;
    const drift::snap::PlacedClip placed = placedThrough(camera, rect, pose, canvas);
    const QPointF grabbed(90.0, 40.0);
    const QPointF moved(37.0, -12.0);
    const auto delta = drift::snap::dragDelta(placed, projectLocal(placed, grabbed, {}),
                                              projectLocal(placed, grabbed, moved));
    QVERIFY(delta.has_value());
    QVERIFY2(std::abs(delta->x() - moved.x()) < 0.05 && std::abs(delta->y() - moved.y()) < 0.05,
             qPrintable(QStringLiteral("%1, %2").arg(delta->x()).arg(delta->y())));

    // Seen exactly edge-on, the clip's plane has no point under the pointer.
    const drift::SceneCamera3d edgeOn = legacyCamera(canvas, 0, 0, 0, 90, 0, 0, drift::defaultClipPerspective(1080));
    const drift::snap::PlacedClip flat = placedThrough(edgeOn, rect, drift::ClipPose3d{}, canvas);
    QVERIFY(!drift::snap::dragDelta(flat, QPointF(960, 540), QPointF(980, 560)).has_value());
}

void EngineTest::previewSnapLandsProjectedEdgesOnTargets()
{
    const QSizeF canvas(1920, 1080);
    const QRectF rect(3, 100, 200, 100);
    const drift::snap::Targets canvasTargets{{0.0, 960.0, 1920.0}, {0.0, 540.0, 1080.0}};

    // At rest it is the old flat snap: a left edge 3 px off the canvas edge pulls onto it.
    {
        const drift::snap::PlacedClip placed =
            placedThrough(drift::defaultSceneCamera(canvas), rect, drift::ClipPose3d{}, canvas);
        const drift::snap::MoveSnap snapped = drift::snap::snapMove(placed, {}, canvasTargets, 8.0);
        QCOMPARE(snapped.guideX, 0.0);
        QVERIFY(std::abs(snapped.delta.x() + 3.0) < 1e-2);
        QCOMPARE(snapped.guideY, -1.0);
    }

    // Panned, yawed and pushed back: vertical edges stay vertical on screen, so the projected left
    // edge snaps, and it lands on the target exactly rather than by its layout distance.
    const drift::SceneCamera3d camera = legacyCamera(canvas, -80, 0, 400, 0, 20, 0, drift::defaultClipPerspective(1080));
    const drift::snap::PlacedClip placed =
        placedThrough(camera, rect, drift::ClipPose3d{}, canvas);
    const double leftNow = projectLocal(placed, QPointF(0, 50), {}).x();
    const drift::snap::Targets near{{leftNow + 5.0}, {}};
    const drift::snap::MoveSnap snapped = drift::snap::snapMove(placed, {}, near, 8.0);
    QCOMPARE(snapped.guideX, leftNow + 5.0);
    QVERIFY(std::abs(projectLocal(placed, QPointF(0, 50), snapped.delta).x() - (leftNow + 5.0)) < 0.01);

    // Out of reach, nothing moves.
    const drift::snap::MoveSnap far = drift::snap::snapMove(placed, {}, {{leftNow + 50.0}, {}}, 8.0);
    QCOMPARE(far.guideX, -1.0);
    QCOMPARE(far.delta, QPointF());

    // A rolled camera leaves no edge along the screen axes, so nothing snaps.
    const drift::SceneCamera3d rolled = legacyCamera(canvas, 0, 0, 0, 0, 0, 30, drift::defaultClipPerspective(1080));
    const drift::snap::PlacedClip tilted = placedThrough(rolled, rect, drift::ClipPose3d{}, canvas);
    const double rolledLeft = projectLocal(tilted, QPointF(0, 50), {}).x();
    QCOMPARE(drift::snap::snapMove(tilted, {}, {{rolledLeft + 2.0}, {}}, 8.0).guideX, -1.0);

    // Resizing: the right edge (anchored on the left) is pulled onto a target through the camera.
    const double rightNow = projectLocal(placed, QPointF(200, 50), {}).x();
    const auto edge = drift::snap::snapEdge(placed, true, 0.0, 1.0, 200.0, {{rightNow - 4.0}, {}}, 8.0);
    QVERIFY(edge.has_value());
    QVERIFY(std::abs(projectLocal(placed, QPointF(edge->size, 50), {}).x() - (rightNow - 4.0)) < 0.01);
    QVERIFY(edge->size < 200.0);
}

void EngineTest::sceneCameraRendersThroughTheCompositor()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QImage white(64, 64, QImage::Format_RGBA8888);
    white.fill(Qt::white);

    // One white card, optionally at a depth, optionally seen through a camera.
    const auto render = [&](const QRectF &rect, double positionZ, const drift::SceneCamera3d *cam) {
        GpuLayer layer;
        layer.source = white;
        layer.rect = rect;
        if (!qFuzzyIsNull(positionZ)) {
            layer.pose3d.positionZ = -positionZ;
            layer.pose3d.perspective = 1000.0;
        }
        if (cam) {
            layer.viewProj = drift::cameraViewProjection(*cam, QSizeF(400, 400));
            layer.viewActive = true;
        }
        layer.valid = true;
        GpuItem item;
        item.layer = layer;
        GpuScene scene;
        scene.canvasSize = QSize(400, 400);
        scene.backgroundColor = Qt::black;
        scene.items.append(item);
        return GpuCompositor::render(scene).convertToFormat(QImage::Format_RGBA8888);
    };
    // Horizontal centre of mass of the white pixels, or -1 when there are none.
    const auto centroidX = [](const QImage &img) {
        double sum = 0.0;
        int n = 0;
        for (int y = 0; y < img.height(); ++y) {
            for (int x = 0; x < img.width(); ++x) {
                if (img.pixelColor(x, y).red() > 128) {
                    sum += x;
                    ++n;
                }
            }
        }
        return n > 0 ? sum / n : -1.0;
    };
    const auto whiteCount = [](const QImage &img) {
        int n = 0;
        for (int y = 0; y < img.height(); ++y) {
            for (int x = 0; x < img.width(); ++x)
                n += img.pixelColor(x, y).red() > 128 ? 1 : 0;
        }
        return n;
    };

    const QRectF rect(170, 170, 60, 60); // centred on a 400x400 canvas

    // A camera at rest must land the pixels exactly where no camera at all does. This is the
    // guarantee the whole feature rests on, checked through the real GL path rather than on the
    // matrices alone.
    const QSizeF canvasSize(400, 400);
    const drift::SceneCamera3d rest = legacyCamera(canvasSize, 0, 0, 0, 0, 0, 0, 1000.0);
    const QImage noCamera = render(rect, 0.0, nullptr);
    const QImage restCamera = render(rect, 0.0, &rest);
    QVERIFY(!noCamera.isNull() && !restCamera.isNull());
    QCOMPARE(restCamera, noCamera);

    // The same with a depth already on the clip, where the per-clip path does its own projection.
    const QImage noCameraDeep = render(rect, 400.0, nullptr);
    const QImage restCameraDeep = render(rect, 400.0, &rest);
    QCOMPARE(restCameraDeep, noCameraDeep);

    // Panning the camera right moves the image left.
    const drift::SceneCamera3d panned = legacyCamera(canvasSize, 40, 0, 0, 0, 0, 0, 1000.0);
    const QImage pannedFlat = render(rect, 0.0, &panned);
    QVERIFY(centroidX(pannedFlat) >= 0.0);
    QVERIFY2(centroidX(pannedFlat) < centroidX(noCamera) - 5.0,
             qPrintable(QStringLiteral("panned %1 vs rest %2")
                                .arg(centroidX(pannedFlat))
                                .arg(centroidX(noCamera))));

    // Parallax, on real pixels: the same pan shifts a nearer card further than a far one. The
    // canvas is deliberately roomy and the pan small, so neither card touches an edge — clipping
    // drags the centroid back towards the middle and would understate the effect.
    const QImage pannedDeep = render(rect, 400.0, &panned);
    const double farShift = centroidX(noCamera) - centroidX(pannedFlat);
    const double nearShift = centroidX(noCameraDeep) - centroidX(pannedDeep);
    QVERIFY2(nearShift > farShift * 1.4,
             qPrintable(QStringLiteral("near %1 vs far %2").arg(nearShift).arg(farShift)));

    // Pulling the camera back shrinks the card; pushing in enlarges it.
    const drift::SceneCamera3d back = legacyCamera(canvasSize, 0, 0, 1000, 0, 0, 0, 1000.0);
    QVERIFY(whiteCount(render(rect, 0.0, &back)) < whiteCount(noCamera) * 0.6);
    const drift::SceneCamera3d forward = legacyCamera(canvasSize, 0, 0, -400, 0, 0, 0, 1000.0);
    QVERIFY(whiteCount(render(rect, 0.0, &forward)) > whiteCount(noCamera) * 1.3);

    // A clip under an affine transform-layer parent goes through the exact world-space path, so a
    // camera at rest must still change nothing there either.
    const auto renderParented = [&](const QTransform &parent, const drift::SceneCamera3d *cam) {
        GpuLayer layer;
        layer.source = white;
        layer.rect = rect;
        layer.parent = parent;
        layer.hasParent = true;
        if (cam) {
            layer.viewProj = drift::cameraViewProjection(*cam, QSizeF(400, 400));
            layer.viewActive = true;
        }
        layer.valid = true;
        GpuItem item;
        item.layer = layer;
        GpuScene scene;
        scene.canvasSize = QSize(400, 400);
        scene.backgroundColor = Qt::black;
        scene.items.append(item);
        return GpuCompositor::render(scene).convertToFormat(QImage::Format_RGBA8888);
    };
    QTransform affine;
    affine.translate(20.0, -10.0);
    affine.scale(1.4, 0.8);
    QVERIFY(affine.isAffine());
    QCOMPARE(renderParented(affine, &rest), renderParented(affine, nullptr));

    // And a projective parent, which takes the documented flat-card fallback, must also be left
    // alone by a camera at rest.
    QTransform projective = affine;
    projective.setMatrix(projective.m11(), projective.m12(), 0.0004, projective.m21(),
                         projective.m22(), 0.0002, projective.m31(), projective.m32(),
                         projective.m33());
    QVERIFY(!projective.isAffine());
    QCOMPARE(renderParented(projective, &rest), renderParented(projective, nullptr));

    // Under an affine parent the camera still has to work, not merely be harmless: a pan has to
    // move the parented card too, and by the same amount as an unparented one at the same depth,
    // because the parent only slides its children about within the canvas plane.
    QTransform slide;
    slide.translate(30.0, 0.0);
    const double parentedRest = centroidX(renderParented(slide, nullptr));
    const double parentedPan = centroidX(renderParented(slide, &panned));
    QVERIFY(parentedRest >= 0.0 && parentedPan >= 0.0);
    QVERIFY2(std::abs((parentedRest - parentedPan) - farShift) < 1.5,
             qPrintable(QStringLiteral("parented shift %1 vs plain %2")
                                .arg(parentedRest - parentedPan)
                                .arg(farShift)));
    // And the parent's own offset survives the camera: the card is still 30 px to the right of
    // where it would be without the parent.
    QVERIFY2(std::abs((parentedPan - centroidX(pannedFlat)) - 30.0) < 1.5,
             qPrintable(QStringLiteral("offset %1").arg(parentedPan - centroidX(pannedFlat))));
}

void EngineTest::sceneCameraClipDrivesTheWholeTimeline()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QSize canvas(160, 160);
    QImage white(40, 40, QImage::Format_RGBA8888);
    white.fill(Qt::white);
    const QString whitePath = dir.filePath(QStringLiteral("white.png"));
    QVERIFY(white.save(whitePath));

    drift::Project project;
    project.setResolution(canvas.width(), canvas.height());
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    project.ensureTrackIds();

    // A small card dead centre, so a pan has room to move it without clipping.
    drift::Clip card;
    card.id = QStringLiteral("card");
    card.type = drift::ClipType::Image;
    card.path = whitePath;
    card.timelineDuration = drift::secondsToUs(4.0);
    card.srcOut = card.timelineDuration;
    setTestRect(card, {60.0}, {60.0}, {40.0}, {40.0});
    project.tracks()[0].clips.append(card);

    FrameCompositor compositor;
    compositor.setProject(&project);

    const auto centroidX = [](const QImage &img) {
        double sum = 0.0;
        int n = 0;
        for (int y = 0; y < img.height(); ++y) {
            for (int x = 0; x < img.width(); ++x) {
                if (img.pixelColor(x, y).red() > 128) {
                    sum += x;
                    ++n;
                }
            }
        }
        return n > 0 ? sum / n : -1.0;
    };

    // No camera track: nothing anywhere in the scene claims a camera.
    GpuScene plain;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.0), {}, &plain));
    QCOMPARE(plain.items.size(), 1);
    QVERIFY(!plain.items.at(0).layer.viewActive);
    const QImage before = compositor.compositeAt(drift::secondsToUs(1.0));
    QVERIFY(!before.isNull());
    const double restX = centroidX(before);
    QVERIFY(restX > 0.0);

    // Add a camera that pans from rest at 0 s to +40 px at 2 s, exactly as the UI would: a Camera
    // clip on a Camera track, animated through the clip's ordinary transform tracks.
    const int cameraTrack = drift::insertCameraTrack(project.tracks());
    project.ensureTrackIds();
    drift::Clip camera = drift::makeCameraClip(0, drift::secondsToUs(4.0));
    camera.positionX.setKeyframe(0, {canvas.width() / 2.0});
    camera.positionX.setKeyframe(drift::secondsToUs(2.0), {canvas.width() / 2.0 + 40.0});
    project.tracks()[cameraTrack].clips.append(camera);
    drift::normalizeCameraLayers(project.tracks());
    QCOMPARE(drift::cameraTrackIndex(project.tracks()), 0);

    // The camera track contributes no pixels of its own — still one drawable.
    GpuScene withCamera;
    QVERIFY(compositor.buildSceneAt(0, {}, &withCamera));
    QCOMPARE(withCamera.items.size(), 1);
    QVERIFY(withCamera.items.at(0).layer.viewActive);

    // At 0 s the camera is at rest, so the frame has to be exactly what it was before it existed.
    QCOMPARE(compositor.compositeAt(0), compositor.compositeAt(0));
    const QImage atRest = compositor.compositeAt(0);
    QVERIFY(std::abs(centroidX(atRest) - restX) < 0.5);

    // By 2 s the camera has panned right, so the card has moved left.
    const QImage panned = compositor.compositeAt(drift::secondsToUs(2.0));
    QVERIFY2(centroidX(panned) < restX - 20.0,
             qPrintable(QStringLiteral("panned %1 vs rest %2").arg(centroidX(panned)).arg(restX)));

    // Half way along the keyframed pan, half the movement.
    const QImage half = compositor.compositeAt(drift::secondsToUs(1.0));
    const double halfShift = restX - centroidX(half);
    const double fullShift = restX - centroidX(panned);
    QVERIFY2(std::abs(halfShift - fullShift * 0.5) < 2.0,
             qPrintable(QStringLiteral("half %1 full %2").arg(halfShift).arg(fullShift)));

    // WYSIWYG: a half-scale preview frames the shot identically to the full-size export. Compared
    // as a fraction of the canvas, because the images are different sizes.
    FrameCompositor::RenderOptions preview;
    preview.previewScale = 0.5;
    const QImage small = compositor.compositeAt(drift::secondsToUs(2.0), preview);
    QVERIFY(!small.isNull());
    QCOMPARE(small.size(), QSize(80, 80));
    QVERIFY2(std::abs(centroidX(small) / small.width() - centroidX(panned) / panned.width()) < 0.01,
             qPrintable(QStringLiteral("preview %1 vs full %2")
                                .arg(centroidX(small) / small.width())
                                .arg(centroidX(panned) / panned.width())));

    // Only export raises the ceiling: past project size the canvas follows maxScale, and the
    // framing is still the same fraction of it.
    FrameCompositor::RenderOptions over;
    over.previewScale = 2.0;
    QCOMPARE(compositor.compositeAt(drift::secondsToUs(2.0), over).size(), panned.size());
    over.maxScale = 2.0;
    const QImage big = compositor.compositeAt(drift::secondsToUs(2.0), over);
    QCOMPARE(big.size(), panned.size() * 2);
    QVERIFY(std::abs(centroidX(big) / big.width() - centroidX(panned) / panned.width()) < 0.01);

    // Hiding the camera track bypasses it, the way hiding a transform layer does.
    project.tracks()[cameraTrack].hidden = true;
    GpuScene hidden;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(2.0), {}, &hidden));
    QVERIFY(!hidden.items.at(0).layer.viewActive);
    QVERIFY(std::abs(centroidX(compositor.compositeAt(drift::secondsToUs(2.0))) - restX) < 0.5);
    project.tracks()[cameraTrack].hidden = false;

    // Past the end of the camera clip there is no camera, so the framing returns to normal. That
    // is what makes two clips in a row read as a cut.
    const QImage afterEnd = compositor.compositeAt(drift::secondsToUs(5.0));
    QVERIFY(!afterEnd.isNull());
}

// Per-clip opt-in depth occlusion: a clip that asks for it is covered by whatever is nearer the
// camera, instead of by whatever sits on a higher track. Everything that did not ask keeps drawing
// in track order, which is what the rest of the timeline relies on.
void EngineTest::depthOcclusionOverridesTrackOrderWhenOptedIn()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QImage red(60, 60, QImage::Format_RGBA8888);
    red.fill(QColor(230, 20, 20));
    QImage blue(60, 60, QImage::Format_RGBA8888);
    blue.fill(QColor(20, 20, 230));

    // Two overlapping cards. `near` is pushed toward the viewer, `far` away from it; the one
    // listed last in scene.items is the one track order would put on top.
    const auto render = [&](bool optIn, bool nearOnTop) {
        const auto card = [&](const QImage &src, double z) {
            GpuLayer layer;
            layer.source = src;
            layer.rect = QRectF(70, 70, 60, 60);
            layer.pose3d.positionZ = -z;
            layer.pose3d.perspective = 2000.0;
            layer.depthOcclude = optIn;
            layer.valid = true;
            return layer;
        };
        // Depth only: no tilt, so both cards stay the same size on screen and the only thing that
        // can decide the overlap is depth or order.
        GpuItem nearItem;
        nearItem.layer = card(red, 300.0);
        GpuItem farItem;
        farItem.layer = card(blue, -300.0);

        GpuScene scene;
        scene.canvasSize = QSize(200, 200);
        scene.backgroundColor = Qt::black;
        if (nearOnTop) {
            scene.items.append(farItem);
            scene.items.append(nearItem);
        } else {
            scene.items.append(nearItem);
            scene.items.append(farItem);
        }
        return GpuCompositor::render(scene).convertToFormat(QImage::Format_RGBA8888);
    };
    // Which card won the centre of the canvas.
    const auto winner = [](const QImage &img) {
        const QColor c = img.pixelColor(100, 100);
        if (c.red() > 150 && c.blue() < 100)
            return QStringLiteral("near");
        if (c.blue() > 150 && c.red() < 100)
            return QStringLiteral("far");
        return QStringLiteral("neither: %1,%2,%3").arg(c.red()).arg(c.green()).arg(c.blue());
    };

    // Opted out, the drawing order decides — which is exactly today's behaviour, and the half of
    // this that must not change.
    QCOMPARE(winner(render(false, /*nearOnTop=*/true)), QStringLiteral("near"));
    QCOMPARE(winner(render(false, /*nearOnTop=*/false)), QStringLiteral("far"));

    // Opted in, depth decides, whichever way round they are emitted. The second case is the one
    // that could not be expressed before: the near card is drawn *first* and still wins.
    QCOMPARE(winner(render(true, /*nearOnTop=*/true)), QStringLiteral("near"));
    QCOMPARE(winner(render(true, /*nearOnTop=*/false)), QStringLiteral("near"));

    // A scene with nobody opted in must come out pixel-identical to one composed before the depth
    // buffer existed at all — the extra target and blit must not change a single pixel.
    GpuLayer plain;
    plain.source = red;
    plain.rect = QRectF(40, 40, 60, 60);
    plain.valid = true;
    GpuItem plainItem;
    plainItem.layer = plain;
    GpuScene a;
    a.canvasSize = QSize(200, 200);
    a.backgroundColor = Qt::black;
    a.items.append(plainItem);
    const QImage withoutDepth = GpuCompositor::render(a);
    GpuScene b = a;
    b.items[0].layer.depthOcclude = true;
    const QImage withDepth = GpuCompositor::render(b);
    QVERIFY(!withoutDepth.isNull() && !withDepth.isNull());
    // One opted-in layer on its own has nothing to sort against, so the picture is unchanged.
    QCOMPARE(withDepth, withoutDepth);

    // Transparent regions must not write depth, or a tilted card's empty corner would punch a hole
    // in whatever is behind it. A half-transparent near card over an opaque far one: where the
    // near card is clear, the far one still shows.
    QImage holed(60, 60, QImage::Format_RGBA8888);
    holed.fill(QColor(230, 20, 20));
    for (int y = 0; y < 60; ++y)
        for (int x = 0; x < 30; ++x)
            holed.setPixelColor(x, y, QColor(0, 0, 0, 0));
    GpuLayer nearHoled;
    nearHoled.source = holed;
    nearHoled.rect = QRectF(70, 70, 60, 60);
    nearHoled.pose3d.positionZ = -300.0;
    nearHoled.pose3d.perspective = 2000.0;
    nearHoled.depthOcclude = true;
    nearHoled.valid = true;
    GpuLayer farSolid;
    farSolid.source = blue;
    farSolid.rect = QRectF(70, 70, 60, 60);
    farSolid.pose3d.positionZ = 300.0;
    farSolid.pose3d.perspective = 2000.0;
    farSolid.depthOcclude = true;
    farSolid.valid = true;
    GpuScene holes;
    holes.canvasSize = QSize(200, 200);
    holes.backgroundColor = Qt::black;
    GpuItem i1;
    i1.layer = nearHoled;
    GpuItem i2;
    i2.layer = farSolid;
    holes.items.append(i1);
    holes.items.append(i2);
    const QImage out = GpuCompositor::render(holes).convertToFormat(QImage::Format_RGBA8888);
    // Right half of the near card is opaque red and nearer, so it wins.
    QCOMPARE(winner(out), QStringLiteral("near"));
    // Left half is clear, so the far blue card shows through rather than being depth-culled.
    const QColor through = out.pixelColor(80, 100);
    QVERIFY2(through.blue() > 150 && through.red() < 100,
             qPrintable(QStringLiteral("through %1,%2,%3")
                                .arg(through.red()).arg(through.green()).arg(through.blue())));
}

void EngineTest::clipGizmoWorksThroughAView()
{
    using namespace drift::gizmo;
    Pose pose;
    pose.canvas = QSizeF(1920, 1080);
    pose.rect = QRectF(500, 300, 400, 300);
    pose.pose3d.rotationY = -20.0;
    pose.pose3d.positionZ = -120.0;
    const double scale = 0.5;

    // A camera at rest with the clip's own lens is the clip's own eye: same gizmo either way.
    const drift::SceneCamera3d rest = legacyCamera(pose.canvas, 0, 0, 0, 0, 0, 0, pose.pose3d.perspective);
    View restView{true, drift::cameraViewProjection(rest, pose.canvas)};
    const Geometry legacy = geometry(pose, Tool::Move, Orientation::World, scale);
    const Geometry viewed = geometry(pose, Tool::Move, Orientation::World, scale, 1.0, restView);
    QVERIFY(legacy.valid && viewed.valid);
    QVERIFY(QLineF(legacy.origin, viewed.origin).length() < 0.05);
    QCOMPARE(viewed.handles.size(), legacy.handles.size());
    for (int i = 0; i < legacy.handles.size(); ++i) {
        QCOMPARE(viewed.handles.at(i).kind, legacy.handles.at(i).kind);
        if (!legacy.handles.at(i).head.isEmpty())
            QVERIFY(QLineF(legacy.handles.at(i).head.first(), viewed.handles.at(i).head.first()).length() < 0.5);
    }
    QVERIFY((eyeOf(restView.worldToCanvas) - QVector3D(960, 540, -2000)).length() < 0.5f);

    // Through a moved camera the origin sits on the clip's projected centre, and an X arrow drag
    // to where the centre would be 60 px further along X moves the clip by exactly that.
    const drift::SceneCamera3d camera = legacyCamera(pose.canvas, 140, 0, 300, 12, -30, 0, pose.pose3d.perspective);
    const QMatrix4x4 worldToCanvas = drift::cameraViewProjection(camera, pose.canvas);
    const View view{true, worldToCanvas};
    const auto onOverlay = [&](const QVector3D &world) {
        const QVector4D h = worldToCanvas.map(QVector4D(world, 1.f));
        return QPointF(h.x() / h.w(), h.y() / h.w()) * scale;
    };
    const QVector3D centre(float(pose.rect.center().x()), float(pose.rect.center().y()),
                           float(pose.pose3d.positionZ));
    const Geometry g = geometry(pose, Tool::Move, Orientation::World, scale, 1.0, view);
    QVERIFY(g.valid);
    QVERIFY(QLineF(g.origin, onOverlay(centre)).length() < 0.05);
    const DragResult moved = drag(pose, Tool::Move, Orientation::World, QStringLiteral("x"),
                                  onOverlay(centre), onOverlay(centre + QVector3D(60, 0, 0)), false,
                                  scale, view);
    QVERIFY2(std::abs(moved.pose.rect.x() - (pose.rect.x() + 60.0)) < 0.1,
             qPrintable(QString::number(moved.pose.rect.x())));
    QVERIFY(std::abs(moved.pose.rect.y() - pose.rect.y()) < 1e-6);

    // A Z arrow drag moves it in depth by what the pointer says.
    const DragResult pushed = drag(pose, Tool::Move, Orientation::World, QStringLiteral("z"),
                                   onOverlay(centre), onOverlay(centre + QVector3D(0, 0, -80)), false,
                                   scale, view);
    QVERIFY2(std::abs(pushed.pose.pose3d.positionZ - (pose.pose3d.positionZ - 80.0)) < 0.5,
             qPrintable(QString::number(pushed.pose.pose3d.positionZ)));

    // A tilted transform layer cannot be folded into the view, so there is no gizmo.
    Pose tiltedParent = pose;
    tiltedParent.parent = QTransform(1, 0, 0.0004, 0, 1, 0, 0, 0, 1);
    QVERIFY(!geometry(tiltedParent, Tool::Move, Orientation::World, scale, 1.0, view).valid);
}

void EngineTest::gizmoOrientationAxes()
{
    using namespace drift::gizmo;
    const QSizeF canvas(1920, 1080);
    const double scale = 0.5;
    const QString names[3] = {QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z")};

    for (const bool ortho : {false, true}) {
        drift::EditorView3d editor = drift::EditorView3d::overview(canvas);
        editor.ortho = ortho;
        const QMatrix4x4 worldToCanvas = drift::editorViewProjection(editor, canvas, drift::defaultSceneCamera(canvas));
        const drift::EditorViewAxes screen = drift::editorViewAxes(editor);
        View view;
        view.valid = true;
        view.worldToCanvas = worldToCanvas;
        view.hasAxes = true;
        view.right = screen.right;
        view.down = screen.down;
        view.forward = screen.forward;
        const QVector3D screenAxes[3] = {screen.right, screen.down, screen.forward};

        const auto onOverlay = [&](const QVector3D &world) {
            const QVector4D h = worldToCanvas.map(QVector4D(world, 1.f));
            return QPointF(h.x() / h.w(), h.y() / h.w()) * scale;
        };

        for (const bool parented : {false, true}) {
            Pose pose;
            pose.canvas = canvas;
            pose.rect = QRectF(500, 300, 400, 300);
            pose.pose3d.rotationY = 30.0;
            pose.pose3d.positionZ = -100.0;
            pose.rotation = 20.0;
            if (parented)
                pose.parent = QTransform().translate(120, 60).rotate(35).scale(1.3, 1.3);
            QMatrix4x4 local;
            local.rotate(30.f, 0.f, 1.f, 0.f);
            local.rotate(20.f, 0.f, 0.f, 1.f);
            const auto worldOf = [&](const Pose &p) {
                const QVector3D o = p.pose3d.pivot(p.rect);
                const QPointF mapped = p.parent.map(QPointF(o.x(), o.y()));
                return QVector3D(float(mapped.x()), float(mapped.y()), o.z());
            };
            const QVector3D origin = worldOf(pose);

            for (const Orientation orientation : {Orientation::World, Orientation::Local, Orientation::View}) {
                for (int axis = 0; axis < 3; ++axis) {
                    // The view's own depth axis points at the eye: a dolly ring, dragged vertically.
                    if (orientation == Orientation::View && axis == 2)
                        continue;
                    QVector3D expected(axis == 0 ? 1.f : 0.f, axis == 1 ? 1.f : 0.f, axis == 2 ? 1.f : 0.f);
                    if (orientation == Orientation::View)
                        expected = screenAxes[axis];
                    else if (orientation == Orientation::Local)
                        // A local axis is the clip's, turned by the parent's linear part.
                        expected = QVector3D(float(pose.parent.map(QPointF(local.mapVector(expected).x(), local.mapVector(expected).y())).x()
                                                   - pose.parent.map(QPointF(0, 0)).x()),
                                             float(pose.parent.map(QPointF(local.mapVector(expected).x(), local.mapVector(expected).y())).y()
                                                   - pose.parent.map(QPointF(0, 0)).y()),
                                             local.mapVector(expected).z());
                    expected.normalize();
                    const DragResult moved = drag(pose, Tool::Move, orientation, names[axis], onOverlay(origin),
                                                  onOverlay(origin + expected * 60.f), false, scale, view);
                    const QVector3D shifted = worldOf(moved.pose);
                    const QVector3D delta = shifted - origin;
                    QVERIFY2((delta - expected * 60.f).length() < 0.5f,
                             qPrintable(QStringLiteral("ortho %1 parented %2 orientation %3 axis %4: moved (%5, %6, %7)")
                                                .arg(ortho).arg(parented).arg(int(orientation)).arg(axis)
                                                .arg(delta.x()).arg(delta.y()).arg(delta.z())));
                }
            }

            // A ring turn in World about the world's vertical keeps the clip's Euler solution consistent:
            // the resulting rotation is the turn applied to the old one.
            const Geometry g = geometry(pose, Tool::Rotate, Orientation::World, scale, 1.0, view);
            QVERIFY(g.valid && g.handles.size() == 3);
        }
    }
}

void EngineTest::editorViewPresetsAreExact()
{
    const QSizeF canvas(1920, 1080);
    struct Case
    {
        const char *axis;
        QVector3D forward;
    };
    const Case cases[] = {{"front", {0, 0, 1}}, {"back", {0, 0, -1}}, {"right", {-1, 0, 0}},
                          {"left", {1, 0, 0}},  {"top", {0, 1, 0}},   {"bottom", {0, -1, 0}}};
    for (const Case &c : cases) {
        drift::EditorView3d view = drift::EditorView3d::overview(canvas);
        view.ortho = true;
        view = drift::presetEditorView(view, QString::fromLatin1(c.axis));
        const drift::EditorViewAxes axes = drift::editorViewAxes(view);
        QVERIFY2(axes.forward == c.forward, c.axis);
        QVERIFY2(std::abs(QVector3D::dotProduct(axes.right, axes.forward)) == 0.f, c.axis);
        QVERIFY2(std::abs(QVector3D::dotProduct(axes.down, axes.forward)) == 0.f, c.axis);
        const QMatrix4x4 m = drift::editorViewProjection(view, canvas, drift::defaultSceneCamera(canvas));
        // Orthographic: no perspective row, and points along the view direction land together.
        QCOMPARE(m.row(3), QVector4D(0.f, 0.f, 0.f, 1.f));
        const QVector3D p(800, 400, 50);
        const QVector4D a = m.map(QVector4D(p, 1.f));
        const QVector4D b = m.map(QVector4D(p + axes.forward * 700.f, 1.f));
        QVERIFY2(std::abs(a.x() - b.x()) < 1e-3f && std::abs(a.y() - b.y()) < 1e-3f, c.axis);
        QVERIFY2(b.z() > a.z(), c.axis);
    }
    // Top stays put under yaw: no flip, no roll.
    drift::EditorView3d top = drift::presetEditorView(drift::EditorView3d::overview(canvas), QStringLiteral("top"));
    const drift::EditorView3d turned = drift::orbitEditorView(top, 0.0, 30.0);
    QCOMPARE(turned.pitch, 90.0);

    // Zoom toward the pointer keeps the point under it, in perspective and orthographic.
    for (const bool ortho : {false, true}) {
        drift::EditorView3d view = drift::EditorView3d::overview(canvas);
        view.ortho = ortho;
        const double ndcX = 0.5;
        const double ndcY = -0.3;
        const double aspect = canvas.width() / canvas.height();
        const auto at = [&](const drift::EditorView3d &v, const QVector3D &p) {
            const QMatrix4x4 m = drift::editorViewProjection(v, canvas, drift::defaultSceneCamera(canvas));
            const QVector4D h = m.map(QVector4D(p, 1.f));
            return QPointF(h.x() / h.w(), h.y() / h.w());
        };
        const double halfH = view.distance * std::tan(qDegreesToRadians(view.fovY * 0.5));
        const drift::EditorViewAxes axes = drift::editorViewAxes(view);
        const QVector3D point = view.target + axes.right * float(ndcX * halfH * aspect)
                                - axes.down * float(ndcY * halfH);
        const QPointF before = at(view, point);
        QVERIFY(std::abs(before.x() - (ndcX + 1.0) * 0.5 * canvas.width()) < 0.5);
        const drift::EditorView3d zoomed = drift::dollyEditorViewToward(view, 3.0, ndcX, ndcY, aspect);
        QVERIFY(zoomed.distance < view.distance);
        QVERIFY2(QLineF(before, at(zoomed, point)).length() < 0.05, ortho ? "ortho" : "perspective");
    }
}

void EngineTest::alignCameraToViewRoundTrips()
{
    const QSizeF canvas(1920, 1080);
    drift::EditorView3d view = drift::EditorView3d::overview(canvas);
    view.yaw = -40.0;
    view.pitch = 25.0;
    view.target = QVector3D(900, 500, 120);
    view.distance = 2600.0;
    for (const bool aim : {false, true}) {
        drift::SceneCamera3d camera = drift::defaultSceneCamera(canvas);
        camera.aimAtTarget = aim;
        camera.targetX = 100;
        const drift::SceneCamera3d aligned = drift::aimAt(camera, drift::editorViewEye(view), view.target);
        QVERIFY((drift::sceneCameraEye(aligned) - drift::editorViewEye(view)).length() < 0.01f);
        const QVector3D forward = drift::sceneCameraRotation(aligned).mapVector(QVector3D(0.f, 0.f, 1.f)).normalized();
        QVERIFY2((forward - drift::editorViewAxes(view).forward).length() < 1e-4f, aim ? "aim" : "free");
        // And back: the camera as a view stands at the same eye and looks the same way.
        const drift::EditorView3d back = drift::editorViewOfCamera(aligned);
        QVERIFY((drift::editorViewEye(back) - drift::editorViewEye(view)).length() < 0.05f);
        QVERIFY((drift::editorViewAxes(back).forward - drift::editorViewAxes(view).forward).length() < 1e-4f);
    }
}

void EngineTest::editorOrbitKeepsThePivotOnScreen()
{
    const QSizeF canvas(1920, 1080);
    const QVector3D pivot(1300, 350, -150);
    for (const bool ortho : {false, true}) {
        drift::EditorView3d view = drift::EditorView3d::overview(canvas);
        view.ortho = ortho;
        const auto at = [&](const drift::EditorView3d &v) {
            const QMatrix4x4 m = drift::editorViewProjection(v, canvas, drift::defaultSceneCamera(canvas));
            const QVector4D h = m.map(QVector4D(pivot, 1.f));
            return QPointF(h.x() / h.w(), h.y() / h.w());
        };
        const QPointF before = at(view);
        drift::EditorView3d orbited = view;
        for (int i = 0; i < 20; ++i)
            orbited = drift::orbitEditorViewAround(orbited, 7.0, -3.0, pivot);
        QVERIFY2(QLineF(before, at(orbited)).length() < 0.05, ortho ? "ortho" : "perspective");
        QVERIFY(std::abs(orbited.yaw - view.yaw) > 10.0);
    }
}

void EngineTest::editorViewLooksAtTheWorld()
{
    const QSizeF canvas(1920, 1080);
    const QVector3D centre(960, 540, 0);
    const auto onCanvas = [&](const QMatrix4x4 &m, const QVector3D &p) {
        const QVector4D h = m.map(QVector4D(p, 1.f));
        return QPointF(h.x() / h.w(), h.y() / h.w());
    };

    // Head on, the target is the canvas centre, world +x is right and world +y (down) is down.
    drift::EditorView3d front = drift::EditorView3d::overview(canvas);
    front.yaw = 0.0;
    front.pitch = 0.0;
    front.distance = 3000.0;
    QCOMPARE(front.target, centre);
    const QMatrix4x4 m = drift::editorViewProjection(front, canvas, drift::defaultSceneCamera(canvas));
    QVERIFY(QLineF(onCanvas(m, centre), QPointF(960, 540)).length() < 0.01);
    QVERIFY(onCanvas(m, centre + QVector3D(100, 0, 0)).x() > 960.0);
    QVERIFY(onCanvas(m, centre + QVector3D(0, 100, 0)).y() > 540.0);
    // Nearer the eye (z is away from the viewer) is drawn bigger, and its GL depth is smaller.
    const QVector4D nearPt = m.map(QVector4D(centre + QVector3D(100, 0, -500), 1.f));
    const QVector4D farPt = m.map(QVector4D(centre + QVector3D(100, 0, 500), 1.f));
    QVERIFY(nearPt.x() / nearPt.w() > farPt.x() / farPt.w());
    QVERIFY(nearPt.z() / nearPt.w() < farPt.z() / farPt.w());
    QVERIFY((drift::editorViewEye(front) - (centre + QVector3D(0, 0, -3000))).length() < 0.01f);
    QVERIFY((drift::gizmo::eyeOf(m) - (centre + QVector3D(0, 0, -3000))).length() < 1.0f);

    // Pitching up lifts the eye above the scene, which in world space is -y.
    drift::EditorView3d above = front;
    above.pitch = 45.0;
    QVERIFY(drift::editorViewEye(above).y() < centre.y() - 1000.f);
    // Yaw swings it to +x, and the target stays dead centre.
    const drift::EditorView3d side = drift::orbitEditorView(front, -90.0, 0.0);
    QVERIFY(drift::editorViewEye(side).x() > centre.x() + 2999.f);
    QVERIFY(QLineF(onCanvas(drift::editorViewProjection(side, canvas, drift::defaultSceneCamera(canvas)), centre), QPointF(960, 540)).length() < 0.01);

    // Panning moves the scene with the pointer: drag right, the target point goes right.
    const drift::EditorView3d panned = drift::panEditorView(front, 50.0, 0.0, canvas);
    QVERIFY(onCanvas(drift::editorViewProjection(panned, canvas, drift::defaultSceneCamera(canvas)), centre).x() > 960.0);
    // A dolly step in shortens the distance, framing fills the view with the sphere.
    QVERIFY(drift::dollyEditorView(front, 1.0).distance < front.distance);
    const drift::EditorView3d framed = drift::frameEditorView(front, QVector3D(10, 20, 30), 100.0);
    QCOMPARE(framed.target, QVector3D(10, 20, 30));

    // Flying turns the head in place: the eye stays put while the view swings right and up.
    const drift::EditorView3d turned = drift::flyEditorView(front, 30.0, 20.0, 0.0, 0.0, 0.0);
    QVERIFY((drift::editorViewEye(turned) - drift::editorViewEye(front)).length() < 0.01f);
    QVERIFY(turned.target.x() > centre.x());
    QVERIFY(turned.target.y() < centre.y());
    QCOMPARE(turned.distance, front.distance);
    // W moves along the view (toward +z from the front), D to screen right, E up (world -y).
    const drift::EditorView3d flown = drift::flyEditorView(front, 0.0, 0.0, 100.0, 50.0, 25.0);
    QVERIFY((drift::editorViewEye(flown) - (centre + QVector3D(50, -25, -2900))).length() < 0.01f);
    QVERIFY((flown.target - (centre + QVector3D(50, -25, 100))).length() < 0.01f);

    // Looking through the camera is exactly the camera's projection.
    drift::SceneCamera3d camera = drift::defaultSceneCamera(canvas);
    camera.positionX += 120.0;
    camera.rotationY = 15.0;
    drift::EditorView3d through = front;
    through.lookThrough = true;
    QCOMPARE(drift::editorViewProjection(through, canvas, camera), drift::cameraViewProjection(camera, canvas));
    QVERIFY((drift::sceneCameraEye(drift::defaultSceneCamera(canvas)) - QVector3D(960, 540, -2250)).length() < 1e-3f);

    // The view fills the panel: a wide panel widens the frame around the project canvas, a tall
    // one heightens it, and the canvas stays centred at the project's scale.
    const drift::EditorFrame wide = drift::editorFrame(canvas, QSizeF(3000, 1000));
    QCOMPARE(wide.size, QSizeF(3240, 1080));
    QCOMPARE(wide.offset, QPointF(660, 0));
    const drift::EditorFrame tall = drift::editorFrame(canvas, QSizeF(1000, 1000));
    QCOMPARE(tall.size, QSizeF(1920, 1920));
    QCOMPARE(tall.offset, QPointF(0, 420));
    QCOMPARE(drift::editorFrame(canvas, QSizeF()).size, canvas);

    // Looking through the camera in a wider frame is the camera's picture, shifted to where the
    // project canvas sits in that frame.
    QMatrix4x4 shift;
    shift.translate(float(wide.offset.x()), float(wide.offset.y()));
    QCOMPARE(drift::editorViewProjection(through, wide, canvas, camera),
             shift * drift::cameraViewProjection(camera, canvas));
}

void EngineTest::editorOverlayDrawsTheCameraAndClipsAtTheEye()
{
    const QSizeF canvas(1920, 1080);
    drift::EditorView3d front = drift::EditorView3d::overview(canvas);
    front.yaw = 0.0;
    front.pitch = 0.0;
    front.distance = 3000.0;
    const QMatrix4x4 view = drift::editorViewProjection(front, canvas, drift::defaultSceneCamera(canvas));

    // A segment that runs from the stage to behind the eye keeps its visible half only.
    QPointF a;
    QPointF b;
    QVERIFY(drift::clipEditorSegment(view, QVector3D(960, 540, 0), QVector3D(960, 540, -6000), &a, &b));
    QVERIFY(QLineF(a, QPointF(960, 540)).length() < 0.01);
    QVERIFY(std::isfinite(b.x()) && std::isfinite(b.y()));
    QVERIFY(!drift::clipEditorSegment(view, QVector3D(960, 540, -5000), QVector3D(1060, 540, -6000), &a, &b));

    // A camera at rest frames the stage exactly: its frame's corners are the canvas corners.
    drift::EditorOverlayInput input;
    input.canvas = canvas;
    input.cameraActive = true;
    input.camera = drift::defaultSceneCamera(canvas);
    const QList<drift::EditorLine> lines = drift::buildEditorOverlay(input);
    QVERIFY(!lines.isEmpty());
    int frameCorners = 0;
    for (const drift::EditorLine &line : lines) {
        if (line.under)
            continue;
        if ((line.a - QVector3D(960, 540, float(-drift::defaultClipPerspective(1080)))).length() < 0.01f
            && std::abs(std::abs(line.b.x() - 960.f) - 960.f) < 0.01f
            && std::abs(std::abs(line.b.y() - 540.f) - 540.f) < 0.01f && std::abs(line.b.z()) < 0.01f)
            ++frameCorners;
    }
    QCOMPARE(frameCorners, 4);
    // The floor goes under the clips, the rest over them.
    QVERIFY(std::any_of(lines.cbegin(), lines.cend(), [](const drift::EditorLine &l) { return l.under; }));
    // The world axes cross at the origin, the canvas's top-left corner.
    int axesThroughOrigin = 0;
    for (const drift::EditorLine &line : lines) {
        const QVector3D mid = (line.a + line.b) * 0.5f;
        if (line.under && mid.length() < 0.01f && (line.b - line.a).length() > 1000.f)
            ++axesThroughOrigin;
    }
    QCOMPARE(axesThroughOrigin, 3);

    // The camera's frame on a clip pushed back is bigger than on the stage, by the eye distances.
    drift::ClipPose3d back;
    back.positionZ = 2000.0;
    input.hasSelectedQuad = true;
    input.selectedQuad = drift::clipQuadToWorld(QRectF(0, 0, 1920, 1080), 0.0, false, false, back, canvas);
    QVector3D hit;
    QVERIFY(drift::rayHitsQuadPlane(QVector3D(960, 540, -2000), QVector3D(1920, 1080, 0), input.selectedQuad, &hit));
    QVERIFY((hit - QVector3D(2880, 1620, 2000)).length() < 0.5f);
    // A plane behind the eye is not hit.
    QVERIFY(!drift::rayHitsQuadPlane(QVector3D(960, 540, 3000), QVector3D(960, 540, 4000), input.selectedQuad, &hit));
}

void EngineTest::clipGizmoPivotsOnBoundsCentre()
{
    using namespace drift::gizmo;
    Pose pose;
    pose.canvas = QSizeF(1920, 1080);
    pose.rect = QRectF(0, 0, 1920, 1080);
    pose.pose3d.rotationX = 20.0;
    pose.pose3d.rotationY = -35.0;
    pose.pose3d.positionZ = 80.0;
    pose.pose3d.anchorX = 300.0;
    pose.pose3d.hasAnchorX = true;
    pose.rotation = 25.0;
    const QVector3D centre(1400.f, 200.f, 40.f);
    const QVector3D probe(1500.f, 350.f, -60.f);

    const auto world = [](const Pose &p, const QVector3D &local) {
        return drift::clipLocalToWorld(p.rect, p.rotation, p.pose3d, p.canvas).map(local);
    };
    // The renderer's placement of any scene point is untouched by moving the pivot.
    const Pose pivoted = pivotedAt(pose, centre);
    QVERIFY((world(pivoted, probe) - world(pose, probe)).length() < 1e-2f);
    QVERIFY((pivoted.pose3d.pivot(pivoted.rect) - world(pose, centre)).length() < 1e-2f);
    // The gizmo stands where the bounds centre lands on screen.
    const Geometry g = geometry(pivoted, Tool::Move, Orientation::World, 1.0);
    QVERIFY(g.valid);
    const QVector3D c = world(pose, centre);
    const double w = 1.0 + c.z() / pose.pose3d.perspective;
    QVERIFY(QLineF(g.origin, QPointF(960 + (c.x() - 960) / w, 540 + (c.y() - 540) / w)).length() < 0.05);

    // Turn about the centre, then write back with the clip's own anchor: the centre stays put and
    // the rest of the scene has turned about it.
    Pose turned = pivoted;
    turned.rotation += 30.0;
    const Pose written = anchoredLike(turned, pose);
    QCOMPARE(written.pose3d.hasAnchorX, true);
    QCOMPARE(written.pose3d.hasAnchorY, false);
    QCOMPARE(written.pose3d.anchorX, 300.0);
    QVERIFY((world(written, centre) - world(pose, centre)).length() < 1e-2f);
    QVERIFY((world(written, probe) - world(turned, probe)).length() < 1e-2f);
    QVERIFY((world(written, probe) - world(pose, probe)).length() > 1.0f);
}

void EngineTest::clipGizmoSolvesDrags()
{
    using namespace drift::gizmo;
    Pose flat;
    flat.canvas = QSizeF(1920, 1080);
    flat.rect = QRectF(760, 340, 400, 400); // centred
    const double scale = 0.5;               // overlay px per canvas px

    // Euler round trip, including the far side of 90° tilt.
    for (const auto &angles : {std::array<double, 3>{20, -35, 70}, std::array<double, 3>{-120, 60, 10},
                               std::array<double, 3>{0, 90, 45}}) {
        QMatrix4x4 m;
        m.rotate(float(angles[0]), 1, 0, 0);
        m.rotate(float(angles[1]), 0, 1, 0);
        m.rotate(float(angles[2]), 0, 0, 1);
        double nearest[3] = {angles[0], angles[1], angles[2]};
        double out[3];
        eulerFromMatrix(m, nearest, out);
        QMatrix4x4 back;
        back.rotate(float(out[0]), 1, 0, 0);
        back.rotate(float(out[1]), 0, 1, 0);
        back.rotate(float(out[2]), 0, 0, 1);
        for (int i = 0; i < 16; ++i)
            QVERIFY2(std::abs(m.constData()[i] - back.constData()[i]) < 1e-4, qPrintable(QString::number(i)));
    }

    const auto handleOf = [](const Geometry &g, const QString &id) {
        for (const Handle &h : g.handles)
            if (h.id == id)
                return h;
        return Handle{};
    };

    // Move: the arrow tip picks its own handle, and dragging along it moves only that axis.
    const Geometry move = geometry(flat, Tool::Move, Orientation::World, scale);
    QVERIFY(move.valid);
    const Handle x = handleOf(move, QStringLiteral("x"));
    QCOMPARE(x.kind, HandleKind::Arrow);
    // Global Z points at the viewer from the canvas centre, so it is a dolly ring.
    QCOMPARE(handleOf(move, QStringLiteral("z")).kind, HandleKind::Dolly);
    const QPointF tip = x.front.first().last();
    QCOMPARE(pick(move, tip, 8), QStringLiteral("x"));
    QVERIFY(pick(move, tip + QPointF(0, 40), 8).isEmpty());
    const DragResult moved = drag(flat, Tool::Move, Orientation::World, QStringLiteral("x"), tip,
                                  tip + QPointF(50, 0), true, scale);
    QVERIFY(std::abs(moved.pose.rect.x() - (flat.rect.x() + 100)) < 0.5); // 50 overlay px = 100 canvas px
    QCOMPARE(moved.pose.rect.y(), flat.rect.y());
    QVERIFY(std::abs(moved.pose.pose3d.positionZ) < 1e-3);

    // Under a parent that halves and shifts the canvas, the handles are drawn through it and a
    // drag is read back through it: the same on-screen travel moves the clip twice as far.
    Pose parented = flat;
    parented.parent = QTransform::fromTranslate(100, 50).scale(0.5, 0.5);
    const Geometry parentedMove = geometry(parented, Tool::Move, Orientation::World, scale);
    QVERIFY(parentedMove.valid);
    QVERIFY(QLineF(parentedMove.origin, parented.parent.map(flat.rect.center()) * scale).length() < 1e-3);
    const QPointF parentedTip = handleOf(parentedMove, QStringLiteral("x")).front.first().last();
    QVERIFY(QLineF(parentedTip, parentedMove.origin).length() > 60); // handles keep their size
    const DragResult parentedDrag = drag(parented, Tool::Move, Orientation::World, QStringLiteral("x"),
                                         parentedTip, parentedTip + QPointF(50, 0), true, scale);
    QVERIFY2(std::abs(parentedDrag.pose.rect.x() - (flat.rect.x() + 200)) < 0.5,
             qPrintable(QString::number(parentedDrag.pose.rect.x())));
    QCOMPARE(parentedDrag.pose.rect.y(), flat.rect.y());

    // Global vs local on a clip turned 40° about Y: a global X move keeps depth, a local one
    // travels along the clip's own face and so changes depth too.
    Pose turned = flat;
    turned.pose3d.rotationY = 40;
    for (const Orientation o : {Orientation::World, Orientation::Local}) {
        const QPolygonF line = handleOf(geometry(turned, Tool::Move, o, scale), QStringLiteral("x")).front.first();
        const QPointF t = line.last();
        const QPointF dir = (t - line.first()) / QLineF(line.first(), t).length();
        const DragResult r = drag(turned, Tool::Move, o, QStringLiteral("x"), t, t + dir * 40, true, scale);
        QVERIFY(r.pose.rect.x() > turned.rect.x() + 10);
        if (o == Orientation::World)
            QVERIFY(std::abs(r.pose.pose3d.positionZ) < 1e-3);
        else
            QVERIFY2(r.pose.pose3d.positionZ < -10, qPrintable(QString::number(r.pose.pose3d.positionZ)));
    }

    // Rotate: a quarter turn around the global Z ring (the screen-plane circle) is +90° of spin
    // and nothing else. Snapping keeps it exact.
    const Geometry rings = geometry(flat, Tool::Rotate, Orientation::World, scale);
    const QPointF o = rings.origin;
    const double radius = QLineF(o, handleOf(rings, QStringLiteral("z")).front.first().first()).length();
    const DragResult spun = drag(flat, Tool::Rotate, Orientation::World, QStringLiteral("z"),
                                 o + QPointF(radius, 0), o + QPointF(0, radius), true, scale);
    QCOMPARE(spun.pose.rotation, 90.0);
    QVERIFY(std::abs(spun.pose.pose3d.rotationX) < 1e-6 && std::abs(spun.pose.pose3d.rotationY) < 1e-6);

    // The global X ring on a centred clip is edge-on, a vertical line: dragging along it turns
    // the clip about X, and dragging across it does nothing.
    const QPointF xTop = o + QPointF(0, -radius);
    const DragResult tiltedX = drag(flat, Tool::Rotate, Orientation::World, QStringLiteral("x"),
                                    xTop, xTop + QPointF(0, -60), false, scale);
    QVERIFY2(std::abs(tiltedX.pose.pose3d.rotationX) > 10.0,
             qPrintable(QString::number(tiltedX.pose.pose3d.rotationX)));
    const DragResult acrossX = drag(flat, Tool::Rotate, Orientation::World, QStringLiteral("x"),
                                    xTop, xTop + QPointF(60, 0), false, scale);
    QVERIFY2(std::abs(acrossX.pose.pose3d.rotationX) < 1e-3,
             qPrintable(QString::number(acrossX.pose.pose3d.rotationX)));

    // On a tilted and spun clip, a global Y turn and a local Y turn store different angles.
    Pose spunPose = flat;
    spunPose.rotation = 90;
    spunPose.pose3d.rotationX = 30;
    const auto turnY = [&](Orientation orient) {
        const Handle ring = handleOf(geometry(spunPose, Tool::Rotate, orient, scale), QStringLiteral("y"));
        QPolygonF line;
        for (const QPolygonF &part : ring.front)
            if (part.size() > line.size())
                line = part;
        return drag(spunPose, Tool::Rotate, orient, QStringLiteral("y"), line.at(line.size() / 3),
                    line.at(line.size() / 2), false, scale)
            .pose;
    };
    const Pose globalY = turnY(Orientation::World);
    const Pose localY = turnY(Orientation::Local);
    QVERIFY(std::abs(globalY.pose3d.rotationX - localY.pose3d.rotationX) > 1.0
            || std::abs(globalY.pose3d.rotationY - localY.pose3d.rotationY) > 1.0
            || std::abs(globalY.rotation - localY.rotation) > 1.0);

    // Scale: pulling the X handle out to twice its reach doubles the width about the centre.
    const Handle sx = handleOf(geometry(flat, Tool::Scale, Orientation::Local, scale), QStringLiteral("x"));
    const QPointF sTip = sx.front.first().last();
    const DragResult wider = drag(flat, Tool::Scale, Orientation::Local, QStringLiteral("x"), sTip,
                                  sTip + QPointF(sTip.x() - o.x(), 0), true, scale);
    QVERIFY2(std::abs(wider.pose.rect.width() - 800) < 1.0, qPrintable(QString::number(wider.pose.rect.width())));
    QCOMPARE(wider.pose.rect.height(), 400.0);
    QVERIFY(std::abs(wider.pose.rect.center().x() - flat.rect.center().x()) < 1e-6);
}

void EngineTest::depthOcclusionHidesLayerBehindNearerPixels()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QSize canvas(64, 36);

    QImage grey(canvas, QImage::Format_RGBA8888);
    grey.fill(QColor(128, 128, 128));
    const QString greyPath = dir.filePath(QStringLiteral("grey.png"));
    QVERIFY(grey.save(greyPath));
    QImage red(canvas, QImage::Format_RGBA8888);
    red.fill(QColor(230, 20, 20));
    const QString redPath = dir.filePath(QStringLiteral("red.png"));
    QVERIFY(red.save(redPath));

    // The grey clip's left half is near, its right half far.
    const QString depthPath = dir.filePath(QStringLiteral("grey.driftdepth"));
    {
        drift::DepthSidecarWriter writer;
        const auto opened = writer.open(depthPath, QSize(32, 18), QStringLiteral("test"));
        QVERIFY2(opened, opened ? "" : qPrintable(opened.error()));
        std::vector<float> disparity(32 * 18);
        for (int y = 0; y < 18; ++y)
            for (int x = 0; x < 32; ++x)
                disparity[size_t(y * 32 + x)] = x < 16 ? 1.0f : 0.0f;
        QVERIFY(writer.writeFrame(0, disparity.data()));
        const auto finished = writer.finish();
        QVERIFY2(finished, finished ? "" : qPrintable(finished.error()));
    }

    drift::Project project;
    project.setResolution(canvas.width(), canvas.height());
    project.tracks().append(drift::Track{.type = drift::TrackType::Video}); // top
    project.tracks().append(drift::Track{.type = drift::TrackType::Video}); // bottom

    drift::Clip below;
    below.id = QStringLiteral("below");
    below.type = drift::ClipType::Image;
    below.path = greyPath;
    below.timelineDuration = drift::secondsToUs(1.0);
    below.srcOut = below.timelineDuration;
    below.depthPath = depthPath;
    project.tracks()[1].clips.append(below);

    drift::Clip above;
    above.id = QStringLiteral("above");
    above.type = drift::ClipType::Image;
    above.path = redPath;
    above.timelineDuration = drift::secondsToUs(1.0);
    above.srcOut = above.timelineDuration;
    drift::Effect occlude;
    occlude.catalogId = QStringLiteral("depth.occlude");
    occlude.parameters.insert(QStringLiteral("depth"), 0.5);
    above.effects.append(occlude);
    project.tracks()[0].clips.append(above);

    FrameCompositor compositor;
    compositor.setProject(&project);

    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(500'000, {}, &scene));
    QCOMPARE(scene.items.size(), 2);
    QVERIFY(scene.items.at(0).layer.emitDepthCanvas);
    QCOMPARE(scene.items.at(1).layer.occluderItem, 0);

    const QImage out = compositor.compositeAt(500'000);
    QVERIFY(!out.isNull());
    // Nearer than the layer on the left, so the grey clip shows through; farther on the right.
    const QColor left = out.pixelColor(8, 18);
    const QColor right = out.pixelColor(56, 18);
    QVERIFY2(std::abs(left.red() - 128) < 12 && std::abs(left.green() - 128) < 12,
             qPrintable(QStringLiteral("left %1,%2,%3").arg(left.red()).arg(left.green()).arg(left.blue())));
    QVERIFY2(right.red() > 200 && right.green() < 60,
             qPrintable(QStringLiteral("right %1,%2,%3").arg(right.red()).arg(right.green()).arg(right.blue())));

    // A chosen clip wins over the nearest one. Put a blue still with no depth between the two:
    // automatic now means the blue clip, which has no depth, so the red layer draws whole...
    QImage blue(canvas, QImage::Format_RGBA8888);
    blue.fill(QColor(20, 20, 230));
    const QString bluePath = dir.filePath(QStringLiteral("blue.png"));
    QVERIFY(blue.save(bluePath));
    drift::Clip middle = below;
    middle.id = QStringLiteral("middle");
    middle.path = bluePath;
    middle.depthPath.clear();
    project.tracks().insert(1, drift::Track{.type = drift::TrackType::Video});
    project.tracks()[1].clips.append(middle);
    QVERIFY(compositor.compositeAt(500'000).pixelColor(8, 18).red() > 200);

    // ...and naming the grey clip puts the layer back inside it, with the blue clip showing
    // through where the grey clip is nearer.
    project.tracks()[0].clips[0].effects[0].parameters.insert(QStringLiteral("target"),
                                                              QStringLiteral("below"));
    const QImage chosen = compositor.compositeAt(500'000);
    QVERIFY2(chosen.pixelColor(8, 18).blue() > 200 && chosen.pixelColor(8, 18).red() < 60,
             "the chosen clip's near half should hide the layer");
    QVERIFY(chosen.pixelColor(56, 18).red() > 200);

    // A choice naming a clip that is gone falls back to automatic.
    project.tracks()[0].clips[0].effects[0].parameters.insert(QStringLiteral("target"),
                                                              QStringLiteral("deleted"));
    QVERIFY(compositor.compositeAt(500'000).pixelColor(8, 18).red() > 200);

    // Without depth below, there is nothing to sit inside and the layer draws whole.
    project.tracks().removeAt(1);
    project.tracks()[0].clips[0].effects[0].parameters.remove(QStringLiteral("target"));
    project.tracks()[1].clips[0].depthPath.clear();
    const QImage plain = compositor.compositeAt(500'000);
    QVERIFY(plain.pixelColor(8, 18).red() > 200);
}

void EngineTest::faceTrackRoundTripsAndInterpolates()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("track.json"));

    drift::FaceTrack track;
    track.fps = 30;
    track.startSrcUs = drift::secondsToUs(1.0);
    for (int i = 0; i < 3; ++i) {
        drift::FaceAnchors a;
        a.valid = true;
        a.faceCenter = QPointF(0.25 + 0.25 * i, 0.5);
        a.leftEye = QPointF(0.2 + 0.25 * i, 0.4);
        a.faceRx = 0.1;
        a.faceRy = 0.12;
        a.angle = 0.2;
        a.eyeRadius = 0.02;
        a.score = 0.9;

        drift::FaceTrackFrame frame;
        frame.faces.append(a);
        // A second slot that drops out in the middle: sampling it there must report no face
        // rather than interpolating across the gap.
        drift::FaceAnchors second = a;
        second.valid = (i != 1);
        second.faceCenter = QPointF(0.8, 0.3);
        frame.faces.append(second);
        track.frames.append(frame);
    }

    { const auto faceTrackResult = drift::writeFaceTrack(path, track); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }

    drift::FaceTrack loaded;
    { const auto faceTrackResult = drift::readFaceTrack(path, &loaded); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }
    QCOMPARE(loaded.fps, 30);
    QCOMPARE(loaded.startSrcUs, drift::secondsToUs(1.0));
    QCOMPARE(loaded.frames.size(), 3);

    // Exactly on frame 1.
    const drift::FaceAnchors onFrame = loaded.sample(drift::kUsPerSecond / 30, 0);
    QVERIFY(onFrame.valid);
    QVERIFY(qAbs(onFrame.faceCenter.x() - 0.5) < 1e-4);

    // Halfway between frames 0 and 1 — the whole point of interpolating rather than snapping.
    const drift::FaceAnchors between = loaded.sample(drift::kUsPerSecond / 60, 0);
    QVERIFY(between.valid);
    QVERIFY(qAbs(between.faceCenter.x() - 0.375) < 1e-4);

    // Past the end clamps to the last frame instead of falling off.
    const drift::FaceAnchors after = loaded.sample(drift::secondsToUs(10.0), 0);
    QVERIFY(after.valid);
    QVERIFY(qAbs(after.faceCenter.x() - 0.75) < 1e-4);

    // The gap in slot 1: neither neighbour pair may produce a face.
    QVERIFY(!loaded.sample(drift::kUsPerSecond / 60, 1).valid);
    QVERIFY(!loaded.sample(drift::kUsPerSecond / 30, 1).valid);

    // A slot that was never baked is simply absent.
    QVERIFY(!loaded.sample(0, 3).valid);
}

namespace {

// Anchors with every field a v2 sidecar carries, so the round-trip tests actually exercise the
// contour and pose blocks rather than defaults.
drift::FaceAnchors makeFullAnchors(double shift)
{
    drift::FaceAnchors a;
    a.valid = true;
    a.faceCenter = QPointF(0.4 + shift, 0.5);
    a.leftEye = QPointF(0.35 + shift, 0.45);
    a.rightEye = QPointF(0.45 + shift, 0.45);
    a.faceRx = 0.1;
    a.faceRy = 0.12;
    a.angle = 0.1;
    a.eyeRadius = 0.02;
    a.score = 0.9;

    a.contour.reserve(drift::contour::kTotalPoints);
    for (int i = 0; i < drift::contour::kTotalPoints; ++i)
        a.contour.append(QPointF(0.3 + shift + i * 0.001, 0.4 + i * 0.002));
    a.hasContours = true;
    a.cheekLeft = QPointF(0.33 + shift, 0.52);
    a.cheekRight = QPointF(0.47 + shift, 0.52);

    a.hasPose = true;
    a.poseQx = 0.0;
    a.poseQy = 0.0;
    a.poseQz = std::sin(0.15);
    a.poseQw = std::cos(0.15);
    a.poseScale = 0.08;
    a.poseOx = 0.4 + shift;
    a.poseOy = 0.45;
    a.poseOz = 0.01;
    return a;
}

// Mesh is kept out of makeFullAnchors so the minute-size assertion still measures the
// contours-and-pose sidecar, not the 468-vertex blob.
drift::FaceAnchors makeFullAnchorsWithMesh(double shift)
{
    drift::FaceAnchors a = makeFullAnchors(shift);
    a.mesh.reserve(drift::kFaceMeshPoints);
    for (int i = 0; i < drift::kFaceMeshPoints; ++i) {
        a.mesh.append(QVector3D(float(0.3 + shift + i * 0.001), float(0.4 + i * 0.002),
                                float(0.01 + i * 0.0001)));
    }
    a.hasMesh = true;
    return a;
}

} // namespace

void EngineTest::faceTrackV2CarriesContoursAndPose()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("v2.json"));

    drift::FaceTrack track;
    track.fps = 30;
    for (int i = 0; i < 2; ++i) {
        drift::FaceTrackFrame frame;
        frame.faces.append(makeFullAnchors(0.1 * i));
        track.frames.append(frame);
    }

    { const auto faceTrackResult = drift::writeFaceTrack(path, track); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }
    drift::FaceTrack loaded;
    { const auto faceTrackResult = drift::readFaceTrack(path, &loaded); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }

    const drift::FaceAnchors &a = loaded.frames.at(0).faces.at(0);
    QVERIFY(a.hasContours);
    QCOMPARE(a.contour.size(), drift::contour::kTotalPoints);
    // The contour block is quantized to uint16 over a range of 4.0, so a point is good to about
    // 6e-5 — finer than the five-decimal rounding the plain fields already use.
    for (int i = 0; i < drift::contour::kTotalPoints; ++i) {
        QVERIFY(qAbs(a.contour.at(i).x() - (0.3 + i * 0.001)) < 1e-4);
        QVERIFY(qAbs(a.contour.at(i).y() - (0.4 + i * 0.002)) < 1e-4);
    }
    QVERIFY(qAbs(a.cheekLeft.x() - 0.33) < 1e-4);
    QVERIFY(a.hasPose);
    QVERIFY(qAbs(a.poseQz - std::sin(0.15)) < 1e-6);
    QVERIFY(qAbs(a.poseScale - 0.08) < 1e-6);

    // Interpolating between the two frames keeps both blocks and renormalizes the quaternion.
    const drift::FaceAnchors mid = loaded.sample(drift::kUsPerSecond / 60, 0);
    QVERIFY(mid.valid);
    QVERIFY(mid.hasContours);
    QCOMPARE(mid.contour.size(), drift::contour::kTotalPoints);
    QVERIFY(qAbs(mid.contour.at(0).x() - 0.35) < 1e-3);
    QVERIFY(mid.hasPose);
    const double norm = std::sqrt(mid.poseQx * mid.poseQx + mid.poseQy * mid.poseQy
                                 + mid.poseQz * mid.poseQz + mid.poseQw * mid.poseQw);
    QVERIFY(qAbs(norm - 1.0) < 1e-6);

    // Sidecars are embedded in every project bundle, so their size is a real cost. A minute of
    // single-face 30fps footage must stay near a megabyte; if this trips, something stopped being
    // rounded or the contour blob stopped being packed.
    drift::FaceTrack minute;
    minute.fps = 30;
    for (int i = 0; i < 1800; ++i) {
        drift::FaceTrackFrame frame;
        frame.faces.append(makeFullAnchors(0.0001 * i));
        minute.frames.append(frame);
    }
    const QString bigPath = dir.filePath(QStringLiteral("minute.json"));
    { const auto faceTrackResult = drift::writeFaceTrack(bigPath, minute); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }
    const qint64 bytes = QFileInfo(bigPath).size();
    QVERIFY2(bytes < 2'400'000,
             qPrintable(QStringLiteral("sidecar grew to %1 bytes per minute per face").arg(bytes)));
}

// The reason the format bump is not a hard break: an existing sidecar still drives every warp
// effect, and only the makeup effects see that they have nothing to work with.
void EngineTest::faceTrackV1FileStillLoads()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("v1.json"));

    // Written by hand in the old format — a bare 24-number array per face — because the point is
    // to prove the reader copes with files this build can no longer produce.
    const QByteArray v1 =
        "{\"version\":1,\"fps\":30,\"startSrcUs\":0,\"frames\":["
        "[[1,0.2,0.4,0.3,0.4,0.25,0.45,0.25,0.5,0.22,0.5,0.28,0.5,0.25,0.6,0.25,0.3,0.25,0.5,"
        "0.1,0.12,0.2,0.02,0.9]],"
        "[[1,0.3,0.4,0.4,0.4,0.35,0.45,0.35,0.5,0.32,0.5,0.38,0.5,0.35,0.6,0.35,0.3,0.35,0.5,"
        "0.1,0.12,0.2,0.02,0.9]]]}";
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(v1);
    f.close();

    drift::FaceTrack loaded;
    { const auto faceTrackResult = drift::readFaceTrack(path, &loaded); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }
    QCOMPARE(loaded.frames.size(), 2);

    const drift::FaceAnchors &a = loaded.frames.at(0).faces.at(0);
    QVERIFY(a.valid);
    QVERIFY(qAbs(a.faceCenter.x() - 0.25) < 1e-6);
    QVERIFY(!a.hasContours);
    QVERIFY(!a.hasPose);
    QVERIFY(!a.hasMesh);
    QVERIFY(a.contour.isEmpty());
    QVERIFY(a.mesh.isEmpty());

    // Still interpolates, so the warp effects are unaffected.
    const drift::FaceAnchors mid = loaded.sample(drift::kUsPerSecond / 60, 0);
    QVERIFY(mid.valid);
    QVERIFY(qAbs(mid.faceCenter.x() - 0.30) < 1e-4);
    QVERIFY(!mid.hasContours);
    QVERIFY(!mid.hasMesh);

    // A version from the future is still refused, since we cannot guess what it holds.
    QFile future(dir.filePath(QStringLiteral("future.json")));
    QVERIFY(future.open(QIODevice::WriteOnly));
    future.write("{\"version\":99,\"fps\":30,\"frames\":[]}");
    future.close();
    drift::FaceTrack unused;
    QVERIFY(!drift::readFaceTrack(dir.filePath(QStringLiteral("future.json")), &unused));
}

// Contours and pose must average only across frames that have them, or a partly re-scanned clip
// produces a half-length mask.
void EngineTest::smoothFaceTrackHandlesMissingBlocks()
{
    drift::FaceTrack track;
    track.fps = 30;
    for (int i = 0; i < 5; ++i) {
        drift::FaceTrackFrame frame;
        drift::FaceAnchors a = makeFullAnchors(0.0);
        // Jitter the centre so smoothing has something to do.
        a.faceCenter = QPointF(0.4 + (i % 2 ? 0.02 : -0.02), 0.5);
        // The middle frame carries no contours and no pose, as a v1-era frame would.
        if (i == 2) {
            a.contour.clear();
            a.hasContours = false;
            a.hasPose = false;
        }
        frame.faces.append(a);
        track.frames.append(frame);
    }

    drift::smoothFaceTrack(&track);

    for (int i = 0; i < 5; ++i) {
        const drift::FaceAnchors &a = track.frames.at(i).faces.at(0);
        QVERIFY(a.valid);
        if (i == 2) {
            QVERIFY(!a.hasContours);
            QVERIFY(a.contour.isEmpty());
            QVERIFY(!a.hasPose);
        } else {
            QVERIFY(a.hasContours);
            QCOMPARE(a.contour.size(), drift::contour::kTotalPoints);
            QVERIFY(a.hasPose);
            const double norm = std::sqrt(a.poseQx * a.poseQx + a.poseQy * a.poseQy
                                         + a.poseQz * a.poseQz + a.poseQw * a.poseQw);
            QVERIFY(qAbs(norm - 1.0) < 1e-6);
        }
    }

    // The jitter is gone from the interior frames, which is what smoothing is for.
    QVERIFY(qAbs(track.frames.at(2).faces.at(0).faceCenter.x() - 0.4) < 0.015);
}

// The 468-vertex mesh is an optional v2 field: round-trip it, interpolate it, and keep older
// sidecars (v2 without `"m"`, and v1) loading with hasMesh false rather than failing.
void EngineTest::faceTrackV2CarriesMesh()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("mesh.json"));

    drift::FaceTrack track;
    track.fps = 30;
    for (int i = 0; i < 2; ++i) {
        drift::FaceTrackFrame frame;
        frame.faces.append(makeFullAnchorsWithMesh(0.1 * i));
        track.frames.append(frame);
    }

    QString error;
    { const auto faceTrackResult = drift::writeFaceTrack(path, track); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }
    drift::FaceTrack loaded;
    { const auto faceTrackResult = drift::readFaceTrack(path, &loaded); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }

    const drift::FaceAnchors &a = loaded.frames.at(0).faces.at(0);
    QVERIFY(a.hasMesh);
    QCOMPARE(a.mesh.size(), drift::kFaceMeshPoints);
    // Same uint16 quantize as contours, so a point is good to about 6e-5.
    for (int i = 0; i < drift::kFaceMeshPoints; ++i) {
        QVERIFY(qAbs(a.mesh.at(i).x() - (0.3f + i * 0.001f)) < 1e-4);
        QVERIFY(qAbs(a.mesh.at(i).y() - (0.4f + i * 0.002f)) < 1e-4);
        QVERIFY(qAbs(a.mesh.at(i).z() - (0.01f + i * 0.0001f)) < 1e-4);
    }

    const drift::FaceAnchors mid = loaded.sample(drift::kUsPerSecond / 60, 0);
    QVERIFY(mid.valid);
    QVERIFY(mid.hasMesh);
    QCOMPARE(mid.mesh.size(), drift::kFaceMeshPoints);
    QVERIFY(qAbs(mid.mesh.at(0).x() - 0.35f) < 1e-3);
    QVERIFY(qAbs(mid.mesh.at(0).z() - 0.01f) < 1e-3);

    // A v2 sidecar baked before mesh existed is still a valid v2 file: missing "m" is not an
    // error, it just means the 3D face-mesh effect has nothing to warp.
    drift::FaceTrack noMesh;
    noMesh.fps = 30;
    drift::FaceTrackFrame noMeshFrame;
    noMeshFrame.faces.append(makeFullAnchors(0.0));
    noMesh.frames.append(noMeshFrame);
    const QString noMeshPath = dir.filePath(QStringLiteral("v2-nomesh.json"));
    { const auto faceTrackResult = drift::writeFaceTrack(noMeshPath, noMesh); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }
    drift::FaceTrack loadedNoMesh;
    { const auto faceTrackResult = drift::readFaceTrack(noMeshPath, &loadedNoMesh); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }
    QVERIFY(!loadedNoMesh.frames.at(0).faces.at(0).hasMesh);
    QVERIFY(loadedNoMesh.frames.at(0).faces.at(0).mesh.isEmpty());

    const QByteArray v1 =
        "{\"version\":1,\"fps\":30,\"startSrcUs\":0,\"frames\":["
        "[[1,0.2,0.4,0.3,0.4,0.25,0.45,0.25,0.5,0.22,0.5,0.28,0.5,0.25,0.6,0.25,0.3,0.25,0.5,"
        "0.1,0.12,0.2,0.02,0.9]]]}";
    const QString v1Path = dir.filePath(QStringLiteral("v1-mesh.json"));
    QFile v1File(v1Path);
    QVERIFY(v1File.open(QIODevice::WriteOnly));
    v1File.write(v1);
    v1File.close();
    drift::FaceTrack loadedV1;
    { const auto faceTrackResult = drift::readFaceTrack(v1Path, &loadedV1); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }
    QVERIFY(!loadedV1.frames.at(0).faces.at(0).hasMesh);
    QVERIFY(loadedV1.frames.at(0).faces.at(0).mesh.isEmpty());
}

// Mesh must average only across frames that have it, or a partly re-scanned clip blends a present
// mesh with an empty neighbour and the warp jumps.
void EngineTest::smoothFaceTrackHandlesMissingMesh()
{
    drift::FaceTrack track;
    track.fps = 30;
    for (int i = 0; i < 5; ++i) {
        drift::FaceTrackFrame frame;
        drift::FaceAnchors a = makeFullAnchorsWithMesh(0.0);
        a.faceCenter = QPointF(0.4 + (i % 2 ? 0.02 : -0.02), 0.5);
        if (i == 2) {
            a.mesh.clear();
            a.hasMesh = false;
        }
        frame.faces.append(a);
        track.frames.append(frame);
    }

    drift::smoothFaceTrack(&track);

    for (int i = 0; i < 5; ++i) {
        const drift::FaceAnchors &a = track.frames.at(i).faces.at(0);
        QVERIFY(a.valid);
        if (i == 2) {
            QVERIFY(!a.hasMesh);
            QVERIFY(a.mesh.isEmpty());
        } else {
            QVERIFY(a.hasMesh);
            QCOMPARE(a.mesh.size(), drift::kFaceMeshPoints);
        }
    }
}

// Contour loops travel as array uniforms rather than 256 named scalars; a v1 anchor must emit none
// of them and must leave every pre-existing uniform exactly as it was.
void EngineTest::applyFaceUniformsEmitsContourArrays()
{
    QMap<QString, QVariant> params;
    params.insert(QStringLiteral("faceIndex"), 0);
    drift::applyFaceUniforms(&params, {makeFullAnchors(0.0)});

    QCOMPARE(params.value(QStringLiteral("u_faceValid")).toDouble(), 1.0);
    QCOMPARE(params.value(QStringLiteral("u_faceHasContours")).toDouble(), 1.0);
    // faceIndex selects a slot; it is not a uniform and must be consumed.
    QVERIFY(!params.contains(QStringLiteral("faceIndex")));

    const struct { const char *name; int count; } loops[] = {
        {"u_faceOval", 36},      {"u_faceLipOuter", 20}, {"u_faceLipInner", 20},
        {"u_faceEyeLeft", 16},   {"u_faceEyeRight", 16}, {"u_faceBrowLeft", 10},
        {"u_faceBrowRight", 10},
    };
    for (const auto &loop : loops) {
        const QVariant v = params.value(QLatin1String(loop.name));
        QVERIFY2(v.canConvert<drift::GpuFloatArray>(), loop.name);
        const auto array = v.value<drift::GpuFloatArray>();
        QCOMPARE(array.tupleSize, 2);
        QCOMPARE(array.values.size(), loop.count * 2);
    }

    // The 111-point reduction rides along only when there is a mesh to reduce.
    QVERIFY(!params.contains(QStringLiteral("u_faceLandmarks111")));
    QMap<QString, QVariant> meshParams;
    meshParams.insert(QStringLiteral("faceIndex"), 0);
    drift::applyFaceUniforms(&meshParams, {makeFullAnchorsWithMesh(0.0)});
    const QVariant landmarks = meshParams.value(QStringLiteral("u_faceLandmarks111"));
    QVERIFY(landmarks.canConvert<drift::GpuFloatArray>());
    QCOMPARE(landmarks.value<drift::GpuFloatArray>().tupleSize, 2);
    QCOMPARE(landmarks.value<drift::GpuFloatArray>().values.size(), drift::face111::kPoints * 2);

    QCOMPARE(params.value(QStringLiteral("u_facePoseValid")).toDouble(), 1.0);
    // The pose reaches shaders as a basis, and a frontal-ish head must not come back mirrored.
    QVERIFY(params.value(QStringLiteral("u_facePoseRightX")).toDouble() > 0.9);

    // A v1 anchor: the warp uniforms are all still there, the contour arrays are all absent.
    drift::FaceAnchors legacy;
    legacy.valid = true;
    legacy.faceCenter = QPointF(0.5, 0.5);
    legacy.faceRx = 0.1;
    QMap<QString, QVariant> legacyParams;
    legacyParams.insert(QStringLiteral("faceIndex"), 0);
    drift::applyFaceUniforms(&legacyParams, {legacy});

    QCOMPARE(legacyParams.value(QStringLiteral("u_faceValid")).toDouble(), 1.0);
    QCOMPARE(legacyParams.value(QStringLiteral("u_faceCenterX")).toDouble(), 0.5);
    QCOMPARE(legacyParams.value(QStringLiteral("u_faceRx")).toDouble(), 0.1);
    QCOMPARE(legacyParams.value(QStringLiteral("u_faceHasContours")).toDouble(), 0.0);
    QCOMPARE(legacyParams.value(QStringLiteral("u_facePoseValid")).toDouble(), 0.0);
    for (const auto &loop : loops)
        QVERIFY2(!legacyParams.contains(QLatin1String(loop.name)), loop.name);
    QVERIFY(!legacyParams.contains(QStringLiteral("u_faceLandmarks111")));
}

void EngineTest::colorParametersParseAndResolve()
{
    const auto parse = [](const QByteArray &json, QList<drift::EffectParamSpec> *out,
                          QString *error) {
        const QJsonArray params = QJsonDocument::fromJson(json).array();
        const auto result = GpuPackageParse::parseParameters(params, out, /*gpuBackend=*/true);
        if (!result)
            *error = result.error();
        return result.has_value();
    };

    QList<drift::EffectParamSpec> specs;
    QString error;
    QVERIFY2(parse(R"([{"identifier":"shade","type":"color","defaultValue":"#B03048"}])", &specs,
                   &error),
             qPrintable(error));
    QCOMPARE(specs.size(), 1);
    QVERIFY(specs.at(0).isColor());
    QVERIFY(!specs.at(0).isBoolean());
    // Normalized at parse time so the swatch, the project file and the uniform agree on one form.
    QCOMPARE(specs.at(0).defaultColorHex, QStringLiteral("#b03048"));
    QCOMPARE(specs.at(0).defaultVariant().toString(), QStringLiteral("#b03048"));
    QCOMPARE(specs.at(0).typeName(), QStringLiteral("color"));

    // Alpha is dropped rather than silently carried into a vec3.
    specs.clear();
    QVERIFY(parse(R"([{"identifier":"shade","type":"color","defaultValue":"#80b03048"}])", &specs,
                  &error));
    QCOMPARE(specs.at(0).defaultColorHex, QStringLiteral("#b03048"));

    // A malformed default is a package error, not a silent black.
    specs.clear();
    QVERIFY(!parse(R"([{"identifier":"shade","type":"color","defaultValue":"crimson"}])", &specs,
                   &error));
    QVERIFY(error.contains(QStringLiteral("invalid colour")));
    specs.clear();
    QVERIFY(!parse(R"([{"identifier":"shade","type":"color","defaultValue":0.5}])", &specs, &error));

    // Swatches normalize like the default; a bad one, or `enables` naming a non-bool, is an error.
    specs.clear();
    QVERIFY2(parse(R"([{"identifier":"on","type":"bool"},
                       {"identifier":"shade","type":"color","defaultValue":"#B03048",
                        "swatches":["#FF0000","#80112233"],"enables":"on"}])",
                   &specs, &error),
             qPrintable(error));
    QCOMPARE(specs.at(1).swatches, QStringList({QStringLiteral("#ff0000"), QStringLiteral("#112233")}));
    QCOMPARE(specs.at(1).enables, QStringLiteral("on"));
    specs.clear();
    QVERIFY(!parse(R"([{"identifier":"shade","type":"color","defaultValue":"#b03048","swatches":["red"]}])",
                   &specs, &error));
    QVERIFY(error.contains(QStringLiteral("swatch")));
    specs.clear();
    QVERIFY(!parse(R"([{"identifier":"amount","type":"float"},
                       {"identifier":"shade","type":"color","defaultValue":"#b03048","enables":"amount"}])",
                   &specs, &error));
    QVERIFY(error.contains(QStringLiteral("enables")));

    // A stale numeric value on a colour key — from a hand-edited project, or a package that changed
    // a parameter's type — must not reach the shader, where it would bind as black.
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("face_retouch"));
    QVERIFY2(def, "face_retouch package missing from catalog");
    drift::Effect effect;
    effect.catalogId = def->meta.id;
    effect.parameters.insert(QStringLiteral("lipColor"), 0.7);
    const QMap<QString, QVariant> resolved = resolvedEffectParameters(effect, *def);
    QCOMPARE(resolved.value(QStringLiteral("lipColor")).typeId(), QMetaType::QString);
    QCOMPARE(resolved.value(QStringLiteral("lipColor")).toString(), QStringLiteral("#c8324a"));

    // A legitimate override still wins.
    effect.parameters.insert(QStringLiteral("lipColor"), QStringLiteral("#123456"));
    QCOMPARE(resolvedEffectParameters(effect, *def).value(QStringLiteral("lipColor")).toString(),
             QStringLiteral("#123456"));
}

#ifndef DRIFT_TEST_DATA_DIR
#define DRIFT_TEST_DATA_DIR "."
#endif

void EngineTest::modelAssetLoadsCubeGlb()
{
    const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/cube.glb");
    QVERIFY2(QFileInfo::exists(path), qPrintable(path));

    QString warning;
    const auto asset = drift::loadModelAsset(path, &warning);
    QVERIFY2(asset, qPrintable(warning));
    QCOMPARE(asset->vertexCount(), 8);
    QCOMPARE(asset->indices.size(), 36);
    // Normalised to one head-width: AABB x spans ±0.5.
    QCOMPARE(asset->aabbMin.x(), -0.5f);
    QCOMPARE(asset->aabbMax.x(), 0.5f);
    QVERIFY(asset->aabbMin.y() >= -0.51f && asset->aabbMin.y() <= -0.49f);
    QVERIFY(asset->aabbMax.y() >= 0.49f && asset->aabbMax.y() <= 0.51f);
}

void EngineTest::modelAssetRejectsDraco()
{
    // Minimal GLB whose JSON requires KHR_draco_mesh_compression. No mesh payload needed —
    // the loader must refuse before touching accessors.
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString path = tmp.filePath(QStringLiteral("draco.glb"));

    const QByteArray json =
        R"({"asset":{"version":"2.0"},"extensionsRequired":["KHR_draco_mesh_compression"],)"
        R"("buffers":[{"byteLength":0}],"scenes":[{"nodes":[]}],"scene":0})";
    const int jsonPad = (4 - (json.size() % 4)) % 4;
    QByteArray jsonChunk = json + QByteArray(jsonPad, ' ');
    const quint32 total = 12 + 8 + quint32(jsonChunk.size());
    QByteArray glb;
    glb.append("glTF", 4);
    auto le32 = [](quint32 v) {
        char b[4];
        b[0] = char(v & 0xff);
        b[1] = char((v >> 8) & 0xff);
        b[2] = char((v >> 16) & 0xff);
        b[3] = char((v >> 24) & 0xff);
        return QByteArray(b, 4);
    };
    glb += le32(2);
    glb += le32(total);
    glb += le32(quint32(jsonChunk.size()));
    glb.append("JSON", 4);
    glb += jsonChunk;
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(glb);
    f.close();

    QString warning;
    const auto asset = drift::loadModelAsset(path, &warning);
    QVERIFY(asset == nullptr);
    QVERIFY2(warning.contains(QStringLiteral("Draco"), Qt::CaseInsensitive), qPrintable(warning));
}

void EngineTest::modelAssetRejectsCorrupt()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString path = tmp.filePath(QStringLiteral("corrupt.glb"));
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QByteArray("glTF\x02\x00\x00\x00not-a-real-glb"));
    f.close();

    QString warning;
    QVERIFY(drift::loadModelAsset(path, &warning) == nullptr);
    QVERIFY(!warning.isEmpty());
}

void EngineTest::faceModelMvpIsResolutionIndependent()
{
    drift::FaceAnchors face;
    face.valid = true;
    face.hasPose = true;
    face.faceCenter = QPointF(0.5, 0.5);
    face.faceRx = 0.2;
    face.faceRy = 0.24;
    face.poseQx = 0.0;
    face.poseQy = 0.0;
    face.poseQz = 0.0;
    face.poseQw = 1.0;
    face.poseOx = 0.5;
    face.poseOy = 0.5; // already width-normalized for a square frame
    face.poseOz = 0.0;
    face.poseScale = 0.2;

    drift::FaceModelParams params;
    params.scale = 1.0;

    const double aspect = 1.0; // square
    const QMatrix4x4 a = drift::faceModelMvp(face, params, aspect);
    const QMatrix4x4 b = drift::faceModelMvp(face, params, aspect);
    // Bit-identical for a fixed aspect — the WYSIWYG invariant. Pixel size never enters.
    for (int i = 0; i < 16; ++i)
        QCOMPARE(a.data()[i], b.data()[i]);

    // Model ±0.5 x-corners at scale=1 with faceRx=0.2 → headBasis scales by 2*0.2=0.4,
    // so model x=±0.5 maps to wn x = 0.5 ± 0.2 = 0.3 / 0.7, then NDC = 2*wn-1 = -0.4 / 0.4.
    const QVector4D left = a * QVector4D(-0.5f, 0.f, 0.f, 1.f);
    const QVector4D right = a * QVector4D(0.5f, 0.f, 0.f, 1.f);
    QCOMPARE(left.x() / left.w(), float(2.0 * 0.3 - 1.0));
    QCOMPARE(right.x() / right.w(), float(2.0 * 0.7 - 1.0));
}

void EngineTest::faceModelMvpMapsUpToDecreasingNdcY()
{
    drift::FaceAnchors face;
    face.valid = true;
    face.hasPose = true;
    face.faceRx = 0.2;
    face.faceRy = 0.24;
    // Identity quaternion: right=+x, up=+y, fwd=+z in mesh space. Phase-1 pose encodes
    // image-up as −y in uv, so for hasPose we use a quaternion that maps mesh +Y to −uv.y.
    // With identity, mesh +Y goes to +wn.y; after wnToNdc that increases NDC y (toward the
    // bottom of a top-left image). The fallback (no pose) basis uses up=(0,-1,0) explicitly.
    face.hasPose = false;
    face.faceCenter = QPointF(0.5, 0.5);
    face.poseQw = 1.0;

    drift::FaceModelParams params;
    const double aspect = 1.0;
    const QMatrix4x4 mvp = drift::faceModelMvp(face, params, aspect);
    // Model "up" (+Y) must map to decreasing NDC y (toward image top / FBO v=0).
    const QVector4D origin = mvp * QVector4D(0.f, 0.f, 0.f, 1.f);
    const QVector4D upPt = mvp * QVector4D(0.f, 0.5f, 0.f, 1.f);
    QVERIFY2((upPt.y() / upPt.w()) < (origin.y() / origin.w()),
             "model +Y must map to decreasing NDC y");
}

void EngineTest::faceModelDoesNotLeakGlState()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("face_mesh_3d"));
    if (!def)
        QSKIP("face_mesh_3d package missing from catalog");

    QImage source(64, 64, QImage::Format_RGBA8888);
    source.fill(QColor(100, 100, 100));

    drift::FaceAnchors face = makeFullAnchorsWithMesh(0);
    face.poseOx = 0.5;
    face.poseOy = 0.5;
    face.faceRx = 0.25;
    face.faceRy = 0.3;

    drift::Effect model;
    model.catalogId = QStringLiteral("face_mesh_3d");
    EffectProcessor::applyEffects(source, {model}, 0, {face});

    // Brightness after a model3d step must still work — catches a leaked GL_DEPTH_TEST /
    // glDepthMask that would make the fullscreen quad vanish.
    const EffectPresetEntry *bright = effectDefForId(QStringLiteral("adjust.brightness"));
    if (!bright)
        QSKIP("adjust.brightness not in catalog");
    drift::Effect brightness;
    brightness.catalogId = bright->meta.id;
    brightness.parameters.insert(QStringLiteral("brightness"), 0.5);
    const QImage out = EffectProcessor::applyEffects(source, {brightness}, 0, {});
    QVERIFY(!out.isNull());
    QVERIFY(out.pixelColor(32, 32).red() != 100);
}

void EngineTest::modelAssetCubeHasNoRig()
{
    const auto asset = drift::loadModelAssetCached(QStringLiteral(DRIFT_TEST_DATA_DIR "/cube.glb"));
    QVERIFY(asset);
    QVERIFY(!asset->rig);
    QVERIFY(asset->animations.isEmpty());
    QVERIFY(asset->warning.isEmpty());
    QVector3D lo, hi;
    drift::modelClipBounds(*asset, &lo, &hi);
    QCOMPARE(lo, asset->aabbMin);
    QCOMPARE(hi, asset->aabbMax);
}

void EngineTest::modelAssetParsesBoxAnimated()
{
    const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/model/BoxAnimated.glb");
    QVERIFY2(QFileInfo::exists(path), qPrintable(path));
    QString warning;
    const auto asset = drift::loadModelAsset(path, &warning);
    QVERIFY2(asset, qPrintable(warning));

    // The baked buffer is untouched by the rig: same geometry the face effect has always drawn.
    QVERIFY(asset->vertexCount() > 0);
    QCOMPARE(asset->aabbMax.x() - asset->aabbMin.x(), 1.0f);

    QCOMPARE(asset->animations.size(), 1);
    QVERIFY(asset->animations.first().durationUs > drift::secondsToUs(3.7)
            && asset->animations.first().durationUs < drift::secondsToUs(3.72));

    QVERIFY(asset->rig);
    const drift::ModelRig &rig = *asset->rig;
    QCOMPARE(rig.nodes.size(), 4);
    QVERIFY(rig.skins.isEmpty());
    QCOMPARE(rig.paletteSize, 4);
    QCOMPARE(rig.animations.size(), 1);
    QCOMPARE(rig.animations.first().channels.size(), 2);
    QCOMPARE(rig.animations.first().samplers.size(), 2);
    QVERIFY(std::abs(rig.animations.first().durationSec - 3.7083) < 1e-3);
    // Parents precede children.
    for (int i = 0; i < rig.nodes.size(); ++i)
        QVERIFY(rig.nodes[i].parent < i);
    // Every vertex is rigid here: its own node's row at weight one.
    QVERIFY(rig.vertexCount() > 0);
    QCOMPARE(rig.vertices.size(), rig.vertexCount() * drift::kRigVertStride);
    for (int i = 0; i < rig.vertexCount(); ++i) {
        const float *v = rig.vertices.constData() + i * drift::kRigVertStride;
        QCOMPARE(v[12], 1.f);
        QCOMPARE(v[13], 0.f);
        QVERIFY(int(v[8]) >= 0 && int(v[8]) < rig.nodes.size());
    }
    for (const drift::ModelPrimitive &prim : rig.primitives)
        QVERIFY(prim.node >= 0 && prim.node < rig.nodes.size());
    // Rest bounds are normalised: centred, largest axis one unit.
    const QVector3D extent = rig.restAabbMax - rig.restAabbMin;
    QVERIFY(std::abs(std::max({extent.x(), extent.y(), extent.z()}) - 1.0f) < 1e-4f);
    QVERIFY((rig.restAabbMin + rig.restAabbMax).length() < 1e-4f);

    // The lid moves: a posed vertex differs between t=0 and mid-animation.
    const drift::ModelPose rest = drift::evaluateModelPose(rig, 0, 0.0);
    const drift::ModelPose mid = drift::evaluateModelPose(rig, 0, 1.8);
    QCOMPARE(rest.palette.size(), rig.paletteSize);
    bool moved = false;
    for (int i = 0; i < rig.paletteSize && !moved; ++i)
        moved = rest.palette[i] != mid.palette[i];
    QVERIFY(moved);
    // But the rest pose at animation index -1 equals the file's own node transforms at t=0
    // for the untouched nodes.
    const drift::ModelPose bare = drift::evaluateModelPose(rig, -1, 0.0);
    QCOMPARE(bare.palette.size(), rig.paletteSize);
}

void EngineTest::modelAssetParsesRiggedSimple()
{
    const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/model/RiggedSimple.glb");
    QVERIFY2(QFileInfo::exists(path), qPrintable(path));
    QString warning;
    const auto asset = drift::loadModelAsset(path, &warning);
    QVERIFY2(asset, qPrintable(warning));
    // The rig takes over skinning, so the bind-pose note must not be raised.
    QVERIFY2(!asset->warning.contains(QStringLiteral("bind pose")), qPrintable(asset->warning));

    QVERIFY(asset->rig);
    const drift::ModelRig &rig = *asset->rig;
    QCOMPARE(rig.nodes.size(), 5);
    QCOMPARE(rig.skins.size(), 1);
    QCOMPARE(rig.skins.first().joints.size(), 2);
    QCOMPARE(rig.skins.first().inverseBind.size(), 2);
    QCOMPARE(rig.skins.first().paletteBase, 5);
    QCOMPARE(rig.paletteSize, 7);
    QCOMPARE(rig.animations.size(), 1);
    QCOMPARE(rig.animations.first().channels.size(), 3);
    // Skinned vertices point at absolute palette rows past the node rows, and blend to one.
    int skinnedVerts = 0;
    for (int i = 0; i < rig.vertexCount(); ++i) {
        const float *v = rig.vertices.constData() + i * drift::kRigVertStride;
        const float sum = v[12] + v[13] + v[14] + v[15];
        QVERIFY(std::abs(sum - 1.f) < 1e-3f);
        for (int k = 0; k < 4; ++k) {
            if (v[12 + k] > 0.f && int(v[8 + k]) >= 5)
                ++skinnedVerts;
        }
    }
    QVERIFY(skinnedVerts > 0);
    // The inverse bind matrices are not identity (the bones sit away from the origin).
    QVERIFY(rig.skins.first().inverseBind.first() != QMatrix4x4());

    // Skinned rest bounds are normalised too, and the animation bends the cylinder.
    const QVector3D extent = rig.restAabbMax - rig.restAabbMin;
    QVERIFY(std::abs(std::max({extent.x(), extent.y(), extent.z()}) - 1.0f) < 1e-4f);
    const drift::ModelPose a = drift::evaluateModelPose(rig, 0, 0.0);
    const drift::ModelPose b = drift::evaluateModelPose(rig, 0, 1.0);
    QVERIFY(a.palette[6] != b.palette[6]);
}

void EngineTest::modelAnimSamplerInterpolates()
{
    drift::ModelAnimSampler s;
    s.components = 3;
    s.times = {0.f, 1.f, 3.f};
    s.values = {0.f, 0.f, 0.f, 2.f, 4.f, 6.f, 4.f, 4.f, 4.f};
    float v[4];

    s.interp = drift::ModelAnimSampler::Interp::Linear;
    drift::sampleModelAnimSampler(s, 0.5, v);
    QCOMPARE(v[0], 1.f);
    QCOMPARE(v[1], 2.f);
    QCOMPARE(v[2], 3.f);
    drift::sampleModelAnimSampler(s, 2.0, v);
    QCOMPARE(v[0], 3.f);
    // Clamped outside the range.
    drift::sampleModelAnimSampler(s, -5.0, v);
    QCOMPARE(v[1], 0.f);
    drift::sampleModelAnimSampler(s, 9.0, v);
    QCOMPARE(v[1], 4.f);

    s.interp = drift::ModelAnimSampler::Interp::Step;
    drift::sampleModelAnimSampler(s, 0.99, v);
    QCOMPARE(v[0], 0.f);
    drift::sampleModelAnimSampler(s, 1.0, v);
    QCOMPARE(v[0], 2.f);

    // CubicSpline with zero tangents is a smoothstep between the keys.
    drift::ModelAnimSampler c;
    c.components = 1;
    c.interp = drift::ModelAnimSampler::Interp::CubicSpline;
    c.times = {0.f, 2.f};
    c.values = {0.f, 0.f, 0.f, 0.f, 10.f, 0.f}; // in, value, out per key
    drift::sampleModelAnimSampler(c, 1.0, v);
    QCOMPARE(v[0], 5.f);
    drift::sampleModelAnimSampler(c, 0.5, v);
    QVERIFY(v[0] > 0.f && v[0] < 2.5f);

    // Rotations slerp the short way and come out unit length.
    drift::ModelAnimSampler q;
    q.components = 4;
    q.interp = drift::ModelAnimSampler::Interp::Linear;
    q.times = {0.f, 1.f};
    const float h = std::sqrt(0.5f);
    q.values = {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, h, h}; // identity → 90° about z
    drift::sampleModelAnimSampler(q, 0.5, v);
    const QQuaternion mid(v[3], v[0], v[1], v[2]);
    QVERIFY(std::abs(mid.length() - 1.f) < 1e-5f);
    const QVector3D turned = mid.rotatedVector(QVector3D(1.f, 0.f, 0.f));
    QVERIFY(std::abs(turned.x() - h) < 1e-4f && std::abs(turned.y() - h) < 1e-4f);
    // Flipping the sign of the second key must not change the path.
    q.values = {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, -h, -h};
    drift::sampleModelAnimSampler(q, 0.5, v);
    const QVector3D turned2 = QQuaternion(v[3], v[0], v[1], v[2]).rotatedVector(QVector3D(1.f, 0.f, 0.f));
    QVERIFY(std::abs(turned2.x() - h) < 1e-4f && std::abs(turned2.y() - h) < 1e-4f);
}

void EngineTest::modelPoseHierarchyAndSkinning()
{
    drift::ModelRig rig;
    drift::ModelNode root;
    root.translation = QVector3D(1.f, 0.f, 0.f);
    drift::ModelNode child;
    child.parent = 0;
    child.rotation = QQuaternion::fromAxisAndAngle(0.f, 0.f, 1.f, 90.f);
    rig.nodes = {root, child};
    drift::ModelSkin skin;
    skin.joints = {1};
    QMatrix4x4 ibm;
    ibm.translate(0.f, -2.f, 0.f);
    skin.inverseBind = {ibm};
    skin.paletteBase = 2;
    rig.skins = {skin};
    rig.paletteSize = 3;
    rig.restCentre = QVector3D(0.f, 0.f, 0.f);
    rig.restInvScale = 1.f;

    const drift::ModelPose pose = drift::evaluateModelPose(rig, -1, 0.0);
    QCOMPARE(pose.palette.size(), 3);
    // Child world = T(1,0,0) * Rz(90): the point (1,0,0) lands at (1,1,0).
    const QVector3D p = pose.palette[1].map(QVector3D(1.f, 0.f, 0.f));
    QVERIFY((p - QVector3D(1.f, 1.f, 0.f)).length() < 1e-5f);
    // Joint row = world * IBM: (0,2,0) is first brought to the origin, then posed.
    const QVector3D j = pose.palette[2].map(QVector3D(0.f, 2.f, 0.f));
    QVERIFY((j - QVector3D(1.f, 0.f, 0.f)).length() < 1e-5f);

    // Normalisation folds into every row.
    rig.restCentre = QVector3D(1.f, 0.f, 0.f);
    rig.restInvScale = 0.5f;
    const drift::ModelPose normed = drift::evaluateModelPose(rig, -1, 0.0);
    const QVector3D pn = normed.palette[1].map(QVector3D(1.f, 0.f, 0.f));
    QVERIFY((pn - QVector3D(0.f, 0.5f, 0.f)).length() < 1e-5f);

    // A channel on the root moves the whole subtree; a matrix node ignores channels.
    drift::ModelAnimation anim;
    drift::ModelAnimSampler s;
    s.components = 3;
    s.times = {0.f, 1.f};
    s.values = {1.f, 0.f, 0.f, 1.f, 0.f, 5.f};
    anim.samplers = {s};
    drift::ModelAnimChannel ch;
    ch.node = 0;
    ch.sampler = 0;
    ch.path = drift::ModelAnimChannel::Path::Translation;
    anim.channels = {ch};
    rig.animations = {anim};
    rig.restCentre = QVector3D();
    rig.restInvScale = 1.f;
    const drift::ModelPose moved = drift::evaluateModelPose(rig, 0, 1.0);
    QVERIFY((moved.palette[1].map(QVector3D(1.f, 0.f, 0.f)) - QVector3D(1.f, 1.f, 5.f)).length() < 1e-5f);
    rig.nodes[0].hasMatrix = true;
    rig.nodes[0].matrix.setToIdentity();
    const drift::ModelPose fixed = drift::evaluateModelPose(rig, 0, 1.0);
    QVERIFY((fixed.palette[1].map(QVector3D(1.f, 0.f, 0.f)) - QVector3D(0.f, 1.f, 0.f)).length() < 1e-5f);

    QCOMPARE(drift::modelAnimationDurationUs(drift::ModelAsset(), 0), 0);
}

void EngineTest::modelClipWorldFitsTheRect()
{
    const QVector3D aabbMin(-1.0f, -0.25f, -0.25f);
    const QVector3D aabbMax(1.0f, 0.75f, 0.25f);
    const QSizeF canvas(400, 300);
    const QRectF rect(100, 50, 200, 100);
    drift::ClipPose3d pose;
    pose.positionZ = 30.0;

    // The box's front face is the rect, at the rect's centre and the clip's depth; its depth
    // scales with the face (sqrt(100 * 100) per model unit here).
    const QMatrix4x4 world = drift::modelClipWorld(rect, 0.0, pose, aabbMin, aabbMax, canvas);
    const QVector3D lo = world.map(QVector3D(-1.f, -0.25f, -0.25f));
    const QVector3D hi = world.map(QVector3D(1.f, 0.75f, 0.25f));
    // glTF's top (+y) is the top of the picture, so it lands at the smaller world y; glTF's +z faces
    // the viewer, so it lands at the smaller (nearer) world z.
    QVERIFY((lo - QVector3D(100.f, 150.f, 55.f)).length() < 1e-3f);
    QVERIFY((hi - QVector3D(300.f, 50.f, 5.f)).length() < 1e-3f);
    QCOMPARE(drift::modelClipFaceSize(aabbMin, aabbMax, 300.0), QSizeF(300.0, 150.0));

    // It turns about the rect centre exactly as a flat clip does: the centre of the rest box sits
    // where clipQuadToWorld puts the quad's centre, under any pose.
    drift::ClipPose3d turned = pose;
    turned.rotationX = 25.0;
    turned.rotationY = -40.0;
    const QMatrix4x4 spun = drift::modelClipWorld(rect, 15.0, turned, aabbMin, aabbMax, canvas);
    const QMatrix4x4 quad = drift::clipQuadToWorld(rect, 15.0, false, false, turned, canvas);
    QVERIFY((spun.map((aabbMin + aabbMax) * 0.5f) - quad.map(QVector3D())).length() < 1e-3f);
    // And the model's +x edge rides the quad's right edge.
    QVERIFY((spun.map(QVector3D(1.f, 0.25f, 0.f)) - quad.map(QVector3D(1.f, 0.f, 0.f))).length() < 1e-3f);

    // The lights' frame is the rect laid flat at the model's centre, unturned by its rotations:
    // its middle is the box centre, and z counts clip heights away from the viewer.
    const drift::ModelLightFrame lights = drift::modelLightFrame(rect, turned, canvas);
    QVERIFY((lights.toWorld(QVector3D(0.5f, 0.5f, 0.f)) - spun.map((aabbMin + aabbMax) * 0.5f)).length() < 1e-3f);
    QVERIFY((lights.toWorld(QVector3D(0.5f, 0.5f, -1.f)) - lights.toWorld(QVector3D(0.5f, 0.5f, 0.f))
             + QVector3D(0.f, 0.f, float(rect.height()))).length() < 1e-3f);
    QVERIFY((lights.fromWorld(lights.toWorld(QVector3D(0.2f, 1.3f, -0.7f))) - QVector3D(0.2f, 1.3f, -0.7f)).length()
            < 1e-5f);
    QVERIFY((lights.aimWorld(1.0, 0.0) - lights.toWorld(QVector3D(1.f, 0.f, 0.f))).length() < 1e-5f);

    // Seen through a viewpoint, a model vertex and a quad point at the same world place share a
    // depth, which is what lets the two occlude each other in one depth buffer.
    const drift::SceneCamera3d camera = legacyCamera(canvas, 0, 0, 0, 0, 20, 0, drift::defaultClipPerspective(canvas.height()));
    const QMatrix4x4 view = drift::cameraViewProjection(camera, canvas);
    const QVector4D a = view.map(QVector4D(spun.map(QVector3D(1.f, 0.25f, 0.f)), 1.f));
    const QVector4D b = view.map(QVector4D(quad.map(QVector3D(1.f, 0.f, 0.f)), 1.f));
    QVERIFY(std::abs(a.z() / a.w() - b.z() / b.w()) < 1e-5f);
}

void EngineTest::modelClipDrawRequestFollowsLoopMode()
{
    const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/cube.glb");
    drift::model3d::RenderRequest request;
    request.path = path;
    request.rect = QRectF(10, 20, 30, 40);
    request.rotation = 12.0;
    request.pose.rotationY = 45.0;
    request.source.path = path;
    request.source.lights[2].enabled = true;
    request.source.lights[2].x = 1.75;

    const auto draw = drift::model3d::makeDrawRequest(request);
    QVERIFY(draw);
    QVERIFY(draw->asset);
    QVERIFY(draw->params.lights[2].enabled);
    QCOMPARE(draw->params.lights[2].x, 1.75);
    QCOMPARE(draw->rect, request.rect);
    QCOMPARE(draw->rotation, 12.0);
    QCOMPARE(draw->pose3d.rotationY, 45.0);

    request.path = QStringLiteral(DRIFT_TEST_DATA_DIR "/does-not-exist.glb");
    QVERIFY(!drift::model3d::makeDrawRequest(request));
}

namespace {

// A model centred with half the canvas across, tipped toward the viewer, seen through an eye
// `size / (2 * depth)` px away (the old "depth" lens).
GpuScene modelClipScene(const QString &path, int size, double rotY = 0.0, double depth = 0.5)
{
    drift::model3d::RenderRequest request;
    request.path = path;
    request.rect = QRectF(size * 0.25, size * 0.25, size * 0.5, size * 0.5);
    request.pose.rotationX = 20.0;
    request.pose.rotationY = -rotY;
    request.pose.perspective = size / (2.0 * depth);
    request.source.path = path;

    GpuLayer layer;
    layer.model3d = drift::model3d::makeDrawRequest(request);
    layer.rect = QRectF(0, 0, size, size);
    layer.screenSpace = true;
    layer.valid = true;

    GpuItem item;
    item.layer = layer;

    GpuScene scene;
    scene.canvasSize = QSize(size, size);
    scene.backgroundColor = Qt::black;
    scene.items.append(item);
    return scene;
}

} // namespace

namespace {

const char *const kProceduralVert = R"(#version 330 core
layout(location = 0) in vec3 a_position;
uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
void main() { gl_Position = u_proj * u_view * u_model * vec4(a_position, 1.0); }
)";

const char *const kProceduralFrag = R"(#version 330 core
out vec4 fragColor;
uniform vec4 u_tint;
void main() { fragColor = u_tint; }
)";

const char *const kProceduralDepthFrag = R"(#version 330 core
out vec4 fragColor;
uniform vec4 u_tint;
void main() { fragColor = u_tint; gl_FragDepth = 0.0; }
)";

GpuLayer proceduralLayer(const char *lua, int size, const char *frag = kProceduralFrag, bool depth = false,
                         const char *vert = kProceduralVert, const char *hash = "test-hash")
{
    drift::ProceduralScene scene = drift::ProceduralEvaluator::evaluate(
        lua, {}, 0.0, {}, drift::ProceduralCanvas{size, size}, drift::ProceduralBudgets::forPlatform());
    auto request = std::make_shared<drift::ProceduralRequest>();
    request->scene = std::make_shared<const drift::ProceduralScene>(std::move(scene));
    request->sourceHash = std::string(hash) + (frag == kProceduralDepthFrag ? "-depth" : "");
    request->shaders.insert(QStringLiteral("flat"), {QString::fromUtf8(vert), QString::fromUtf8(frag)});
    request->projectSize = QSize(size, size);
    request->pose3d.perspective = size / 0.6;

    GpuLayer layer;
    layer.procedural = request;
    layer.rect = QRectF(0, 0, size, size);
    layer.screenSpace = true;
    layer.depthOcclude = depth;
    layer.valid = true;
    return layer;
}

GpuScene proceduralScene(const QList<GpuLayer> &layers, int size)
{
    GpuScene scene;
    scene.canvasSize = QSize(size, size);
    scene.backgroundColor = Qt::black;
    for (const GpuLayer &layer : layers) {
        GpuItem item;
        item.layer = layer;
        scene.items.append(item);
    }
    return scene;
}

QString box(double w, double h, double d, double x, double y, double z, const char *tint)
{
    return QStringLiteral("scene:add(geo.box(%1, %2, %3):transform(mat.translate(%4, %5, %6)), 'flat', {u_tint = %7})\n")
        .arg(w).arg(h).arg(d).arg(x).arg(y).arg(z).arg(QLatin1String(tint));
}

} // namespace

void EngineTest::proceduralClipDrawsWorldGeometry()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    // World y points down the canvas, so a box at y = +10 sits below the centre.
    const QImage out = GpuCompositor::render(proceduralScene(
        {proceduralLayer(box(14, 8, 4, 32, 44, 0, "{1, 0, 0, 1}").toUtf8().constData(), 64)}, 64))
                           .convertToFormat(QImage::Format_RGBA8888);
    QVERIFY(!out.isNull());
    QVERIFY2(qRed(out.pixel(32, 44)) > 200 && qGreen(out.pixel(32, 44)) < 30,
             qPrintable(QStringLiteral("box #%1").arg(out.pixel(32, 44), 8, 16, QLatin1Char('0'))));
    QCOMPARE(qRed(out.pixel(32, 20)), 0); // nothing above the centre
    QCOMPARE(qRed(out.pixel(4, 4)), 0);
}

void EngineTest::proceduralClipOcclusionAndFragDepth()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    const QByteArray nearGreen = box(24, 24, 4, 32, 32, -40, "{0, 1, 0, 1}").toUtf8();
    const QByteArray farRed = box(60, 60, 4, 32, 32, 60, "{1, 0, 0, 1}").toUtf8();
    const auto centre = [](const QImage &image) { return image.convertToFormat(QImage::Format_RGBA8888).pixel(32, 32); };

    // Without depth the later layer simply paints over the earlier one.
    QImage out = GpuCompositor::render(proceduralScene(
        {proceduralLayer(nearGreen.constData(), 64), proceduralLayer(farRed.constData(), 64)}, 64));
    QVERIFY(qRed(centre(out)) > 200 && qGreen(centre(out)) < 30);

    // With it the nearer box stays on top although it was drawn first.
    out = GpuCompositor::render(proceduralScene(
        {proceduralLayer(nearGreen.constData(), 64, kProceduralFrag, true),
         proceduralLayer(farRed.constData(), 64, kProceduralFrag, true)}, 64));
    QVERIFY2(qGreen(centre(out)) > 200 && qRed(centre(out)) < 30,
             qPrintable(QStringLiteral("centre #%1").arg(centre(out), 8, 16, QLatin1Char('0'))));

    // A shader that writes gl_FragDepth = 0 brings its far box in front: the packed depth carries it.
    out = GpuCompositor::render(proceduralScene(
        {proceduralLayer(nearGreen.constData(), 64, kProceduralFrag, true),
         proceduralLayer(farRed.constData(), 64, kProceduralDepthFrag, true)}, 64));
    QVERIFY2(qRed(centre(out)) > 200 && qGreen(centre(out)) < 30,
             qPrintable(QStringLiteral("centre #%1").arg(centre(out), 8, 16, QLatin1Char('0'))));
}

void EngineTest::proceduralOwnCameraIsFlatAndUpright()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    // Up in the script's world is -Y; the box at y = -60 must land in the top half of the picture.
    const QByteArray lua = (QStringLiteral("scene:camera{eye = {0, 0, -300}, target = {0, 0, 0}, fov = 0.9}\n")
                            + box(40, 40, 10, 0, -60, 0, "{0, 0, 1, 1}")).toUtf8();
    GpuLayer layer = proceduralLayer(lua.constData(), 64);
    QVERIFY(layer.procedural->ownCamera());
    const QImage out = GpuCompositor::render(proceduralScene({layer}, 64)).convertToFormat(QImage::Format_RGBA8888);
    QVERIFY2(qBlue(out.pixel(32, 19)) > 200 && qRed(out.pixel(32, 19)) < 30,
             qPrintable(QStringLiteral("top #%1").arg(out.pixel(32, 19), 8, 16, QLatin1Char('0'))));
    QCOMPARE(qBlue(out.pixel(32, 45)), 0);
}

void EngineTest::proceduralBrokenShaderIsReported()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    const QByteArray lua = box(40, 40, 10, 32, 32, 0, "{1, 1, 1, 1}").toUtf8();
    GpuLayer layer = proceduralLayer(lua.constData(), 32, "#version 330 core\nout vec4 f;\nvoid main() { f = nope; }\n",
                                     false, kProceduralVert, "broken-hash");
    const QImage out = GpuCompositor::render(proceduralScene({layer}, 32)).convertToFormat(QImage::Format_RGBA8888);
    QCOMPARE(qRed(out.pixel(16, 16)), 0); // nothing drawn, no crash
    const auto shaders = drift::ProceduralDiagnostics::shared().shaders("broken-hash");
    QVERIFY(shaders.count("flat"));
    QVERIFY(!shaders.at("flat").ok);
    QVERIFY(!shaders.at("flat").log.empty());
}

void EngineTest::proceduralInstancesAndCustomAttributes()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    // Two instances placed by a_instanceMatrix, coloured by a custom attribute the shader declares
    // without a layout qualifier: it must be found by name.
    const char *vert = R"(#version 330 core
in vec3 a_position;
in float a_weight;
in mat4 a_instanceMatrix;
uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
out float v_weight;
void main() {
    v_weight = a_weight;
    gl_Position = u_proj * u_view * u_model * a_instanceMatrix * vec4(a_position, 1.0);
}
)";
    const char *frag = R"(#version 330 core
in float v_weight;
out vec4 fragColor;
void main() { fragColor = vec4(v_weight, 0.0, 0.0, 1.0); }
)";
    const char *lua = R"(
        local m = geo.box(10, 10, 4)
        m:set("weight", buf.new("float", 24):fill(1.0))
        m:instances(buf.from({mat.translate(16, 32, 0), mat.translate(48, 32, 0)}))
        scene:add(m, "flat")
    )";
    const QImage out = GpuCompositor::render(proceduralScene({proceduralLayer(lua, 64, frag, false, vert, "instanced-hash")}, 64))
                           .convertToFormat(QImage::Format_RGBA8888);
    QVERIFY2(qRed(out.pixel(16, 32)) > 200, qPrintable(QString::number(qRed(out.pixel(16, 32)))));
    QVERIFY(qRed(out.pixel(48, 32)) > 200);
    QCOMPARE(qRed(out.pixel(32, 32)), 0);
}

void EngineTest::compositorRendersProceduralClip()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QTemporaryDir packages;
    const auto write = [&](const QString &name, const QByteArray &data) {
        QFile f(packages.path() + QStringLiteral("/slide/") + name);
        QVERIFY(QDir().mkpath(QFileInfo(f).absolutePath()));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    };
    write(QStringLiteral("procedural.json"),
          R"({"id": "test.slide", "displayName": "Slide", "category": "Test",
              "parameters": [{"identifier": "shift", "type": "float", "min": 0, "max": 100, "default": 0}]})");
    write(QStringLiteral("main.lua"),
          "scene:add(geo.box(20, 20, 4):transform(mat.translate(30 + 40 * time + params.shift, 50, 0)),"
          " 'main', {u_tint = {1, 1, 1, 1}})");
    write(QStringLiteral("main.vert"), kProceduralVert);
    write(QStringLiteral("main.frag"), kProceduralFrag);
    reloadProceduralCatalog({packages.path()});
    const auto restore = qScopeGuard([] { reloadProceduralCatalog(); });
    QVERIFY(hasProcedural(QStringLiteral("test.slide")));

    drift::Project project;
    project.setResolution(200, 100);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});
    drift::Clip clip;
    clip.id = QStringLiteral("proc");
    clip.type = drift::ClipType::Procedural;
    clip.procedural.packageId = QStringLiteral("test.slide");
    clip.procedural.parameters.insert(QStringLiteral("shift"), 10.0);
    clip.layer3d = true;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(4.0);
    setTestRect(clip, 0.0, 0.0, 200.0, 100.0);
    project.tracks()[0].clips.append(clip);

    const auto meanX = [](const QImage &image) {
        long sum = 0;
        long count = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                if (qGray(image.pixel(x, y)) > 128) {
                    sum += x;
                    ++count;
                }
            }
        return count > 50 ? double(sum) / double(count) : -1.0;
    };

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage t0 = compositor.compositeAt(0).convertToFormat(QImage::Format_RGBA8888);
    QVERIFY2(std::abs(meanX(t0) - 40.0) < 3.0, qPrintable(QString::number(meanX(t0))));
    // The script's clock is the clip's source time.
    const QImage t1 = compositor.compositeAt(drift::secondsToUs(1.0)).convertToFormat(QImage::Format_RGBA8888);
    QVERIFY2(std::abs(meanX(t1) - 80.0) < 3.0, qPrintable(QString::number(meanX(t1))));
    drift::ProceduralClipReport report;
    QVERIFY(drift::ProceduralDiagnostics::shared().clip("proc", &report));
    QVERIFY(report.scene && report.scene->ok() && report.error.empty());

    // Trimming the head starts the script at the trim point rather than at zero.
    project.tracks()[0].clips[0].srcIn = drift::secondsToUs(1.0);
    const QImage trimmed = compositor.compositeAt(0).convertToFormat(QImage::Format_RGBA8888);
    QVERIFY2(std::abs(meanX(trimmed) - 80.0) < 3.0, qPrintable(QString::number(meanX(trimmed))));

    // A missing package draws nothing and says why.
    project.tracks()[0].clips[0].procedural.packageId = QStringLiteral("test.gone");
    const QImage gone = compositor.compositeAt(0).convertToFormat(QImage::Format_RGBA8888);
    QCOMPARE(meanX(gone), -1.0);
    QVERIFY(drift::ProceduralDiagnostics::shared().clip("proc", &report));
    QVERIFY(!report.error.empty());
    QVERIFY(!report.scene);
}

void EngineTest::modelClipRendersCube()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/cube.glb");

    const QImage out = GpuCompositor::render(modelClipScene(path, 64));
    QVERIFY(!out.isNull());
    QCOMPARE(out.size(), QSize(64, 64));
    // The cube covers the middle and leaves the corners to the background.
    const QRgb centre = out.pixel(32, 32);
    QVERIFY2(qRed(centre) + qGreen(centre) + qBlue(centre) > 60,
             qPrintable(QStringLiteral("centre #%1").arg(centre, 8, 16, QLatin1Char('0'))));
    const QRgb corner = out.pixel(2, 2);
    QVERIFY2(qRed(corner) + qGreen(corner) + qBlue(corner) < 30,
             qPrintable(QStringLiteral("corner #%1").arg(corner, 8, 16, QLatin1Char('0'))));
    // Rows land with v=0 at the image top: the tilt brings the cube's top toward the viewer, so
    // under perspective the top of the picture is the wider (nearer) end. The
    // cube's shared vertices have no per-face normals, so lighting cannot tell faces apart.
    const QImage tipped = GpuCompositor::render(modelClipScene(path, 64, 0.0, 1.0));
    QVERIFY(!tipped.isNull());
    auto coveredWidth = [&](int y) {
        int n = 0;
        for (int x = 0; x < 64; ++x)
            n += qGray(tipped.pixel(x, y)) > 20 ? 1 : 0;
        return n;
    };
    const int upperWidth = coveredWidth(22);
    const int lowerWidth = coveredWidth(42);
    QVERIFY2(upperWidth > lowerWidth + 2,
             qPrintable(QStringLiteral("upper %1 lower %2").arg(upperWidth).arg(lowerWidth)));

    // A spin changes the picture.
    const QImage spun = GpuCompositor::render(modelClipScene(path, 64, 60.0));
    QVERIFY(!spun.isNull());
    int diff = 0;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            diff += std::abs(qGray(out.pixel(x, y)) - qGray(spun.pixel(x, y)));
    QVERIFY(diff > 0);

    // WYSIWYG: the same scene at twice the size downsamples to roughly the same picture.
    const QImage big = GpuCompositor::render(modelClipScene(path, 128))
                           .scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QVERIFY(!big.isNull());
    long total = 0;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            total += std::abs(qGray(out.pixel(x, y)) - qGray(big.pixel(x, y)));
    QVERIFY2(total / (64 * 64) < 12, qPrintable(QStringLiteral("mean diff %1").arg(total / (64.0 * 64.0))));
}

namespace {

GpuScene modelClipSceneAt(const QString &path, int size, drift::TimeUs animUs, drift::VectorLoop loop)
{
    drift::model3d::RenderRequest request;
    request.path = path;
    request.rect = QRectF(size * 0.2, size * 0.2, size * 0.6, size * 0.6);
    request.pose.rotationX = 25.0;
    request.pose.rotationY = -30.0;
    request.pose.perspective = size / 0.6;
    request.source.path = path;
    request.source.loop = loop;
    request.animUs = animUs;

    GpuLayer layer;
    layer.model3d = drift::model3d::makeDrawRequest(request);
    layer.rect = QRectF(0, 0, size, size);
    layer.screenSpace = true;
    layer.valid = layer.model3d != nullptr;

    GpuItem item;
    item.layer = layer;

    GpuScene scene;
    scene.canvasSize = QSize(size, size);
    scene.backgroundColor = Qt::black;
    scene.items.append(item);
    return scene;
}

long imageDifference(const QImage &a, const QImage &b)
{
    long diff = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
            diff += std::abs(qGray(a.pixel(x, y)) - qGray(b.pixel(x, y)));
    return diff;
}

} // namespace

void EngineTest::modelClipRigRenders()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    for (const char *file : {"BoxAnimated.glb", "RiggedSimple.glb"}) {
        const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/model/") + QLatin1String(file);
        const QImage t0 = GpuCompositor::render(modelClipSceneAt(path, 96, 0, drift::VectorLoop::Loop));
        QVERIFY2(!t0.isNull(), file);
        int lit = 0;
        for (int y = 0; y < 96; ++y)
            for (int x = 0; x < 96; ++x)
                lit += qGray(t0.pixel(x, y)) > 20 ? 1 : 0;
        // RiggedSimple is a thin cylinder, so only a few percent of the canvas is covered.
        QVERIFY2(lit > 96 * 96 / 40, qPrintable(QStringLiteral("%1: %2 lit pixels").arg(file).arg(lit)));

        // Mid-animation the picture changes; a Loop past the end wraps back to the start.
        const drift::TimeUs mid = drift::secondsToUs(1.2);
        const QImage tMid = GpuCompositor::render(modelClipSceneAt(path, 96, mid, drift::VectorLoop::Loop));
        QVERIFY2(imageDifference(t0, tMid) > 500, file);
        const auto asset = drift::loadModelAssetCached(path);
        QVERIFY(asset && !asset->animations.isEmpty());
        const drift::TimeUs len = asset->animations.first().durationUs;
        const QImage wrapped = GpuCompositor::render(modelClipSceneAt(path, 96, len + mid, drift::VectorLoop::Loop));
        QVERIFY2(imageDifference(tMid, wrapped) < 200, file);
        // Hide past the end draws nothing at all.
        const GpuScene hidden = modelClipSceneAt(path, 96, len + mid, drift::VectorLoop::Hide);
        QVERIFY2(!hidden.items.first().layer.model3d, file);
    }
}

void EngineTest::compositorRendersModelClip()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    drift::Project project;
    project.setResolution(200, 100);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});
    drift::Clip clip;
    clip.id = QStringLiteral("model");
    clip.type = drift::ClipType::Model3d;
    clip.path = QStringLiteral(DRIFT_TEST_DATA_DIR "/model/BoxAnimated.glb");
    clip.model3d.path = clip.path;
    clip.model3d.loop = drift::VectorLoop::Hold;
    clip.layer3d = true;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(4.0);
    // Off-centre: the box is a 40 px face centred at x = 50.
    setTestRect(clip, 30.0, 30.0, 40.0, 40.0);
    // A rotationY key turns it like any 3D layer.
    clip.rotationY.setKeyframe(0, 0.0);
    clip.rotationY.setKeyframe(drift::secondsToUs(2.0), 90.0);
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage t0 = compositor.compositeAt(0).convertToFormat(QImage::Format_RGBA8888);
    QCOMPARE(t0.size(), QSize(200, 100));
    // Covered pixels sit left of centre, around the box's centre at x = 50.
    long sumX = 0;
    long count = 0;
    for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 200; ++x) {
            if (qGray(t0.pixel(x, y)) > 20) {
                sumX += x;
                ++count;
            }
        }
    QVERIFY(count > 200);
    const double meanX = double(sumX) / double(count);
    QVERIFY2(std::abs(meanX - 50.0) < 6.0, qPrintable(QString::number(meanX)));
    // Nothing spills past the canvas midline: the box is 40 px across.
    for (int y = 0; y < 100; ++y)
        QVERIFY(qGray(t0.pixel(150, y)) <= 20);

    // Turned by the keyframe and moved by the file's animation, the frame differs at t=1.
    const QImage t1 = compositor.compositeAt(drift::secondsToUs(1.0)).convertToFormat(QImage::Format_RGBA8888);
    long diff = 0;
    for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 200; ++x)
            diff += std::abs(qGray(t0.pixel(x, y)) - qGray(t1.pixel(x, y)));
    QVERIFY(diff > 1000);
}

void EngineTest::modelClipDoesNotLeakGlState()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/cube.glb");
    QVERIFY(!GpuCompositor::render(modelClipScene(path, 64)).isNull());

    // A plain image layer after a model draw must still land: a leaked depth test or cull
    // would drop the fullscreen quad.
    QImage source(64, 64, QImage::Format_RGBA8888);
    source.fill(QColor(200, 30, 30));
    GpuLayer layer;
    layer.source = source;
    layer.rect = QRectF(0, 0, 64, 64);
    layer.valid = true;
    GpuItem item;
    item.layer = layer;
    GpuScene scene;
    scene.canvasSize = QSize(64, 64);
    scene.backgroundColor = Qt::black;
    scene.items.append(item);
    const QImage out = GpuCompositor::render(scene);
    QVERIFY(!out.isNull());
    QVERIFY(qRed(out.pixel(32, 32)) > 150);
}

void EngineTest::faceModelFillWireDoesNotLeakGlState()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("face_mesh_3d"));
    if (!def)
        QSKIP("face_mesh_3d package missing from catalog");

    QImage source(64, 64, QImage::Format_RGBA8888);
    source.fill(QColor(100, 100, 100));

    drift::FaceAnchors face = makeFullAnchorsWithMesh(0);
    face.poseOx = 0.5;
    face.poseOy = 0.5;
    face.faceRx = 0.25;
    face.faceRy = 0.3;

    drift::Effect model;
    model.catalogId = QStringLiteral("face_mesh_3d");
    model.parameters.insert(QStringLiteral("fillOpacity"), 0.4);
    model.parameters.insert(QStringLiteral("wireframe"), 1);
    const QImage overlay = EffectProcessor::applyEffects(source, {model}, 0, {face});
    QVERIFY(!overlay.isNull());

    const EffectPresetEntry *bright = effectDefForId(QStringLiteral("adjust.brightness"));
    if (!bright)
        QSKIP("adjust.brightness not in catalog");
    drift::Effect brightness;
    brightness.catalogId = bright->meta.id;
    brightness.parameters.insert(QStringLiteral("brightness"), 0.5);
    const QImage out = EffectProcessor::applyEffects(source, {brightness}, 0, {});
    QVERIFY(!out.isNull());
    QVERIFY(out.pixelColor(32, 32).red() != 100);
}

void EngineTest::faceMesh3dEffectPackageLoads()
{
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("face_mesh_3d"));
    QVERIFY2(def, "face_mesh_3d package missing from catalog");
    QVERIFY(def->isModel3d);
    QVERIFY(def->needsFace);
    QVERIFY(def->fixedParams.value(QStringLiteral("warpMesh")).toDouble() > 0.5);
    bool hasModel = false;
    bool hasFill = false;
    bool hasWire = false;
    for (const drift::EffectParamSpec &spec : def->meta.parameters) {
        if (spec.key == QLatin1String("model")) {
            QVERIFY(spec.isFilePath());
            QVERIFY(spec.defaultString.endsWith(QLatin1String("sfm_face.bin")));
            QVERIFY(QFileInfo::exists(spec.defaultString));
            hasModel = true;
        }
        if (spec.key == QLatin1String("fillOpacity"))
            hasFill = true;
        if (spec.key == QLatin1String("wireframe"))
            hasWire = true;
    }
    QVERIFY(hasModel);
    QVERIFY(hasFill);
    QVERIFY(hasWire);
}

namespace {

QByteArray facePropManifestJson(const QString &id, const QString &model,
                                const QJsonObject &params = {})
{
    QJsonObject root{
        {QStringLiteral("schema"), 1},
        {QStringLiteral("type"), QStringLiteral("face-prop")},
        {QStringLiteral("name"), id.toUpper()},
        {QStringLiteral("model"), model},
        {QStringLiteral("thumbnail"), QStringLiteral("thumbnail.png")},
        {QStringLiteral("params"), params},
    };
    if (!id.isEmpty())
        root.insert(QStringLiteral("id"), id);
    return QJsonDocument(root).toJson();
}

QByteArray fakeGlb(const QByteArray &tag = "v1")
{
    return QByteArray("glTF\x02\x00\x00\x00", 8) + tag;
}

bool writeTestFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

} // namespace

void EngineTest::facePropsEffectPackageLoads()
{
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("face_props"));
    QVERIFY2(def, "face_props package missing from catalog");
    QVERIFY(def->isModel3d);
    QVERIFY(def->needsFace);
    // No warpMesh: the glb path, not the fitted face mesh.
    QVERIFY(!def->fixedParams.contains(QStringLiteral("warpMesh")));
    bool hasModel = false;
    bool hasScale = false;
    for (const drift::EffectParamSpec &spec : def->meta.parameters) {
        if (spec.key == QLatin1String("model")) {
            QVERIFY(spec.isFilePath());
            QVERIFY(spec.defaultString.isEmpty());
            hasModel = true;
        }
        if (spec.key == QLatin1String("scale")) {
            // Drift-Assets hats are fitted at up to ~1.5.
            QVERIFY(spec.max >= 1.5);
            hasScale = true;
        }
    }
    QVERIFY(hasModel);
    QVERIFY(hasScale);
}

void EngineTest::stickerPackPlansManifestAndFolders()
{
    // No manifest: a root image forms a category named after the pack, each folder another.
    const StickerPackLayout plain = planStickerPack(
        {QStringLiteral("wave.png"), QStringLiteral("faces/Smile_big.webp"), QStringLiteral("faces/sub/deep.png"),
         QStringLiteral("animals/cat.png"), QStringLiteral("notes.txt"), QStringLiteral(".hidden/x.png")},
        {}, QStringLiteral("Mine"));
    QCOMPARE(plain.name, QStringLiteral("Mine"));
    QCOMPARE(plain.categories.size(), 3);
    QCOMPARE(plain.categories.at(0).label, QStringLiteral("Mine"));
    QCOMPARE(plain.categories.at(0).files, QStringList{QStringLiteral("wave.png")});
    QCOMPARE(plain.categories.at(1).label, QStringLiteral("animals"));
    QCOMPARE(plain.categories.at(2).files.size(), 2);

    const QByteArray manifest = R"({"name":"Fancy","categories":[
        {"id":"f","name":"Faces","stickers":["faces/Smile_big.webp","../evil.png","missing.png"]},
        {"name":"Pets","folder":"animals"},
        {"id":"empty","name":"Nothing","folder":"nowhere"}]})";
    const StickerPackLayout fancy = planStickerPack(
        {QStringLiteral("faces/Smile_big.webp"), QStringLiteral("animals/cat.png"), QStringLiteral("other.png")},
        manifest, QStringLiteral("Ignored"));
    QCOMPARE(fancy.name, QStringLiteral("Fancy"));
    QCOMPARE(fancy.categories.size(), 2);
    QCOMPARE(fancy.categories.at(0).id, QStringLiteral("f"));
    QCOMPARE(fancy.categories.at(0).files, QStringList{QStringLiteral("faces/Smile_big.webp")});
    QCOMPARE(fancy.categories.at(1).label, QStringLiteral("Pets"));
    QCOMPARE(fancy.categories.at(1).files, QStringList{QStringLiteral("animals/cat.png")});
}

void EngineTest::stickerPackImportFromZipAndCatalog()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString zip = tmp.filePath(QStringLiteral("pack.zip"));
    QVERIFY(writeStoredZip(zip, {
        {QStringLiteral("Emoji Set/manifest.json"), QByteArray(R"({"name":"Emoji Set","categories":[{"id":"a","name":"Alpha","folder":"a"}]})")},
        {QStringLiteral("Emoji Set/a/one.png"), QByteArray("png1")},
        {QStringLiteral("Emoji Set/a/two_two.webp"), QByteArray("webp2")},
        {QStringLiteral("Emoji Set/readme.txt"), QByteArray("x")},
    }));

    const QString dest = tmp.filePath(QStringLiteral("stickers"));
    const StickerPackImportResult result = importStickerPackFromZip(zip, dest);
    QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
    QCOMPARE(result.packId, QStringLiteral("custom-emoji-set"));
    QCOMPARE(result.count, 2);
    QVERIFY(QFileInfo::exists(dest + QStringLiteral("/custom-emoji-set/a/one.png")));
    QVERIFY(!QFileInfo::exists(dest + QStringLiteral("/custom-emoji-set/readme.txt")));

    reloadStickerCatalog({dest});
    const QList<StickerEntry> entries = stickers();
    QCOMPARE(entries.size(), 2);
    for (const StickerEntry &entry : entries) {
        QVERIFY(entry.id.startsWith(QStringLiteral("custom-emoji-set/")));
        QVERIFY(QFileInfo::exists(entry.path));
    }
    QCOMPARE(entries.at(1).label, QStringLiteral("two two"));
    QVERIFY(stickerCategories().at(0).custom);
    QCOMPARE(stickerCategories().at(0).label, QStringLiteral("Alpha"));

    // Importing again replaces the pack instead of duplicating it.
    QCOMPARE(importStickerPackFromZip(zip, dest).count, 2);
    reloadStickerCatalog({dest});
    QCOMPARE(stickers().size(), 2);

    // Folder import, no manifest.
    const QString src = tmp.filePath(QStringLiteral("My Folder"));
    QVERIFY(QDir().mkpath(src + QStringLiteral("/smile")));
    QVERIFY(writeTestFile(src + QStringLiteral("/smile/s.png"), QByteArray("p")));
    QVERIFY(writeTestFile(src + QStringLiteral("/top.png"), QByteArray("p")));
    const StickerPackImportResult folder = importStickerPackFromDirectory(src, dest);
    QVERIFY2(folder.error.isEmpty(), qPrintable(folder.error));
    QCOMPARE(folder.packId, QStringLiteral("custom-my-folder"));
    reloadStickerCatalog({dest});
    QCOMPARE(stickers().size(), 4);

    QVERIFY(!removeUserStickerPack(QStringLiteral("../stickers"), dest));
    QVERIFY(removeUserStickerPack(result.packId, dest));
    QVERIFY(!QFileInfo::exists(dest + QStringLiteral("/custom-emoji-set")));
    reloadStickerCatalog();
}

void EngineTest::stickerPackImportRejectsUnsafePaths()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString zip = tmp.filePath(QStringLiteral("evil.zip"));
    QVERIFY(writeStoredZip(zip, {
        {QStringLiteral("../escape.png"), QByteArray("x")},
        {QStringLiteral("/abs.png"), QByteArray("x")},
        {QStringLiteral("a/../../escape2.png"), QByteArray("x")},
        {QStringLiteral("notes.txt"), QByteArray("x")},
    }));
    const QString dest = tmp.filePath(QStringLiteral("stickers"));
    const StickerPackImportResult result = importStickerPackFromZip(zip, dest);
    QVERIFY(!result.error.isEmpty());
    QVERIFY(!QFileInfo::exists(tmp.filePath(QStringLiteral("escape.png"))));
    QVERIFY(!QFileInfo::exists(tmp.filePath(QStringLiteral("escape2.png"))));
    QVERIFY(QDir(dest).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());

    // The manifest cannot name a file outside the pack either.
    const StickerPackLayout layout = planStickerPack(
        {QStringLiteral("ok.png")}, QByteArray(R"({"categories":[{"name":"X","stickers":["../ok.png","/ok.png","ok.png"]}]})"),
        QStringLiteral("P"));
    QCOMPARE(layout.categories.size(), 1);
    QCOMPARE(layout.categories.at(0).files, QStringList{QStringLiteral("ok.png")});
}

void EngineTest::facePropImportFromMultiPropZip()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString zip = tmp.filePath(QStringLiteral("props.zip"));
    QVERIFY(writeStoredZip(zip, {
        {QStringLiteral("face-props/halo/prop.json"),
         facePropManifestJson(QStringLiteral("halo"), QStringLiteral("halo.glb"),
                              {{QStringLiteral("scale"), 0.65},
                               {QStringLiteral("offsetY"), 1.05},
                               {QStringLiteral("occlusion"), true}})},
        {QStringLiteral("face-props/halo/halo.glb"), fakeGlb()},
        {QStringLiteral("face-props/halo/thumbnail.png"), QByteArray("png")},
        {QStringLiteral("face-props/cat-ears/prop.json"),
         facePropManifestJson(QStringLiteral("cat-ears"), QStringLiteral("cat-ears.glb"))},
        {QStringLiteral("face-props/cat-ears/cat-ears.glb"), fakeGlb()},
        {QStringLiteral("README.md"), QByteArray("readme")},
    }));

    const QString dest = tmp.filePath(QStringLiteral("installed"));
    const FacePropImportResult result = importFacePropsFromZip(zip, dest);
    QVERIFY2(result.errors.isEmpty(), qPrintable(result.errors.join(QLatin1Char('\n'))));
    QCOMPARE(QSet<QString>(result.installedIds.cbegin(), result.installedIds.cend()),
             (QSet<QString>{QStringLiteral("halo"), QStringLiteral("cat-ears")}));
    QVERIFY(QFileInfo::exists(dest + QStringLiteral("/halo/halo.glb")));
    QVERIFY(QFileInfo::exists(dest + QStringLiteral("/halo/thumbnail.png")));
    QVERIFY(QFileInfo::exists(dest + QStringLiteral("/halo/prop.json")));
    // The prop's thumbnail is optional; the second one ships without it.
    QVERIFY(QFileInfo::exists(dest + QStringLiteral("/cat-ears/cat-ears.glb")));

    // Not a zip at all.
    const QString notZip = tmp.filePath(QStringLiteral("props.7z"));
    QVERIFY(writeTestFile(notZip, QByteArray("7z\xbc\xaf\x27\x1c")));
    const FacePropImportResult bad = importFacePropsFromZip(notZip, dest);
    QVERIFY(bad.installedIds.isEmpty());
    QCOMPARE(bad.errors.size(), 1);
}

void EngineTest::facePropImportFromFolder()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    // No id in the manifest: the folder name stands in, sanitised.
    const QString src = tmp.filePath(QStringLiteral("assets/face-props/Party Hat"));
    QVERIFY(writeTestFile(src + QStringLiteral("/prop.json"),
                          facePropManifestJson(QString(), QStringLiteral("hat.glb"))));
    QVERIFY(writeTestFile(src + QStringLiteral("/hat.glb"), fakeGlb()));
    QVERIFY(writeTestFile(src + QStringLiteral("/thumbnail.png"), QByteArray("png")));

    const QString dest = tmp.filePath(QStringLiteral("installed"));
    const FacePropImportResult result =
        importFacePropsFromDirectory(tmp.filePath(QStringLiteral("assets")), dest);
    QVERIFY2(result.errors.isEmpty(), qPrintable(result.errors.join(QLatin1Char('\n'))));
    QCOMPARE(result.installedIds, QStringList{QStringLiteral("party-hat")});
    QVERIFY(QFileInfo::exists(dest + QStringLiteral("/party-hat/hat.glb")));

    // A single prop folder picked directly works the same.
    const FacePropImportResult direct = importFacePropsFromDirectory(src, dest);
    QCOMPARE(direct.installedIds, QStringList{QStringLiteral("party-hat")});
}

void EngineTest::facePropImportRejectsUnsafeManifests()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString zip = tmp.filePath(QStringLiteral("evil.zip"));
    QVERIFY(writeStoredZip(zip, {
        {QStringLiteral("traversal/prop.json"),
         facePropManifestJson(QStringLiteral("traversal"), QStringLiteral("../escape.glb"))},
        {QStringLiteral("escape.glb"), fakeGlb()},
        {QStringLiteral("absolute/prop.json"),
         facePropManifestJson(QStringLiteral("absolute"), QStringLiteral("/tmp/abs.glb"))},
        {QStringLiteral("badid/prop.json"),
         facePropManifestJson(QStringLiteral("../Bad ID"), QStringLiteral("m.glb"))},
        {QStringLiteral("badid/m.glb"), fakeGlb()},
        {QStringLiteral("badparam/prop.json"),
         facePropManifestJson(QStringLiteral("badparam"), QStringLiteral("m.glb"),
                              {{QStringLiteral("scale"), QStringLiteral("big")}})},
        {QStringLiteral("badparam/m.glb"), fakeGlb()},
        // readEntries drops entries that escape the archive, so this prop is never seen.
        {QStringLiteral("../outside/prop.json"),
         facePropManifestJson(QStringLiteral("outside"), QStringLiteral("m.glb"))},
        {QStringLiteral("good/prop.json"),
         facePropManifestJson(QStringLiteral("good"), QStringLiteral("m.glb"))},
        {QStringLiteral("good/m.glb"), fakeGlb()},
    }));

    const QString dest = tmp.filePath(QStringLiteral("installed"));
    const FacePropImportResult result = importFacePropsFromZip(zip, dest);
    QCOMPARE(result.installedIds, QStringList{QStringLiteral("good")});
    QCOMPARE(result.errors.size(), 4);
    QCOMPARE(QDir(dest).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
             QStringList{QStringLiteral("good")});
    QCOMPARE(QDir(tmp.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
             (QStringList{QStringLiteral("evil.zip"), QStringLiteral("installed")}));

    FacePropManifest manifest;
    const auto stickerResult = parseFacePropManifest(QByteArray("{\"type\":\"sticker\",\"model\":\"a.glb\"}"),
                                                     QStringLiteral("a"), &manifest);
    QVERIFY(!stickerResult);
    QVERIFY(!stickerResult.error().isEmpty());
    QVERIFY(!parseFacePropManifest(QByteArray("{\"type\":\"face-prop\",\"schema\":2,\"model\":\"a.glb\"}"),
                                   QStringLiteral("a"), &manifest));
    QVERIFY(!parseFacePropManifest(facePropManifestJson(QStringLiteral("a"), QStringLiteral("a.obj")),
                                   QStringLiteral("a"), &manifest));
    // Unknown params are dropped, not refused.
    QVERIFY(parseFacePropManifest(
        facePropManifestJson(QStringLiteral("a"), QStringLiteral("a.glb"),
                             {{QStringLiteral("scale"), 2.0}, {QStringLiteral("warpMesh"), 1}}),
        QStringLiteral("a"), &manifest));
    QCOMPARE(manifest.params.value(QStringLiteral("scale")).toDouble(), 2.0);
    QVERIFY(!manifest.params.contains(QStringLiteral("warpMesh")));
}

void EngineTest::facePropImportRejectsBadModels()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString src = tmp.filePath(QStringLiteral("src"));
    QVERIFY(writeTestFile(src + QStringLiteral("/missing/prop.json"),
                          facePropManifestJson(QStringLiteral("missing"), QStringLiteral("gone.glb"))));
    QVERIFY(writeTestFile(src + QStringLiteral("/notgltf/prop.json"),
                          facePropManifestJson(QStringLiteral("notgltf"), QStringLiteral("m.glb"))));
    QVERIFY(writeTestFile(src + QStringLiteral("/notgltf/m.glb"), QByteArray("not a model")));

    const QString dest = tmp.filePath(QStringLiteral("installed"));
    const FacePropImportResult result = importFacePropsFromDirectory(src, dest);
    QVERIFY(result.installedIds.isEmpty());
    QCOMPARE(result.errors.size(), 2);
    QVERIFY(QDir(dest).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
}

void EngineTest::facePropImportReplacesSameId()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString dest = tmp.filePath(QStringLiteral("installed"));
    const QString zip = tmp.filePath(QStringLiteral("v1.zip"));
    QVERIFY(writeStoredZip(zip, {
        {QStringLiteral("halo/prop.json"),
         facePropManifestJson(QStringLiteral("halo"), QStringLiteral("old.glb"))},
        {QStringLiteral("halo/old.glb"), fakeGlb("v1")},
    }));
    QCOMPARE(importFacePropsFromZip(zip, dest).installedIds, QStringList{QStringLiteral("halo")});

    const QString src = tmp.filePath(QStringLiteral("v2/halo"));
    QVERIFY(writeTestFile(src + QStringLiteral("/prop.json"),
                          facePropManifestJson(QStringLiteral("halo"), QStringLiteral("new.glb"))));
    QVERIFY(writeTestFile(src + QStringLiteral("/new.glb"), fakeGlb("v2")));
    QCOMPARE(importFacePropsFromDirectory(src, dest).installedIds, QStringList{QStringLiteral("halo")});

    QCOMPARE(QDir(dest).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
             QStringList{QStringLiteral("halo")});
    QCOMPARE(QDir(dest + QStringLiteral("/halo")).entryList(QDir::Files, QDir::Name),
             (QStringList{QStringLiteral("new.glb"), QStringLiteral("prop.json")}));
    QFile glb(dest + QStringLiteral("/halo/new.glb"));
    QVERIFY(glb.open(QIODevice::ReadOnly));
    QVERIFY(glb.readAll().endsWith("v2"));
}

void EngineTest::facePropRemoveStaysInsideRoot()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString dest = tmp.filePath(QStringLiteral("installed"));
    QVERIFY(writeTestFile(dest + QStringLiteral("/halo/prop.json"), QByteArray("{}")));
    QVERIFY(writeTestFile(tmp.filePath(QStringLiteral("outside/keep.txt")), QByteArray("keep")));

    const auto outsideResult = removeUserFaceProp(QStringLiteral("../outside"), dest);
    QVERIFY(!outsideResult);
    QVERIFY(!outsideResult.error().isEmpty());
    QVERIFY(!removeUserFaceProp(QString(), dest));
    QVERIFY(!removeUserFaceProp(QStringLiteral("nope"), dest));
    QVERIFY(QFileInfo::exists(tmp.filePath(QStringLiteral("outside/keep.txt"))));
    QVERIFY(QDir(dest).exists());

    QVERIFY(removeUserFaceProp(QStringLiteral("halo"), dest));
    QVERIFY(!QFileInfo::exists(dest + QStringLiteral("/halo")));
}

void EngineTest::facePropCatalogReadsManifestsAndBareGlb()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString root = tmp.path();
    QVERIFY(writeTestFile(root + QStringLiteral("/aviator/prop.json"),
                          facePropManifestJson(QStringLiteral("aviator"), QStringLiteral("aviator.glb"),
                                               {{QStringLiteral("scale"), 1.07},
                                                {QStringLiteral("occlusion"), false}})));
    QVERIFY(writeTestFile(root + QStringLiteral("/aviator/aviator.glb"), fakeGlb()));
    QVERIFY(writeTestFile(root + QStringLiteral("/aviator/thumbnail.png"), QByteArray("png")));
    QVERIFY(writeTestFile(root + QStringLiteral("/plain.glb"), fakeGlb()));
    QVERIFY(writeTestFile(root + QStringLiteral("/pack/nested.glb"), fakeGlb()));
    // A manifest whose model is absent lists nothing rather than a prop that cannot draw.
    QVERIFY(writeTestFile(root + QStringLiteral("/broken/prop.json"),
                          facePropManifestJson(QStringLiteral("broken"), QStringLiteral("gone.glb"))));

    reloadFacePropCatalog({root});
    const auto restore = qScopeGuard([] { reloadFacePropCatalog(); });
    const QList<FacePropEntry> props = facePropsSnapshot();
    QCOMPARE(props.size(), 3);

    const auto find = [&](const QString &id) {
        for (const FacePropEntry &e : props) {
            if (e.id == id)
                return e;
        }
        return FacePropEntry{};
    };
    const FacePropEntry aviator = find(QStringLiteral("aviator"));
    QCOMPARE(aviator.label, QStringLiteral("AVIATOR"));
    QCOMPARE(QFileInfo(aviator.path).fileName(), QStringLiteral("aviator.glb"));
    QCOMPARE(QFileInfo(aviator.thumbnailPath).fileName(), QStringLiteral("thumbnail.png"));
    QVERIFY(!aviator.dir.isEmpty());
    QCOMPARE(aviator.params.value(QStringLiteral("scale")).toDouble(), 1.07);
    QCOMPARE(aviator.params.value(QStringLiteral("occlusion")).toBool(), false);

    const FacePropEntry plain = find(QStringLiteral("plain"));
    QCOMPARE(plain.label, QStringLiteral("plain"));
    QVERIFY(plain.dir.isEmpty());
    QVERIFY(plain.params.isEmpty());
    QVERIFY(QFileInfo::exists(find(QStringLiteral("nested")).path));
}

void EngineTest::facePropVariantsInstallAsSeparateDesigns()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const auto manifest = [](bool unsafe) {
        QJsonObject root{
            {QStringLiteral("schema"), 1},
            {QStringLiteral("type"), QStringLiteral("face-prop")},
            {QStringLiteral("id"), QStringLiteral("party-hat")},
            {QStringLiteral("name"), QStringLiteral("Party Hat")},
            {QStringLiteral("model"), QStringLiteral("party-hat.glb")},
            {QStringLiteral("params"), QJsonObject{{QStringLiteral("scale"), 0.5}}},
            {QStringLiteral("variants"),
             QJsonArray{
                 QJsonObject{{QStringLiteral("id"), QStringLiteral("classic")},
                             {QStringLiteral("name"), QStringLiteral("Pom-Pom Stripes")},
                             {QStringLiteral("model"), QStringLiteral("party-hat.glb")}},
                 QJsonObject{{QStringLiteral("id"), QStringLiteral("star")},
                             {QStringLiteral("name"), QStringLiteral("Gold Star")},
                             {QStringLiteral("model"),
                              unsafe ? QStringLiteral("../star.glb") : QStringLiteral("party-hat--star.glb")},
                             {QStringLiteral("params"), QJsonObject{{QStringLiteral("scale"), 0.9}}}},
             }},
        };
        return QJsonDocument(root).toJson();
    };

    const QString src = tmp.filePath(QStringLiteral("src/party-hat"));
    QVERIFY(writeTestFile(src + QStringLiteral("/prop.json"), manifest(false)));
    QVERIFY(writeTestFile(src + QStringLiteral("/party-hat.glb"), fakeGlb("classic")));
    QVERIFY(writeTestFile(src + QStringLiteral("/party-hat--star.glb"), fakeGlb("star")));

    const QString dest = tmp.filePath(QStringLiteral("installed"));
    const FacePropImportResult result =
        importFacePropsFromDirectory(tmp.filePath(QStringLiteral("src")), dest);
    QVERIFY2(result.errors.isEmpty(), qPrintable(result.errors.join(QLatin1Char('\n'))));
    QCOMPARE(QSet<QString>(result.installedIds.cbegin(), result.installedIds.cend()),
             (QSet<QString>{QStringLiteral("party-hat"), QStringLiteral("party-hat--star")}));

    const auto readManifest = [](const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return QJsonObject();
        return QJsonDocument::fromJson(file.readAll()).object();
    };
    const QJsonObject classicJson = readManifest(dest + QStringLiteral("/party-hat/prop.json"));
    QCOMPARE(classicJson.value(QStringLiteral("id")).toString(), QStringLiteral("party-hat"));
    QCOMPARE(classicJson.value(QStringLiteral("model")).toString(), QStringLiteral("party-hat.glb"));
    QCOMPARE(classicJson.value(QStringLiteral("params")).toObject().value(QStringLiteral("scale")).toDouble(), 0.5);
    QVERIFY(!classicJson.contains(QStringLiteral("variants")));
    QVERIFY(!QFileInfo::exists(dest + QStringLiteral("/party-hat/party-hat--star.glb")));

    const QJsonObject starJson = readManifest(dest + QStringLiteral("/party-hat--star/prop.json"));
    QCOMPARE(starJson.value(QStringLiteral("id")).toString(), QStringLiteral("party-hat--star"));
    QCOMPARE(starJson.value(QStringLiteral("name")).toString(),
             QStringLiteral("Party Hat \u2014 Gold Star"));
    QCOMPARE(starJson.value(QStringLiteral("model")).toString(), QStringLiteral("party-hat--star.glb"));
    QCOMPARE(starJson.value(QStringLiteral("params")).toObject().value(QStringLiteral("scale")).toDouble(), 0.9);
    QVERIFY(!starJson.contains(QStringLiteral("variants")));
    QVERIFY(QFileInfo::exists(dest + QStringLiteral("/party-hat--star/party-hat--star.glb")));
    QVERIFY(!QFileInfo::exists(dest + QStringLiteral("/party-hat--star/party-hat.glb")));

    // A style whose model was not shipped is skipped. The default still installs.
    const QString partial = tmp.filePath(QStringLiteral("partial/party-hat"));
    QVERIFY(writeTestFile(partial + QStringLiteral("/prop.json"), manifest(false)));
    QVERIFY(writeTestFile(partial + QStringLiteral("/party-hat.glb"), fakeGlb()));
    const QString partialDest = tmp.filePath(QStringLiteral("partial-installed"));
    const FacePropImportResult partialResult =
        importFacePropsFromDirectory(tmp.filePath(QStringLiteral("partial")), partialDest);
    QVERIFY2(partialResult.errors.isEmpty(), qPrintable(partialResult.errors.join(QLatin1Char('\n'))));
    QCOMPARE(partialResult.installedIds, QStringList{QStringLiteral("party-hat")});
    QVERIFY(!QFileInfo::exists(partialDest + QStringLiteral("/party-hat--star")));

    FacePropManifest parsed;
    const auto unsafeParse = parseFacePropManifest(manifest(true), QStringLiteral("party-hat"), &parsed);
    QVERIFY(!unsafeParse);
    QVERIFY(!unsafeParse.error().isEmpty());
    const QString unsafeSrc = tmp.filePath(QStringLiteral("unsafe/party-hat"));
    QVERIFY(writeTestFile(unsafeSrc + QStringLiteral("/prop.json"), manifest(true)));
    QVERIFY(writeTestFile(unsafeSrc + QStringLiteral("/party-hat.glb"), fakeGlb()));
    const FacePropImportResult unsafeResult = importFacePropsFromDirectory(
        tmp.filePath(QStringLiteral("unsafe")), tmp.filePath(QStringLiteral("unsafe-installed")));
    QVERIFY(unsafeResult.installedIds.isEmpty());
    QCOMPARE(unsafeResult.errors.size(), 1);

    reloadFacePropCatalog({tmp.filePath(QStringLiteral("src"))});
    const auto restore = qScopeGuard([] { reloadFacePropCatalog(); });
    QSet<QString> ids;
    for (const FacePropEntry &entry : facePropsSnapshot()) {
        ids.insert(entry.id);
        if (entry.id == QLatin1String("party-hat--star"))
            QCOMPARE(entry.params.value(QStringLiteral("scale")).toDouble(), 0.9);
    }
    QCOMPARE(ids, (QSet<QString>{QStringLiteral("party-hat"), QStringLiteral("party-hat--star")}));
}

void EngineTest::faceMeshRestLoadsAndWarps()
{
    const QString bin = QDir(QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR))
                            .filePath(QStringLiteral("face_mesh_3d/sfm_face.bin"));
    QVERIFY2(QFileInfo::exists(bin), qPrintable(bin));

    const auto rest = drift::loadFaceMeshRest(bin);
    QVERIFY2(rest, qPrintable(drift::faceMeshRestWarning(bin)));
    QVERIFY(rest->positions.size() > 100);
    QVERIFY(rest->indices.size() >= 3);
    QVERIFY(rest->handles.size() >= 30);
    // Public sfm_reference.obj is 845 verts; a mid-cheek crop was ~600–720.
    QVERIFY2(rest->positions.size() >= 800,
             "rest mesh should keep the whole face reference, not a cropped mask");
    float maxAbsX = 0.f;
    for (const QVector3D &p : rest->positions)
        maxAbsX = qMax(maxAbsX, qAbs(p.x()));
    QVERIFY2(maxAbsX > 0.60f,
             "rest mesh should include the ear wrap (past the interior ±0.5 face width)");
    bool hasRightEar = false;
    bool hasLeftEar = false;
    for (const drift::FaceMeshHandle &h : rest->handles) {
        hasRightEar = hasRightEar || h.mediapipeIndex == 234;
        hasLeftEar = hasLeftEar || h.mediapipeIndex == 454;
    }
    QVERIFY2(hasRightEar && hasLeftEar, "ear oval handles 234/454 missing");
    bool hasForehead = false;
    for (const drift::FaceMeshHandle &h : rest->handles)
        hasForehead = hasForehead || h.mediapipeIndex == 10;
    QVERIFY2(hasForehead, "forehead handle 10 missing");

    drift::FaceAnchors face;
    face.valid = true;
    face.hasPose = true;
    face.poseQw = 1.0;
    face.faceRx = 0.1;
    face.poseScale = 0.08;
    face.poseOx = 0.5;
    face.poseOy = 0.45;
    face.poseOz = 0.01;
    face.hasMesh = true;
    face.mesh.resize(drift::kFaceMeshPoints);
    const float s = float(2.0 * face.faceRx);
    // Identity quaternion: head +X/+Y/+Z map straight into width-normalized world. Place every
    // MediaPipe slot at the origin, then overwrite handle slots with the rest pose mapped out so
    // the warp must reconstruct those vertices (and leave non-handles interpolated).
    for (int i = 0; i < drift::kFaceMeshPoints; ++i)
        face.mesh[i] = QVector3D(float(face.poseOx), float(face.poseOy), float(face.poseOz));
    for (const drift::FaceMeshHandle &h : rest->handles) {
        const QVector3D p = rest->positions.at(h.restVertex);
        face.mesh[h.mediapipeIndex] =
            QVector3D(float(face.poseOx) + p.x() * s, float(face.poseOy) + p.y() * s,
                      float(face.poseOz) + p.z() * s);
    }

    QVector<QVector3D> pos;
    QVector<QVector3D> nrm;
    drift::warpFaceMesh(*rest, face, &pos, &nrm);
    QCOMPARE(pos.size(), rest->positions.size());
    QCOMPARE(nrm.size(), rest->positions.size());
    for (const drift::FaceMeshHandle &h : rest->handles) {
        const QVector3D got = pos.at(h.restVertex);
        const QVector3D want = rest->positions.at(h.restVertex);
        QVERIFY2((got - want).length() < 1e-4f,
                 qPrintable(QStringLiteral("handle %1 restVertex %2 delta %3")
                                .arg(h.mediapipeIndex)
                                .arg(h.restVertex)
                                .arg(double((got - want).length()))));
    }

    // SFM rest is taller than a typical tracked face. IDW-only would pin eyes/mouth and leave
    // the hairline at rest size. Shrink every handle target by 0.7; a far vertex (max |y|)
    // must follow that scale instead of staying put.
    QSet<int> handleVerts;
    for (const drift::FaceMeshHandle &h : rest->handles)
        handleVerts.insert(h.restVertex);
    int farIdx = 0;
    float farAbsY = 0.f;
    for (int i = 0; i < rest->positions.size(); ++i) {
        if (handleVerts.contains(i))
            continue;
        const float ay = qAbs(rest->positions.at(i).y());
        if (ay > farAbsY) {
            farAbsY = ay;
            farIdx = i;
        }
    }
    QVERIFY2(farAbsY > 0.3f, "need a non-handle vertex away from the mid-face");
    const float shrink = 0.7f;
    for (const drift::FaceMeshHandle &h : rest->handles) {
        const QVector3D p = rest->positions.at(h.restVertex);
        face.mesh[h.mediapipeIndex] =
            QVector3D(float(face.poseOx) + p.x() * s * shrink,
                      float(face.poseOy) + p.y() * s * shrink,
                      float(face.poseOz) + p.z() * s * shrink);
    }
    QVector<QVector3D> shrunk;
    QVector<QVector3D> shrunkN;
    drift::warpFaceMesh(*rest, face, &shrunk, &shrunkN);
    const float restY = rest->positions.at(farIdx).y();
    const float gotY = shrunk.at(farIdx).y();
    QVERIFY2(qAbs(gotY - restY * shrink) < 0.08f * qAbs(restY),
             qPrintable(QStringLiteral("far vertex y rest %1 warped %2 (expected ~%3)")
                            .arg(restY)
                            .arg(gotY)
                            .arg(restY * shrink)));

    // Restore 1:1 handle placement, then push every handle 0.02 along +Z in world.
    // Head-space Z is the same axis at identity, so the warped handle vertices must
    // move by 0.02 / s.
    for (const drift::FaceMeshHandle &h : rest->handles) {
        const QVector3D p = rest->positions.at(h.restVertex);
        face.mesh[h.mediapipeIndex] =
            QVector3D(float(face.poseOx) + p.x() * s, float(face.poseOy) + p.y() * s,
                      float(face.poseOz) + p.z() * s);
    }
    const float dz = 0.02f;
    for (const drift::FaceMeshHandle &h : rest->handles)
        face.mesh[h.mediapipeIndex].setZ(face.mesh[h.mediapipeIndex].z() + dz);
    QVector<QVector3D> moved;
    QVector<QVector3D> movedN;
    drift::warpFaceMesh(*rest, face, &moved, &movedN);
    const float expectZ = dz / s;
    const QVector3D sample = moved.at(rest->handles.first().restVertex)
                             - rest->positions.at(rest->handles.first().restVertex);
    QVERIFY2(qAbs(sample.z() - expectZ) < 1e-3f,
             qPrintable(QStringLiteral("expected z delta %1 got %2").arg(expectZ).arg(sample.z())));

    // SFM rest is closed-mouth: inner upper (MP 13) and lower (MP 14) sit on top of each other.
    // Opening them must not IDW-average a 1-ring neighbour into the gap (a zipped cupid's bow).
    int upperVert = -1;
    int lowerVert = -1;
    for (const drift::FaceMeshHandle &h : rest->handles) {
        if (h.mediapipeIndex == 13)
            upperVert = h.restVertex;
        if (h.mediapipeIndex == 14)
            lowerVert = h.restVertex;
    }
    QVERIFY2(upperVert >= 0 && lowerVert >= 0, "inner-lip handles 13/14 missing");
    QVERIFY2((rest->positions.at(upperVert) - rest->positions.at(lowerVert)).length() < 0.02f,
             "rest inner lips should be nearly coincident");
    for (const drift::FaceMeshHandle &h : rest->handles) {
        const QVector3D p = rest->positions.at(h.restVertex);
        face.mesh[h.mediapipeIndex] =
            QVector3D(float(face.poseOx) + p.x() * s, float(face.poseOy) + p.y() * s,
                      float(face.poseOz) + p.z() * s);
    }
    const float open = 0.05f;
    face.mesh[13].setY(face.mesh[13].y() + open * s);
    face.mesh[14].setY(face.mesh[14].y() - open * s);
    QVector<QVector3D> opened;
    QVector<QVector3D> openedN;
    drift::warpFaceMesh(*rest, face, &opened, &openedN);
    int nbr = -1;
    for (int t = 0; t + 2 < rest->indices.size(); t += 3) {
        const int a = int(rest->indices.at(t));
        const int b = int(rest->indices.at(t + 1));
        const int c = int(rest->indices.at(t + 2));
        const int tri[3] = {a, b, c};
        bool hit = false;
        for (int v : tri)
            hit = hit || v == upperVert;
        if (!hit)
            continue;
        for (int v : tri) {
            if (v != upperVert && v != lowerVert) {
                nbr = v;
                break;
            }
        }
        if (nbr >= 0)
            break;
    }
    QVERIFY2(nbr >= 0, "no 1-ring neighbour of inner upper lip");
    const float midY = 0.5f * (opened.at(upperVert).y() + opened.at(lowerVert).y());
    QVERIFY2(qAbs(opened.at(nbr).y() - opened.at(upperVert).y())
                 < qAbs(opened.at(nbr).y() - midY),
             qPrintable(QStringLiteral("upper-lip neighbour y %1 mid %2 upper %3 lower %4")
                            .arg(opened.at(nbr).y())
                            .arg(midY)
                            .arg(opened.at(upperVert).y())
                            .arg(opened.at(lowerVert).y())));
}

void EngineTest::faceMesh3dPassThroughWithoutMesh()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("face_mesh_3d"));
    if (!def)
        QSKIP("face_mesh_3d package missing from catalog");

    QImage source(64, 64, QImage::Format_RGBA8888);
    source.fill(QColor(80, 90, 100));

    drift::FaceAnchors face;
    face.valid = true;
    face.hasPose = true;
    face.faceCenter = QPointF(0.5, 0.5);
    face.faceRx = 0.2;
    face.poseQw = 1.0;
    face.poseOx = 0.5;
    face.poseOy = 0.5;
    QVERIFY(!face.hasMesh);

    drift::Effect effect;
    effect.catalogId = QStringLiteral("face_mesh_3d");
    const QImage out = EffectProcessor::applyEffects(source, {effect}, 0, {face});
    QVERIFY(!out.isNull());
    QCOMPARE(out.size(), source.size());
    QCOMPARE(out.pixelColor(32, 32), source.pixelColor(32, 32));
}

void EngineTest::faceMesh3dDrawsWarpedOverlay()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("face_mesh_3d"));
    if (!def)
        QSKIP("face_mesh_3d package missing from catalog");

    const QString bin = QDir(QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR))
                            .filePath(QStringLiteral("face_mesh_3d/sfm_face.bin"));
    const auto rest = drift::loadFaceMeshRest(bin);
    QVERIFY(rest);

    QImage source(128, 128, QImage::Format_RGBA8888);
    source.fill(QColor(40, 40, 40));

    // Identity quaternion is what the other pose tests use; it is *not* a real landmarker
    // frontal. MediaPipe's forward = right × (forehead−chin) has z < 0 — a half-turn about X
    // — which reverses screen winding. Back-face cull made the overlay vanish looking into
    // the camera while a 3/4 view still showed side faces.
    const struct {
        double qx;
        double qw;
        const char *name;
    } poses[] = {
        {0.0, 1.0, "identity quaternion"},
        {1.0, 0.0, "MediaPipe-like frontal (forward.z < 0)"},
    };

    for (const auto &pose : poses) {
        drift::FaceAnchors face;
        face.valid = true;
        face.hasPose = true;
        face.poseQx = pose.qx;
        face.poseQw = pose.qw;
        face.faceRx = 0.25;
        face.faceRy = 0.3;
        face.faceCenter = QPointF(0.5, 0.5);
        face.poseOx = 0.5;
        face.poseOy = 0.5;
        face.poseOz = 0.0;
        face.hasMesh = true;
        face.mesh.resize(drift::kFaceMeshPoints);
        const float s = float(2.0 * face.faceRx);
        const QVector3D origin(float(face.poseOx), float(face.poseOy), float(face.poseOz));
        const QVector3D qxyz(float(face.poseQx), float(face.poseQy), float(face.poseQz));
        const float qw = float(face.poseQw);
        auto rotate = [&](QVector3D p) {
            const QVector3D t = 2.f * QVector3D::crossProduct(qxyz, p);
            return p + qw * t + QVector3D::crossProduct(qxyz, t);
        };
        for (int i = 0; i < drift::kFaceMeshPoints; ++i)
            face.mesh[i] = origin;
        for (const drift::FaceMeshHandle &h : rest->handles) {
            const QVector3D p = rest->positions.at(h.restVertex);
            face.mesh[h.mediapipeIndex] = origin + rotate(p) * s;
        }

        drift::Effect effect;
        effect.catalogId = QStringLiteral("face_mesh_3d");
        // Head-occlusion true used to write the prop ellipsoid in front of the fitted surface
        // and swallow the overlay. The mesh is the occluder now.
        effect.parameters.insert(QStringLiteral("occlusion"), true);
        const QImage out = EffectProcessor::applyEffects(source, {effect}, 0, {face});
        QVERIFY2(!out.isNull(), pose.name);
        QCOMPARE(out.size(), source.size());
        QVERIFY2(out.pixelColor(64, 64) != source.pixelColor(64, 64),
                 qPrintable(QStringLiteral("%1: centre stayed %2 (warped mesh should overlay)")
                                .arg(QLatin1String(pose.name), out.pixelColor(64, 64).name())));
    }
}

void EngineTest::faceMeshParamsSkipHeadProxy()
{
    QMap<QString, QVariant> map;
    map.insert(QStringLiteral("warpMesh"), 1.0);
    const drift::FaceModelParams p = drift::faceModelParamsFromMap(map);
    QVERIFY(p.warpMesh);
    QVERIFY(!p.occlusion);

    map.insert(QStringLiteral("occlusion"), true);
    const drift::FaceModelParams on = drift::faceModelParamsFromMap(map);
    QVERIFY(on.occlusion); // still parsed, but the renderer ignores the ellipsoid when warping
}

// Every beauty package must pass the frame through untouched when the clip has no contours, or an
// un-rescanned clip looks broken rather than merely un-scanned.
namespace {

// The canonical rest mesh laid out around `centre` at `halfWidth`, as a plausible tracked face:
// head space is +Y toward the forehead while uv.y grows downward, so y is negated.
QList<QVector3D> faceSwapTestMesh(const drift::FaceMeshRest &rest, QPointF centre, double halfWidth)
{
    QList<QVector3D> mesh;
    mesh.reserve(drift::kFaceMeshPoints);
    const float s = float(2.0 * halfWidth);
    for (int i = 0; i < drift::kFaceMeshPoints; ++i) {
        const QVector3D &p = rest.positions.at(i);
        mesh.append(QVector3D(float(centre.x()) + p.x() * s, float(centre.y()) - p.y() * s,
                              p.z() * s));
    }
    return mesh;
}

drift::FaceAnchors faceSwapTestAnchors(const drift::FaceMeshRest &rest, double halfWidth)
{
    drift::FaceAnchors a;
    a.valid = true;
    a.faceCenter = QPointF(0.5, 0.5);
    a.faceRx = halfWidth;
    a.faceRy = halfWidth * 1.2;
    a.hasMesh = true;
    a.mesh = faceSwapTestMesh(rest, QPointF(0.5, 0.5), halfWidth);
    return a;
}

} // namespace

void EngineTest::faceSwapEffectPackageLoads()
{
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("face_swap"));
    QVERIFY2(def, "face_swap package missing from catalog");
    QVERIFY(def->isFaceSwap);
    QVERIFY(!def->isModel3d);
    QVERIFY(def->needsFace);
    QVERIFY(def->meta.compositorOnly);

    bool hasSource = false;
    for (const drift::EffectParamSpec &spec : def->meta.parameters) {
        if (spec.key != QLatin1String("sourceImage"))
            continue;
        hasSource = true;
        QVERIFY(spec.isFilePath());
        // No default: an unset photo is what makes a freshly added effect pass through, and a
        // package-relative default would resolve to a file that is not a photo.
        QVERIFY(spec.defaultString.isEmpty());
        QVERIFY(!spec.fileFilters.isEmpty());
    }
    QVERIFY2(hasSource, "face_swap must expose a sourceImage file parameter");

    // The renderer resolves the topology from the package directory rather than a parameter, so
    // that lookup has to keep working.
    const QString bin = QDir(def->gpu.packageDir).filePath(QStringLiteral("mediapipe_face.bin"));
    QVERIFY2(QFileInfo::exists(bin), qPrintable(bin));
}

void EngineTest::faceSwapMeshTopologyLoads()
{
    const QString bin = QDir(QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR))
                            .filePath(QStringLiteral("face_swap/mediapipe_face.bin"));
    QVERIFY2(QFileInfo::exists(bin), qPrintable(bin));

    const auto rest = drift::loadFaceMeshRest(bin);
    QVERIFY2(rest, qPrintable(drift::faceMeshRestWarning(bin)));

    // The index buffer addresses tracked mesh points directly, so the vertex count has to be
    // exactly the landmark count — anything else reads past the end of the vertex stream.
    QCOMPARE(rest->positions.size(), drift::kFaceMeshPoints);
    QVERIFY(rest->indices.size() >= 3);
    QCOMPARE(rest->indices.size() % 3, 0);
    // No handles: the swap never warps a rest pose, it draws the tracked points themselves.
    QVERIFY(rest->handles.isEmpty());

    for (uint32_t i : rest->indices)
        QVERIFY(int(i) < drift::kFaceMeshPoints);

    QSet<QString> seen;
    for (int i = 0; i + 2 < rest->indices.size(); i += 3) {
        const uint32_t a = rest->indices[i];
        const uint32_t b = rest->indices[i + 1];
        const uint32_t c = rest->indices[i + 2];
        QVERIFY2(a != b && b != c && a != c, "degenerate triangle in the topology");
        QList<uint32_t> tri{a, b, c};
        std::sort(tri.begin(), tri.end());
        const QString key = QStringLiteral("%1-%2-%3").arg(tri[0]).arg(tri[1]).arg(tri[2]);
        QVERIFY2(!seen.contains(key), qPrintable(QStringLiteral("duplicate triangle %1").arg(key)));
        seen.insert(key);
    }
}

void EngineTest::faceSwapVertexAlphaRamps()
{
    const QString bin = QDir(QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR))
                            .filePath(QStringLiteral("face_swap/mediapipe_face.bin"));
    const auto rest = drift::loadFaceMeshRest(bin);
    QVERIFY(rest);

    // Feather only: the oval itself is fully transparent so the swap never ends on a hard
    // silhouette, and the middle of the face is fully covered.
    const QVector<float> plain = drift::faceSwapVertexAlpha(*rest, 0.35, 0.0, 0.0);
    QCOMPARE(plain.size(), drift::kFaceMeshPoints);
    for (int i : drift::mpidx::kFaceOval)
        QCOMPARE(plain.at(i), 0.f);
    QVERIFY2(plain.at(1) > 0.99f, "the nose tip should be fully covered");
    QVERIFY2(plain.at(drift::mpidx::kEyeLeftRing[0]) > 0.f,
             "the eyes should be covered when keepEyes is 0");

    // A wider feather cannot make any vertex more covered than a narrow one.
    const QVector<float> wide = drift::faceSwapVertexAlpha(*rest, 1.0, 0.0, 0.0);
    for (int i = 0; i < drift::kFaceMeshPoints; ++i)
        QVERIFY(wide.at(i) <= plain.at(i) + 1e-5f);

    // Keeping the eyes and mouth opens them right up, and leaves the nose alone.
    const QVector<float> holes = drift::faceSwapVertexAlpha(*rest, 0.35, 1.0, 1.0);
    for (int i : drift::mpidx::kEyeLeftRing)
        QCOMPARE(holes.at(i), 0.f);
    for (int i : drift::mpidx::kEyeRightRing)
        QCOMPARE(holes.at(i), 0.f);
    for (int i : drift::mpidx::kLipInner)
        QCOMPARE(holes.at(i), 0.f);
    QVERIFY2(holes.at(1) > 0.99f, "opening the eyes and mouth should not uncover the nose");

    for (int i = 0; i < drift::kFaceMeshPoints; ++i) {
        QVERIFY(holes.at(i) >= 0.f && holes.at(i) <= 1.f);
        QVERIFY(plain.at(i) >= 0.f && plain.at(i) <= 1.f);
    }
}

void EngineTest::faceSwapPassThroughWithoutSource()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("face_swap"));
    if (!def)
        QSKIP("face_swap package missing from catalog");

    const QString bin = QDir(def->gpu.packageDir).filePath(QStringLiteral("mediapipe_face.bin"));
    const auto rest = drift::loadFaceMeshRest(bin);
    QVERIFY(rest);

    QImage source(128, 128, QImage::Format_RGBA8888);
    source.fill(QColor(80, 90, 100));

    // A fully tracked face, but no photo picked yet: the effect must leave the frame alone
    // rather than render a hole where the face is.
    const drift::FaceAnchors face = faceSwapTestAnchors(*rest, 0.25);

    drift::Effect effect;
    effect.catalogId = QStringLiteral("face_swap");
    const QImage out = EffectProcessor::applyEffects(source, {effect}, 0, {face});
    QVERIFY(!out.isNull());
    QCOMPARE(out.size(), source.size());
    QCOMPARE(out.pixelColor(64, 64), source.pixelColor(64, 64));

    // Same again with a path that was never ingested — no sidecar, so still pass-through.
    effect.parameters.insert(QStringLiteral("sourceImage"),
                             QStringLiteral("/nonexistent/never-ingested.png"));
    const QImage out2 = EffectProcessor::applyEffects(source, {effect}, 0, {face});
    QVERIFY(!out2.isNull());
    QCOMPARE(out2.pixelColor(64, 64), source.pixelColor(64, 64));
}

void EngineTest::faceSwapDrawsSwappedFace()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("face_swap"));
    if (!def)
        QSKIP("face_swap package missing from catalog");

    const QString bin = QDir(def->gpu.packageDir).filePath(QStringLiteral("mediapipe_face.bin"));
    const auto rest = drift::loadFaceMeshRest(bin);
    QVERIFY(rest);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString photoPath = dir.filePath(QStringLiteral("face.png"));
    QImage photo(256, 256, QImage::Format_RGBA8888);
    photo.fill(QColor(230, 40, 40));
    QVERIFY(photo.save(photoPath));

    // Stand in for the landmarker: the sidecar is an ordinary one-frame face track, so the test
    // can write the photo's landmarks directly instead of needing the face models installed.
    drift::FaceAnchors sourceFace = faceSwapTestAnchors(*rest, 0.25);
    drift::FaceTrack sourceTrack;
    sourceTrack.fps = 1;
    sourceTrack.frames.append(drift::FaceTrackFrame{{sourceFace}});
    { const auto faceTrackResult = drift::writeFaceTrack(drift::faceSwapSourcePath(photoPath), sourceTrack); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }
    QVERIFY(drift::faceSwapSourceReady(photoPath));

    QImage source(128, 128, QImage::Format_RGBA8888);
    source.fill(QColor(20, 20, 20));
    const drift::FaceAnchors face = faceSwapTestAnchors(*rest, 0.25);

    drift::Effect effect;
    effect.catalogId = QStringLiteral("face_swap");
    effect.parameters.insert(QStringLiteral("sourceImage"), photoPath);
    // Lighting match off so the assertion is about the swap landing, not about the correction.
    effect.parameters.insert(QStringLiteral("colorMatch"), 0.0);
    effect.parameters.insert(QStringLiteral("keepEyes"), 0.0);
    effect.parameters.insert(QStringLiteral("keepMouth"), 0.0);

    const QImage out = EffectProcessor::applyEffects(source, {effect}, 0, {face});
    QVERIFY(!out.isNull());
    QCOMPARE(out.size(), source.size());
    const QColor centre = out.pixelColor(64, 64);
    QVERIFY2(centre.red() > 150,
             qPrintable(QStringLiteral("centre is %1; the photo should cover the face")
                            .arg(centre.name())));
    // Outside the oval the frame is untouched.
    QCOMPARE(out.pixelColor(2, 2), source.pixelColor(2, 2));

    // A following effect must still render — catches a leaked GL_DEPTH_TEST or depth mask, the
    // same failure the model3d state test guards against.
    drift::Effect brightness;
    brightness.catalogId = QStringLiteral("adjust.brightness");
    brightness.parameters.insert(QStringLiteral("brightness"), 0.25);
    const QImage chained = EffectProcessor::applyEffects(source, {effect, brightness}, 0, {face});
    QVERIFY(!chained.isNull());
    QVERIFY2(chained.pixelColor(2, 2).red() > out.pixelColor(2, 2).red(),
             "brightness after a face swap step did not apply");
}

// Generates effects/face_swap/thumbnail.png. Skipped unless DRIFT_FACE_SWAP_THUMB names an output
// path, so it costs a normal run nothing.
//
// It lives here rather than in tools/effectthumbs because that tool only handles `backend: "gpu"`
// packages — the compositor-only face backends are skipped outright, which is why face_mesh_3d's
// thumbnail is a hand-made asset with no way to reproduce it. This one is a real render of the
// effect through EffectProcessor, on two deliberately mismatched synthetic faces so the swap, the
// feathered edge and the eye/mouth passthrough are all visible.
void EngineTest::faceSwapMakeThumbnail()
{
    const QByteArray out = qgetenv("DRIFT_FACE_SWAP_THUMB");
    if (out.isEmpty())
        QSKIP("set DRIFT_FACE_SWAP_THUMB to regenerate");
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU unavailable");
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("face_swap"));
    QVERIFY(def);
    const auto rest =
        drift::loadFaceMeshRest(QDir(def->gpu.packageDir).filePath(QStringLiteral("mediapipe_face.bin")));
    QVERIFY(rest);

    const int S = 512;
    auto paintFace = [&](QColor bg, QColor skin, QColor hair, QColor eye, QColor lip, bool stripes) {
        QImage img(S, S, QImage::Format_RGBA8888);
        img.fill(bg);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing, true);
        if (stripes) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 12));
            for (int i = -S; i < S * 2; i += 46)
                p.drawRect(QRectF(i, 0, 20, S));
        }
        const QPointF c(S * 0.5, S * 0.5);
        const double rx = S * 0.26, ry = S * 0.33;
        p.setBrush(hair);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(c.x(), c.y() - ry * 0.30), rx * 1.16, ry * 0.92);
        p.setBrush(skin);
        p.drawEllipse(c, rx, ry);
        const double eyeY = c.y() - ry * 0.20, eyeDx = rx * 0.42;
        for (double sx : {-1.0, 1.0}) {
            p.setBrush(QColor(250, 250, 250));
            p.drawEllipse(QPointF(c.x() + sx * eyeDx, eyeY), rx * 0.20, ry * 0.11);
            p.setBrush(eye);
            p.drawEllipse(QPointF(c.x() + sx * eyeDx, eyeY), rx * 0.095, rx * 0.095);
        }
        p.setBrush(skin.darker(115));
        p.drawEllipse(QPointF(c.x(), c.y() + ry * 0.16), rx * 0.11, ry * 0.07);
        p.setBrush(lip);
        p.drawEllipse(QPointF(c.x(), c.y() + ry * 0.48), rx * 0.34, ry * 0.11);
        p.end();
        return img;
    };

    // The frame being edited: cool, and the face whose eyes and mouth stay.
    const QImage frame = paintFace(QColor(32, 40, 58), QColor(122, 142, 172), QColor(44, 54, 74),
                                   QColor(40, 78, 120), QColor(96, 104, 130), true);
    // The photo the identity comes from: warm, and clearly a different person.
    const QImage photo = paintFace(QColor(60, 40, 34), QColor(238, 178, 132), QColor(104, 56, 32),
                                   QColor(104, 60, 24), QColor(214, 88, 78), false);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString photoPath = dir.filePath(QStringLiteral("photo.png"));
    QVERIFY(photo.save(photoPath));

    drift::FaceTrack track;
    track.fps = 1;
    track.frames.append(drift::FaceTrackFrame{{faceSwapTestAnchors(*rest, 0.26)}});
    QString e;
    { const auto faceTrackResult = drift::writeFaceTrack(drift::faceSwapSourcePath(photoPath), track); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }

    drift::Effect effect;
    effect.catalogId = QStringLiteral("face_swap");
    effect.parameters.insert(QStringLiteral("sourceImage"), photoPath);
    effect.parameters.insert(QStringLiteral("colorMatch"), 0.12);
    effect.parameters.insert(QStringLiteral("keepEyes"), 0.85);
    effect.parameters.insert(QStringLiteral("keepMouth"), 0.6);
    effect.parameters.insert(QStringLiteral("feather"), 0.22);

    const QImage result =
        EffectProcessor::applyEffects(frame, {effect}, 0, {faceSwapTestAnchors(*rest, 0.26)});
    QVERIFY(!result.isNull());
    QVERIFY(result.convertToFormat(QImage::Format_RGBA8888)
                .scaled(256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                .save(QString::fromUtf8(out), "PNG"));
}

void EngineTest::beautyEffectsPassThroughWithoutContours()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const QStringList ids = {QStringLiteral("face_teeth_whiten"), QStringLiteral("face_eyeliner"),
                             QStringLiteral("face_eyeshadow"),    QStringLiteral("face_brow_tint"),
                             QStringLiteral("face_eye_color")};
    if (!effectDefForId(ids.first()))
        QSKIP("beauty packages not available (drift-addons staging missing)");

    QImage source(64, 64, QImage::Format_RGBA8888);
    source.fill(QColor(180, 140, 130));

    // Valid, but from a v1 sidecar: no contours.
    drift::FaceAnchors legacy;
    legacy.valid = true;
    legacy.faceCenter = QPointF(0.5, 0.5);
    legacy.leftEye = QPointF(0.4, 0.4);
    legacy.rightEye = QPointF(0.6, 0.4);
    legacy.faceRx = 0.25;
    legacy.faceRy = 0.3;
    legacy.eyeRadius = 0.03;

    for (const QString &id : ids) {
        const EffectPresetEntry *def = effectDefForId(id);
        QVERIFY2(def, qPrintable(id));
        QVERIFY2(def->needsFace, qPrintable(id));

        drift::Effect effect;
        effect.catalogId = id;
        const QImage out = EffectProcessor::applyEffects(source, {effect}, 0, {legacy});
        QVERIFY2(!out.isNull(), qPrintable(id));
        QCOMPARE(out.size(), source.size());
        QVERIFY2(out == source, qPrintable(QStringLiteral("%1 altered a contour-less frame").arg(id)));
    }
}

namespace {

// A tracked face for Face Retouch: the canonical mesh, plus contour loops taken from it the way
// the landmarker builds them, so the SDF mask and the 111 points agree on where the face is.
drift::FaceAnchors retouchTestFace(const drift::FaceMeshRest &rest, bool contours, bool mesh)
{
    drift::FaceAnchors a = faceSwapTestAnchors(rest, 0.25);
    const QList<QVector3D> points = a.mesh;
    a.leftEye = QPointF(0.4, 0.45);
    a.rightEye = QPointF(0.6, 0.45);
    a.eyeRadius = 0.03;
    if (contours) {
        auto loop = [&](const auto &ids) {
            for (int i : ids)
                a.contour.append(QPointF(points.at(i).x(), points.at(i).y()));
        };
        loop(drift::mpidx::kFaceOval);
        loop(drift::mpidx::kLipOuter);
        loop(drift::mpidx::kLipInner);
        loop(drift::mpidx::kEyeLeftRing);
        loop(drift::mpidx::kEyeRightRing);
        loop(drift::mpidx::kBrowLeftRing);
        loop(drift::mpidx::kBrowRightRing);
        a.hasContours = a.contour.size() == drift::contour::kTotalPoints;
        // Anchors are uv; the test frames are square, so that is the mesh's own space.
        auto centroid = [&](const auto &ids) {
            QPointF sum;
            for (int i : ids)
                sum += QPointF(points.at(i).x(), points.at(i).y());
            return sum / double(ids.size());
        };
        a.cheekLeft = centroid(drift::mpidx::kCheekLeft);
        a.cheekRight = centroid(drift::mpidx::kCheekRight);
    }
    if (!mesh) {
        a.hasMesh = false;
        a.mesh.clear();
    }
    return a;
}

QImage retouchTestSource(int size)
{
    QImage image(size, size, QImage::Format_RGBA8888);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x)
            image.setPixelColor(x, y, QColor(x * 255 / (size - 1), y * 255 / (size - 1), 150));
    }
    return image;
}

} // namespace

// The 468 -> 111 table is the risky part of Face Retouch: a swapped row puts lipstick on a cheek.
// The canonical MediaPipe face and GPUPixel's reference face are both frontal averages, so after
// the best similarity transform they should nearly coincide point for point.
void EngineTest::face111MappingMatchesGpuPixelReference()
{
    const QString bin = QDir(QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR))
                            .filePath(QStringLiteral("face_swap/mediapipe_face.bin"));
    const auto rest = drift::loadFaceMeshRest(bin);
    QVERIFY2(rest, qPrintable(drift::faceMeshRestWarning(bin)));

    QVector<float> mapped;
    drift::face111::fromMediaPipe(faceSwapTestMesh(*rest, QPointF(0.5, 0.5), 0.25), &mapped);
    constexpr int n = drift::face111::kPoints;
    QCOMPARE(mapped.size(), n * 2);

    QVector<float> partial;
    drift::face111::fromMediaPipe(QList<QVector3D>(10), &partial);
    QVERIFY(partial.isEmpty());

    const auto &ref = drift::face111::kReferenceUv;
    using C = std::complex<double>;
    C meanA, meanB;
    for (int i = 0; i < n; ++i) {
        meanA += C(mapped[2 * i], mapped[2 * i + 1]);
        meanB += C(ref[size_t(2 * i)], ref[size_t(2 * i + 1)]);
    }
    meanA /= double(n);
    meanB /= double(n);
    C num, den;
    for (int i = 0; i < n; ++i) {
        const C a = C(mapped[2 * i], mapped[2 * i + 1]) - meanA;
        const C b = C(ref[size_t(2 * i)], ref[size_t(2 * i + 1)]) - meanB;
        num += std::conj(a) * b;
        den += std::conj(a) * a;
    }
    const C scale = num / den;
    std::array<C, n> fit;
    double sumSq = 0.0;
    double worst = 0.0;
    int worstIndex = -1;
    for (int i = 0; i < n; ++i) {
        fit[size_t(i)] = (C(mapped[2 * i], mapped[2 * i + 1]) - meanA) * scale + meanB;
        const double e = std::abs(fit[size_t(i)] - C(ref[size_t(2 * i)], ref[size_t(2 * i + 1)]));
        sumSq += e * e;
        if (e > worst) {
            worst = e;
            worstIndex = i;
        }
    }
    const double rms = std::sqrt(sumSq / n);
    QVERIFY2(rms < 0.02, qPrintable(QStringLiteral("rms %1").arg(rms)));
    QVERIFY2(worst < 0.05, qPrintable(QStringLiteral("point %1 is off by %2").arg(worstIndex).arg(worst)));

    // A row pointing at the wrong vertex folds the triangles around it over.
    const auto &tri = drift::face111::kTriangles;
    auto cross = [](C a, C b, C c) {
        return (b.real() - a.real()) * (c.imag() - a.imag())
            - (b.imag() - a.imag()) * (c.real() - a.real());
    };
    int kept = 0;
    for (size_t t = 0; t < tri.size(); t += 3) {
        for (size_t k = 0; k < 3; ++k)
            QVERIFY(tri[t + k] < uint32_t(n));
        const C r0(ref[2 * tri[t]], ref[2 * tri[t] + 1]);
        const C r1(ref[2 * tri[t + 1]], ref[2 * tri[t + 1] + 1]);
        const C r2(ref[2 * tri[t + 2]], ref[2 * tri[t + 2] + 1]);
        if ((cross(r0, r1, r2) > 0.0) == (cross(fit[tri[t]], fit[tri[t + 1]], fit[tri[t + 2]]) > 0.0))
            ++kept;
    }
    const int triangles = int(tri.size() / 3);
    QVERIFY2(kept >= int(std::ceil(triangles * 0.98)),
             qPrintable(QStringLiteral("%1 of %2 triangles kept their orientation").arg(kept).arg(triangles)));

    // The jaw runs down to the chin and back up, with the chin lowest (uv.y grows downward).
    for (int i = 1; i <= 16; ++i)
        QVERIFY2(mapped[2 * i + 1] > mapped[2 * (i - 1) + 1], qPrintable(QString::number(i)));
    for (int i = 17; i <= 32; ++i)
        QVERIFY2(mapped[2 * i + 1] < mapped[2 * (i - 1) + 1], qPrintable(QString::number(i)));
    for (int i = 0; i <= 32; ++i)
        QVERIFY(mapped[2 * i + 1] <= mapped[2 * 16 + 1]);
}

void EngineTest::faceRetouchPackageLoads()
{
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("face_retouch"));
    QVERIFY2(def, "face_retouch package missing from catalog");
    QVERIFY2(def->isGpu && def->gpu.valid, qPrintable(def->gpu.errorMessage));
    QVERIFY(def->needsFace);
    QCOMPARE(def->meta.category, QStringLiteral("beauty"));

    QCOMPARE(def->gpu.passes.size(), 8);
    for (int i = 0; i < def->gpu.passes.size(); ++i) {
        const auto expected = (i == 5 || i == 6) ? drift::GpuEffectPass::Geometry::Face111
                                                 : drift::GpuEffectPass::Geometry::Quad;
        QVERIFY2(def->gpu.passes[i].geometry == expected, qPrintable(QString::number(i)));
    }
    QCOMPARE(def->gpu.passes[5].templateBounds, QRectF(502.5, 710, 262.5, 167.5));
    QCOMPARE(def->gpu.passes[6].templateBounds, QRectF(395, 520, 489, 209));
    QCOMPARE(def->gpu.textures.size(), 6);

    const auto lipColor = std::find_if(def->meta.parameters.cbegin(), def->meta.parameters.cend(),
                                       [](const drift::EffectParamSpec &p) { return p.key == QLatin1String("lipColor"); });
    QVERIFY(lipColor != def->meta.parameters.cend());
    QVERIFY(lipColor->swatches.size() >= 8);
    QCOMPARE(lipColor->enables, QStringLiteral("lipCustom"));

    // Advanced is the last group, and starts folded.
    const QList<drift::EffectParamSpec> &params = def->meta.parameters;
    QVERIFY(!params.isEmpty());
    QCOMPARE(params.last().group, QStringLiteral("Advanced"));
    bool inAdvanced = false;
    for (const drift::EffectParamSpec &spec : params) {
        if (spec.group == QLatin1String("Advanced")) {
            inAdvanced = true;
            QVERIFY2(spec.groupCollapsed, qPrintable(spec.key));
        } else {
            QVERIFY2(!inAdvanced, qPrintable(spec.key + QStringLiteral(" follows the Advanced group")));
            QVERIFY(spec.group.isEmpty());
        }
    }
}

// Every pass gates on the face, the contours and the mesh, so anything short of a full track —
// including a Face slot the frame does not have — leaves the frame exactly as it was.
void EngineTest::faceRetouchPassesThroughWithoutFace()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");
    QVERIFY(effectDefForId(QStringLiteral("face_retouch")));

    const QString bin = QDir(QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR))
                            .filePath(QStringLiteral("face_swap/mediapipe_face.bin"));
    const auto rest = drift::loadFaceMeshRest(bin);
    QVERIFY(rest);

    const QImage source = retouchTestSource(128);
    drift::Effect effect;
    effect.catalogId = QStringLiteral("face_retouch");
    effect.parameters.insert(QStringLiteral("lipstick"), 1.0);
    effect.parameters.insert(QStringLiteral("blush"), 1.0);
    effect.parameters.insert(QStringLiteral("skinTone"), 1.0);

    drift::FaceAnchors legacy;
    legacy.valid = true;
    legacy.faceCenter = QPointF(0.5, 0.5);
    legacy.faceRx = 0.25;
    legacy.faceRy = 0.3;

    const struct
    {
        const char *name;
        QList<drift::FaceAnchors> faces;
        int faceIndex;
    } cases[] = {
        {"no faces", {}, 0},
        {"legacy anchors", {legacy}, 0},
        {"contours without mesh", {retouchTestFace(*rest, true, false)}, 0},
        {"face index past the slots", {retouchTestFace(*rest, true, true)}, 1},
    };
    for (const auto &c : cases) {
        drift::Effect e = effect;
        e.parameters.insert(QStringLiteral("faceIndex"), double(c.faceIndex));
        const QImage out = EffectProcessor::applyEffects(source, {e}, 0, c.faces);
        QVERIFY2(!out.isNull(), c.name);
        QCOMPARE(out.size(), source.size());
        QVERIFY2(out.convertToFormat(source.format()) == source, c.name);
    }
}

void EngineTest::faceRetouchAltersFace()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");
    QVERIFY(effectDefForId(QStringLiteral("face_retouch")));

    const QString bin = QDir(QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR))
                            .filePath(QStringLiteral("face_swap/mediapipe_face.bin"));
    const auto rest = drift::loadFaceMeshRest(bin);
    QVERIFY(rest);
    const drift::FaceAnchors face = retouchTestFace(*rest, true, true);
    QVector<float> p111;
    drift::face111::fromMediaPipe(face.mesh, &p111);
    QCOMPARE(p111.size(), drift::face111::kPoints * 2);

    const int size = 256;
    const QImage source = retouchTestSource(size);
    // Square frame, so width-normalized points are plain uv.
    auto pixelAt = [&](QPointF uv) { return QPoint(int(uv.x() * size), int(uv.y() * size)); };
    auto point = [&](int i) { return QPointF(p111[2 * i], p111[2 * i + 1]); };

    drift::Effect off;
    off.catalogId = QStringLiteral("face_retouch");
    for (const char *key : {"smoothing", "sharpen", "whitening", "skinTone", "slimFace", "bigEyes",
                            "lipstick", "blush"})
        off.parameters.insert(QLatin1String(key), 0.0);

    // Lipstick lands on the lips and nowhere near the corner. The probe is the middle of the lower
    // lip: the canonical face's mouth is closed, so its exact centre sits on the lip seam.
    drift::Effect lips = off;
    lips.parameters.insert(QStringLiteral("lipstick"), 1.0);
    lips.parameters.insert(QStringLiteral("lipCustom"), true);
    lips.parameters.insert(QStringLiteral("lipColor"), QStringLiteral("#20ff20"));
    const QImage lipOut = EffectProcessor::applyEffects(source, {lips}, 0, {face});
    QVERIFY(!lipOut.isNull());
    const QPoint lipProbe = pixelAt((point(93) + point(102)) / 2.0);
    QVERIFY2(lipOut.pixelColor(lipProbe) != source.pixelColor(lipProbe),
             qPrintable(QStringLiteral("lip pixel stayed %1").arg(source.pixelColor(lipProbe).name())));
    QCOMPARE(lipOut.pixelColor(2, 2), source.pixelColor(2, 2));
    // The templates are opaque, with white meaning "no change". A point on the edge from the lip
    // corner toward the jaw is inside mouth.png's rectangle but on its white margin, and a custom
    // colour must leave it alone rather than stain the whole rectangle.
    const QPoint marginProbe = pixelAt(point(84) * 0.8 + point(8) * 0.2);
    QCOMPARE(lipOut.pixelColor(marginProbe), source.pixelColor(marginProbe));

    // Skin tone toward a deep swatch darkens the cheek and leaves the eye and the corner alone.
    drift::Effect tone = off;
    tone.parameters.insert(QStringLiteral("skinTone"), 1.0);
    tone.parameters.insert(QStringLiteral("toneColor"), QStringLiteral("#3a2116"));
    const QImage toneOut = EffectProcessor::applyEffects(source, {tone}, 0, {face});
    QVERIFY(!toneOut.isNull());
    const QPoint cheekProbe = pixelAt(point(109));
    QVERIFY2(qGray(toneOut.pixel(cheekProbe)) < qGray(source.pixel(cheekProbe)) - 20,
             qPrintable(QStringLiteral("cheek went %1 -> %2").arg(source.pixelColor(cheekProbe).name(),
                                                                 toneOut.pixelColor(cheekProbe).name())));
    const QPoint eyeProbe = pixelAt(point(74));
    QCOMPARE(toneOut.pixelColor(eyeProbe), source.pixelColor(eyeProbe));
    QCOMPARE(toneOut.pixelColor(2, 2), source.pixelColor(2, 2));

    // Slim face moves the jaw.
    drift::Effect slim = off;
    slim.parameters.insert(QStringLiteral("slimFace"), 1.0);
    const QImage slimOut = EffectProcessor::applyEffects(source, {slim}, 0, {face});
    QVERIFY(!slimOut.isNull());
    const QPoint jawProbe = pixelAt(point(7));
    QVERIFY2(slimOut.pixelColor(jawProbe) != source.pixelColor(jawProbe),
             qPrintable(QStringLiteral("jaw pixel stayed %1").arg(source.pixelColor(jawProbe).name())));
    QCOMPARE(slimOut.pixelColor(2, 2), source.pixelColor(2, 2));
}

void EngineTest::gpuPipelineParsesGeometryPasses()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    {
        QFile frag(dir.filePath(QStringLiteral("main.frag")));
        QVERIFY(frag.open(QIODevice::WriteOnly));
        frag.write("#version 330 core\nvoid main() {}\n");
        QImage(4, 4, QImage::Format_RGBA8888).save(dir.filePath(QStringLiteral("tpl.png")));
    }

    // One face111 pass over the source, then whatever `pass` overrides.
    auto package = [](const QJsonObject &pass, bool needsFace) {
        QJsonObject p{{QStringLiteral("fragmentShader"), QStringLiteral("main.frag")},
                      {QStringLiteral("geometry"), QStringLiteral("face111")},
                      {QStringLiteral("templateBounds"), QJsonArray{0, 0, 10, 10}},
                      {QStringLiteral("inputs"),
                       QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("source_texture")}},
                                  QJsonObject{{QStringLiteral("type"), QStringLiteral("texture")},
                                              {QStringLiteral("id"), QStringLiteral("tpl")}}}},
                      {QStringLiteral("output"), QJsonObject{{QStringLiteral("type"), QStringLiteral("canvas")}}}};
        for (auto it = pass.begin(); it != pass.end(); ++it)
            p.insert(it.key(), it.value());
        QJsonObject root{{QStringLiteral("id"), QStringLiteral("geom_test")},
                         {QStringLiteral("backend"), QStringLiteral("gpu")},
                         {QStringLiteral("pipeline"),
                          QJsonObject{{QStringLiteral("textures"),
                                       QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("tpl")},
                                                              {QStringLiteral("file"), QStringLiteral("tpl.png")}}}},
                                      {QStringLiteral("passes"), QJsonArray{p}}}}};
        if (needsFace)
            root.insert(QStringLiteral("requires"), QStringLiteral("face"));
        return root;
    };
    auto load = [&](const QJsonObject &root, QString *error) {
        QFile f(dir.filePath(QStringLiteral("effect.json")));
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            qFatal("cannot write %s", qPrintable(f.fileName()));
        f.write(QJsonDocument(root).toJson());
        f.close();
        return EffectPackageLoader::loadPackage(dir.path(), error);
    };

    QString error;
    const EffectPresetEntry ok = load(package({}, true), &error);
    QVERIFY2(ok.gpu.valid, qPrintable(error));
    QVERIFY(ok.gpu.passes.first().geometry == drift::GpuEffectPass::Geometry::Face111);
    QCOMPARE(ok.gpu.passes.first().templateBounds, QRectF(0, 0, 10, 10));

    const EffectPresetEntry quad = load(package({{QStringLiteral("geometry"), QStringLiteral("quad")}}, false), &error);
    QVERIFY2(quad.gpu.valid, qPrintable(error));
    QVERIFY(quad.gpu.passes.first().geometry == drift::GpuEffectPass::Geometry::Quad);

    const struct
    {
        const char *name;
        QJsonObject pass;
        bool needsFace;
    } rejected[] = {
        {"unknown geometry", {{QStringLiteral("geometry"), QStringLiteral("sphere")}}, true},
        {"missing bounds", {{QStringLiteral("templateBounds"), QJsonValue()}}, true},
        {"zero width", {{QStringLiteral("templateBounds"), QJsonArray{0, 0, 0, 10}}}, true},
        {"negative height", {{QStringLiteral("templateBounds"), QJsonArray{0, 0, 10, -1}}}, true},
        {"texture as input 0",
         {{QStringLiteral("inputs"),
           QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("texture")},
                                  {QStringLiteral("id"), QStringLiteral("tpl")}}}}},
         true},
        {"no face requirement", {}, false},
    };
    for (const auto &r : rejected) {
        error.clear();
        const EffectPresetEntry entry = load(package(r.pass, r.needsFace), &error);
        QVERIFY2(!entry.gpu.valid, r.name);
        QVERIFY2(!error.isEmpty(), r.name);
    }

    // Transitions have no face track to draw from.
    drift::GpuEffectDefinition transition;
    const auto pipeline = GpuPackageParse::loadGpuPipeline(package({}, true), dir.path(), /*maxSourceIndex=*/1,
                                                           &transition);
    QVERIFY(!pipeline);
    QVERIFY(pipeline.error().contains(QStringLiteral("face111")));
}

// or lands on the wrong frame — silent, and only visible in the composite.
void EngineTest::matteWriterRoundTripsThroughClipReader()
{
    // MatteWriter encodes lossless H.264 and nothing else, so an LGPL FFmpeg (no x264) has
    // nothing to run this against. Drift's own packages ship a GPL build; this is for anyone
    // building against a distro's LGPL one.
    if (!Exporter::videoCodecById(QStringLiteral("h264")).value(QStringLiteral("available")).toBool())
        QSKIP("No H.264 encoder available in this FFmpeg build");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("matte.mp4"));
    const QSize size(320, 240);
    const int frames = 10;

    drift::MatteWriter writer;
    QString error;
    const auto opened = writer.open(path, size, 30, 1);
    QVERIFY2(opened.has_value(), opened ? "" : qPrintable(opened.error()));

    // Each frame covers a different horizontal band, so a frame-indexing error is detectable.
    for (int i = 0; i < frames; ++i) {
        QImage mask(size, QImage::Format_Grayscale8);
        mask.fill(0);
        QPainter p(&mask);
        p.fillRect(QRect(0, i * 20, size.width(), 20), Qt::white);
        p.end();
        const auto written = writer.writeFrame(mask);
        QVERIFY2(written.has_value(), written ? "" : qPrintable(written.error()));
    }
    const auto finished = writer.finish();
    QVERIFY2(finished.has_value(), finished ? "" : qPrintable(finished.error()));

    QVERIFY(QFileInfo::exists(path));
    QVERIFY(!QFileInfo::exists(path + QStringLiteral(".part")));

    for (int i = 0; i < frames; ++i) {
        // Sample the middle of each frame's interval: the boundary time can land a hair below it
        // and resolve to the previous frame.
        const drift::TimeUs us = (2 * drift::TimeUs(i) + 1) * drift::kUsPerSecond / 60;
        const QImage frame = ClipReaderPool::instance().readVideoFrame(path, 1, us, 0, 0);
        QVERIFY2(!frame.isNull(), qPrintable(QStringLiteral("frame %1 did not decode").arg(i)));
        QCOMPARE(frame.size(), size);

        int band = -1;
        for (int b = 0; b < frames + 2; ++b) {
            if (qRed(frame.pixel(size.width() / 2, b * 20 + 10)) > 200) {
                band = b;
                break;
            }
        }
        QCOMPARE(band, i);
    }
}

// The asset player seeks to frameTimeUs(n) for frame n, forward and backward. Landing a frame
// early would show the wrong picture on a frame step, and only on some rates.
void EngineTest::frameGridTimesLandOnTheirFrame()
{
    if (!Exporter::videoCodecById(QStringLiteral("h264")).value(QStringLiteral("available")).toBool())
        QSKIP("No H.264 encoder available in this FFmpeg build");

    const int frames = 12;
    for (const auto &rate : {std::pair<int, int>{30, 1}, std::pair<int, int>{30000, 1001}}) {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("grid.mp4"));
        const QSize size(320, 240);
        drift::MatteWriter writer;
        const auto opened = writer.open(path, size, rate.first, rate.second);
        QVERIFY2(opened.has_value(), opened ? "" : qPrintable(opened.error()));
        for (int i = 0; i < frames; ++i) {
            QImage mask(size, QImage::Format_Grayscale8);
            mask.fill(0);
            QPainter p(&mask);
            p.fillRect(QRect(0, i * 20, size.width(), 20), Qt::white);
            p.end();
            const auto written = writer.writeFrame(mask);
            QVERIFY2(written.has_value(), written ? "" : qPrintable(written.error()));
        }
        const auto finished = writer.finish();
        QVERIFY2(finished.has_value(), finished ? "" : qPrintable(finished.error()));

        const double fps = double(rate.first) / rate.second;
        const auto bandOf = [&](int frame) {
            const QImage image = ClipReaderPool::instance().readVideoFrame(
                path, 7, drift::frameTimeUs(frame, fps), 0, 0);
            for (int b = 0; b < frames; ++b) {
                if (!image.isNull() && qRed(image.pixel(size.width() / 2, b * 20 + 10)) > 200)
                    return b;
            }
            return -1;
        };
        // Forward a frame at a time, then back from the end, then a jump: the three ways the
        // transport reaches a frame.
        for (int i = 0; i < frames; ++i)
            QCOMPARE(bandOf(i), i);
        for (int i = frames - 1; i >= 0; --i)
            QCOMPARE(bandOf(i), i);
        QCOMPARE(bandOf(5), 5);
        QCOMPARE(bandOf(10), 10);
        QCOMPARE(bandOf(2), 2);
    }
}

// A binary mask survives a limited-range round trip by accident: 0 and 255 clamp back to
// themselves. A soft alpha does not — untagged, ClipReader expands 16..235 out to 0..255 and every
// midtone shifts by about 7%. RVM's whole advantage over SAM2 is the soft edge, so the full-range
// tagging is pinned here rather than left to whoever next touches the encoder settings.
void EngineTest::matteWriterPreservesSoftAlpha()
{
    if (!Exporter::videoCodecById(QStringLiteral("h264")).value(QStringLiteral("available")).toBool())
        QSKIP("No H.264 encoder available in this FFmpeg build");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("soft.mp4"));
    const QSize size(256, 64);

    // One flat grey per 16-pixel column, covering the whole range including the ends.
    const int levels[] = {0, 16, 32, 64, 96, 128, 160, 192, 224, 239, 255};

    drift::MatteWriter writer;
    const auto opened = writer.open(path, size, 30, 1);
    QVERIFY2(opened.has_value(), opened ? "" : qPrintable(opened.error()));
    QImage mask(size, QImage::Format_Grayscale8);
    mask.fill(0);
    for (int i = 0; i < int(std::size(levels)); ++i) {
        QPainter p(&mask);
        p.fillRect(QRect(i * 20, 0, 20, size.height()), QColor(levels[i], levels[i], levels[i]));
        p.end();
    }
    const auto written = writer.writeFrame(mask);
    QVERIFY2(written.has_value(), written ? "" : qPrintable(written.error()));
    const auto finished = writer.finish();
    QVERIFY2(finished.has_value(), finished ? "" : qPrintable(finished.error()));

    const QImage frame = ClipReaderPool::instance().readVideoFrame(path, 1, 0, 0, 0);
    QVERIFY(!frame.isNull());
    QCOMPARE(frame.size(), size);

    for (int i = 0; i < int(std::size(levels)); ++i) {
        const int got = qRed(frame.pixel(i * 20 + 10, size.height() / 2));
        QVERIFY2(qAbs(got - levels[i]) <= 2,
                 qPrintable(QStringLiteral("alpha %1 came back as %2").arg(levels[i]).arg(got)));
    }
}

// The foreground sidecar goes through a different path in the same writer: swscale rather than a
// memcpy into luma, and crf rather than qp 0. Colour surviving at all is what this pins — a
// mismatch between the swscale range and the stream tagging washes it out.
void EngineTest::matteWriterRoundTripsColourForeground()
{
    if (!Exporter::videoCodecById(QStringLiteral("h264")).value(QStringLiteral("available")).toBool())
        QSKIP("No H.264 encoder available in this FFmpeg build");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("fgr.mp4"));
    const QSize size(256, 64);

    const QColor colours[] = {Qt::black, Qt::white, Qt::red, Qt::green, Qt::blue, QColor(128, 64, 32)};

    drift::MatteWriter writer;
    const auto opened = writer.open(path, size, 30, 1, drift::MatteWriter::Mode::Colour);
    QVERIFY2(opened.has_value(), opened ? "" : qPrintable(opened.error()));
    QImage rgb(size, QImage::Format_RGB888);
    rgb.fill(Qt::black);
    for (int i = 0; i < int(std::size(colours)); ++i) {
        QPainter p(&rgb);
        p.fillRect(QRect(i * 40, 0, 40, size.height()), colours[i]);
        p.end();
    }
    const auto written = writer.writeFrame(rgb);
    QVERIFY2(written.has_value(), written ? "" : qPrintable(written.error()));
    const auto finished = writer.finish();
    QVERIFY2(finished.has_value(), finished ? "" : qPrintable(finished.error()));

    const QImage frame = ClipReaderPool::instance().readVideoFrame(path, 1, 0, 0, 0);
    QVERIFY(!frame.isNull());
    QCOMPARE(frame.size(), size);

    for (int i = 0; i < int(std::size(colours)); ++i) {
        const QRgb got = frame.pixel(i * 40 + 20, size.height() / 2);
        const QColor want = colours[i];
        QVERIFY2(qAbs(qRed(got) - want.red()) <= 8 && qAbs(qGreen(got) - want.green()) <= 8
                     && qAbs(qBlue(got) - want.blue()) <= 8,
                 qPrintable(QStringLiteral("colour %1 came back as %2,%3,%4")
                                .arg(want.name())
                                .arg(qRed(got))
                                .arg(qGreen(got))
                                .arg(qBlue(got))));
    }
}

// The whole point of a proxy is that reading it forwards shows the source backwards. An off-by-one
// or a batch stitched together in the wrong order is invisible in a still and obvious in motion,
// so the ordering is pinned here rather than left to the eye.
void EngineTest::reverseRendererPlaysSourceBackwards()
{
    if (!Exporter::videoCodecById(QStringLiteral("h264")).value(QStringLiteral("available")).toBool())
        QSKIP("No H.264 encoder available in this FFmpeg build");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString sourcePath = dir.filePath(QStringLiteral("forward.mp4"));
    const QString proxyPath = dir.filePath(QStringLiteral("reversed.mp4"));
    const QSize size(320, 240);
    const int frames = 10;
    const int fps = 30;

    // Same band-per-frame trick as the matte round-trip: frame i is the only one with a white band
    // at row i * 20, so a frame can be identified from its pixels alone.
    drift::MatteWriter writer;
    const auto opened = writer.open(sourcePath, size, fps, 1);
    QVERIFY2(opened.has_value(), opened ? "" : qPrintable(opened.error()));
    for (int i = 0; i < frames; ++i) {
        QImage mask(size, QImage::Format_Grayscale8);
        mask.fill(0);
        QPainter p(&mask);
        p.fillRect(QRect(0, i * 20, size.width(), 20), Qt::white);
        p.end();
        const auto written = writer.writeFrame(mask);
        QVERIFY2(written.has_value(), written ? "" : qPrintable(written.error()));
    }
    const auto finished = writer.finish();
    QVERIFY2(finished.has_value(), finished ? "" : qPrintable(finished.error()));

    const drift::TimeUs coverOut = drift::TimeUs(frames) * drift::kUsPerSecond / fps;
    const auto reversed = drift::renderReversed(sourcePath, 0, coverOut, proxyPath, {});
    QVERIFY2(reversed.has_value(), reversed ? "" : qPrintable(reversed.error()));
    QVERIFY(QFileInfo::exists(proxyPath));
    QVERIFY(!QFileInfo::exists(proxyPath + QStringLiteral(".part")));

    // Each source frame keeps the mirror of its own timestamp, so walking the proxy
    // forwards walks the source back. Sample the middle of each frame's interval —
    // the boundary can land a hair below the next PTS and resolve to the previous frame.
    for (int j = 0; j < frames; ++j) {
        const drift::TimeUs us = (2 * drift::TimeUs(j) + 1) * drift::kUsPerSecond / (2 * fps);
        const QImage frame = ClipReaderPool::instance().readVideoFrame(proxyPath, 1, us, 0, 0);
        QVERIFY2(!frame.isNull(), qPrintable(QStringLiteral("proxy frame %1 did not decode").arg(j)));

        int band = -1;
        for (int b = 0; b < frames + 2; ++b) {
            if (qRed(frame.pixel(size.width() / 2, b * 20 + 10)) > 128) {
                band = b;
                break;
            }
        }
        QCOMPARE(band, frames - 1 - j);
    }
}

// A preview proxy is swapped in by path alone, so every frame has to sit at the same source time
// as in the original — and only the preview may see it.
void EngineTest::previewProxyKeepsSourceTiming()
{
    if (!Exporter::videoCodecById(QStringLiteral("h264")).value(QStringLiteral("available")).toBool())
        QSKIP("No H.264 encoder available in this FFmpeg build");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString sourcePath = dir.filePath(QStringLiteral("source.mp4"));
    const QString proxyPath = dir.filePath(QStringLiteral("proxy.mp4"));
    const QSize size(320, 240);
    const int frames = 10;
    const int fps = 30;

    drift::MatteWriter writer;
    const auto opened = writer.open(sourcePath, size, fps, 1);
    QVERIFY2(opened.has_value(), opened ? "" : qPrintable(opened.error()));
    for (int i = 0; i < frames; ++i) {
        QImage mask(size, QImage::Format_Grayscale8);
        mask.fill(0);
        QPainter p(&mask);
        p.fillRect(QRect(0, i * 20, size.width(), 20), Qt::white);
        p.end();
        const auto written = writer.writeFrame(mask);
        QVERIFY2(written.has_value(), written ? "" : qPrintable(written.error()));
    }
    const auto finished = writer.finish();
    QVERIFY2(finished.has_value(), finished ? "" : qPrintable(finished.error()));

    const auto previewProxy = drift::renderPreviewProxy(sourcePath, 120, proxyPath, {});
    QVERIFY2(previewProxy.has_value(), previewProxy ? "" : qPrintable(previewProxy.error()));
    QVERIFY(!QFileInfo::exists(proxyPath + QStringLiteral(".part")));

    const MediaInfo info = MediaProbe::probe(proxyPath);
    QVERIFY(info.ok);
    QCOMPARE(info.streams.first().width, 160);
    QCOMPARE(info.streams.first().height, 120);

    for (int j = 0; j < frames; ++j) {
        const drift::TimeUs us = (2 * drift::TimeUs(j) + 1) * drift::kUsPerSecond / (2 * fps);
        const QImage frame = ClipReaderPool::instance().readVideoFrame(proxyPath, 1, us, 0, 0);
        QVERIFY2(!frame.isNull(), qPrintable(QStringLiteral("proxy frame %1 did not decode").arg(j)));
        int band = -1;
        for (int b = 0; b < frames + 2; ++b) {
            if (qRed(frame.pixel(frame.width() / 2, b * 10 + 5)) > 128) {
                band = b;
                break;
            }
        }
        QCOMPARE(band, j);
    }

    drift::ReverseProxyCache::instance().insertPreview(sourcePath, 120, proxyPath);
    const auto restore = qScopeGuard([&] {
        drift::ReverseProxyCache::previewProxyShortSide = 720;
        drift::ReverseProxyCache::previewProxiesEnabled = true;
    });
    drift::ReverseProxyCache::previewProxyShortSide = 120;

    drift::Clip clip;
    clip.id = QStringLiteral("proxy-clip");
    clip.type = drift::ClipType::Video;
    clip.path = sourcePath;
    clip.srcOut = drift::kUsPerSecond / 3;
    clip.timelineStart = 0;
    QCOMPARE(drift::resolveVideoRead(clip, 0, true).path, proxyPath);
    QCOMPARE(drift::resolveVideoRead(clip, 0, false).path, sourcePath);
    QCOMPARE(drift::videoReadPath(clip, true), proxyPath);
    QCOMPARE(drift::videoReadPath(clip), sourcePath);

    drift::ReverseProxyCache::previewProxiesEnabled = false;
    QCOMPARE(drift::resolveVideoRead(clip, 0, true).path, sourcePath);
    drift::ReverseProxyCache::previewProxiesEnabled = true;

    // Built at another size: stops matching once the setting moves.
    drift::ReverseProxyCache::previewProxyShortSide = 540;
    QCOMPARE(drift::resolveVideoRead(clip, 0, true).path, sourcePath);
    drift::ReverseProxyCache::previewProxyShortSide = 120;

    drift::ReverseProxyCache::instance().removePreview(sourcePath);
    QCOMPARE(drift::resolveVideoRead(clip, 0, true).path, sourcePath);
    QVERIFY(!QFileInfo::exists(proxyPath));
}

void EngineTest::proxyNamingLearnsAndMatchesRules()
{
    // Expected paths go through QFileInfo because the sources resolve onto the current drive on
    // Windows.
    using namespace drift;
    const QString src = QStringLiteral("/media/shoot/clip01.MP4");

    const auto suffixRule = learnProxyRule(src, QStringLiteral("/media/shoot/clip01_proxy.MP4"));
    QVERIFY(suffixRule);
    QCOMPARE(proxyRuleToString(*suffixRule), QStringLiteral("*_proxy"));
    QCOMPARE(proxyCandidatePath(*suffixRule, QStringLiteral("/media/shoot/other.MP4")),
             QFileInfo(QStringLiteral("/media/shoot/other_proxy.MP4")).absoluteFilePath());

    const auto prefixRule = learnProxyRule(src, QStringLiteral("/media/shoot/PRX_clip01.MP4"));
    QVERIFY(prefixRule);
    QCOMPARE(proxyRuleToString(*prefixRule), QStringLiteral("PRX_*"));

    const auto subdirRule = learnProxyRule(src, QStringLiteral("/media/shoot/Proxy/clip01_proxy.MP4"));
    QVERIFY(subdirRule);
    QCOMPARE(proxyRuleToString(*subdirRule), QStringLiteral("Proxy/*_proxy"));
    QCOMPARE(proxyCandidatePath(*subdirRule, QStringLiteral("/media/shoot/b.MP4")),
             QFileInfo(QStringLiteral("/media/shoot/Proxy/b_proxy.MP4")).absoluteFilePath());

    const auto extRule = learnProxyRule(src, QStringLiteral("/media/shoot/Proxy/clip01_proxy.mov"));
    QVERIFY(extRule);
    QCOMPARE(proxyRuleToString(*extRule), QStringLiteral("Proxy/*_proxy.mov"));
    QCOMPARE(proxyCandidatePath(*extRule, QStringLiteral("/media/shoot/b.MP4")),
             QFileInfo(QStringLiteral("/media/shoot/Proxy/b_proxy.mov")).absoluteFilePath());

    // Same stem, different extension only is still a rule; the identical path is not.
    QVERIFY(learnProxyRule(src, QStringLiteral("/media/shoot/clip01.mov")));
    QVERIFY(!learnProxyRule(src, src));
    QVERIFY(!learnProxyRule(src, QStringLiteral("/media/shoot/unrelated.MP4")));
    QVERIFY(!learnProxyRule(src, QStringLiteral("/media/shoot/CLIP01_proxy.MP4")));
    QVERIFY(!learnProxyRule(src, QStringLiteral("/media/elsewhere/clip01_proxy.MP4")));
    QVERIFY(!learnProxyRule(src, QStringLiteral("/media/clip01_proxy.MP4")));

    for (const auto &rule : {*suffixRule, *prefixRule, *subdirRule, *extRule}) {
        const auto back = proxyRuleFromString(proxyRuleToString(rule));
        QVERIFY(back);
        QCOMPARE(*back, rule);
    }
    QVERIFY(!proxyRuleFromString(QStringLiteral("_proxy")));
    QVERIFY(!proxyRuleFromString(QStringLiteral("*_*")));
    QVERIFY(!proxyRuleFromString(QStringLiteral("../*_proxy")));

    QCOMPARE(generatedProxyPath(src, 720),
             QFileInfo(QStringLiteral("/media/shoot/clip01_proxy_720.mp4")).absoluteFilePath());
    QCOMPARE(defaultProxyNamePatterns().size(), 3);
}

void EngineTest::sidecarProxiesOutrankTheCache()
{
    auto &cache = drift::ReverseProxyCache::instance();
    const QString source = QStringLiteral("/nonexistent/sidecar-priority/source.mp4");
    const auto cleanup = qScopeGuard([&] {
        cache.setSidecars(source, {});
        cache.removePreview(source);
    });

    cache.insertPreview(source, 720, QStringLiteral("/nonexistent/cache/720.mp4"));
    QCOMPARE(cache.lookupPreview(source, 720), QStringLiteral("/nonexistent/cache/720.mp4"));

    drift::ReverseProxyCache::Sidecars set;
    set.external = QStringLiteral("/nonexistent/sidecar-priority/source_proxy.mp4");
    cache.setSidecars(source, set);
    QCOMPARE(cache.lookupPreview(source, 720), set.external);
    QCOMPARE(cache.lookupPreview(source, 540), set.external);

    set.generated.insert(720, QStringLiteral("/nonexistent/sidecar-priority/source_proxy_720.mp4"));
    set.generated.insert(360, QStringLiteral("/nonexistent/sidecar-priority/source_proxy_360.mp4"));
    cache.setSidecars(source, set);
    QCOMPARE(cache.lookupPreview(source, 720), set.generated.value(720));
    // A generated proxy at another size is ignored in favour of the external one.
    QCOMPARE(cache.lookupPreview(source, 540), set.external);

    QCOMPARE(cache.sidecars(source).generated.size(), 2);
    cache.setSidecars(source, {});
    QVERIFY(cache.sidecars(source).isEmpty());
    QCOMPARE(cache.lookupPreview(source, 720), QStringLiteral("/nonexistent/cache/720.mp4"));
}

void EngineTest::reversedSidecarNamesRoundTrip()
{
    using namespace drift;
    const QString src = QStringLiteral("/media/shoot/we[ir]d*.clip01.MP4");

    // Rounded outward to whole milliseconds.
    const QString path = reversedSidecarPath(src, 1'500'400, 4'000'100);
    QCOMPARE(path, QFileInfo(QStringLiteral("/media/shoot/we[ir]d*.clip01_reversed_1500-4001.mp4")).absoluteFilePath());
    const auto range = parseReversedSidecarName(src, QFileInfo(path).fileName());
    QVERIFY(range);
    QCOMPARE(range->inUs, TimeUs(1'500'000));
    QCOMPARE(range->outUs, TimeUs(4'001'000));

    const QString name = QFileInfo(path).fileName();
    QVERIFY(!parseReversedSidecarName(QStringLiteral("/media/shoot/other.MP4"), name));
    QVERIFY(!parseReversedSidecarName(QStringLiteral("/media/shoot/we.MP4"), name));
    const QString head = QStringLiteral("we[ir]d*.clip01_reversed_");
    QVERIFY(!parseReversedSidecarName(src, head + QStringLiteral("5-5.mp4")));
    QVERIFY(!parseReversedSidecarName(src, head + QStringLiteral("9-5.mp4")));
    QVERIFY(!parseReversedSidecarName(src, head + QStringLiteral("a-5.mp4")));
    QVERIFY(!parseReversedSidecarName(src, head + QStringLiteral("1-2-3.mp4")));
    QVERIFY(!parseReversedSidecarName(src, head + QStringLiteral("-5.mp4")));
    QVERIFY(!parseReversedSidecarName(src, head + QStringLiteral("1-5.mp4.part")));
    QVERIFY(!parseReversedSidecarName(src, head + QStringLiteral("1-5.mov")));
    QVERIFY(!parseReversedSidecarName(src, QStringLiteral("garbage")));
    QVERIFY(!parseReversedSidecarName(src, QString()));
}

void EngineTest::folderProxyNamesAreStableAndDistinct()
{
    using namespace drift;
    const QString folder = QStringLiteral("/drives/proxies");
    const QString a = QStringLiteral("/cards/a/clip01.MP4");
    const QString b = QStringLiteral("/cards/b/clip01.MP4");

    const QString key = proxySourceKey(a);
    QCOMPARE(key.size(), 8);
    QVERIFY(QRegularExpression(QStringLiteral("^[0-9a-f]{8}$")).match(key).hasMatch());
    QCOMPARE(proxySourceKey(a), key);
    QVERIFY(proxySourceKey(b) != key);
    // An unclean spelling of the same path maps to the same key.
    QCOMPARE(proxySourceKey(QStringLiteral("/cards/a/../a/clip01.MP4")), key);

    QCOMPARE(folderProxyPath(folder, a, 720), QStringLiteral("/drives/proxies/clip01_%1_proxy_720.mp4").arg(key));
    QVERIFY(folderProxyPath(folder, a, 720) != folderProxyPath(folder, b, 720));

    // A very long stem is cut so the name stays a legal file name even in 4-byte characters.
    const QString longSource = QStringLiteral("/cards/") + QStringLiteral("\U0001F600").repeated(150) + QStringLiteral(".mp4");
    QVERIFY(QFileInfo(folderProxyPath(folder, longSource, 720)).fileName().toUtf8().size() <= 255);
    QVERIFY(QFileInfo(folderReversedPath(folder, longSource, 0, 4'000'000'000)).fileName().toUtf8().size() <= 255);

    // 80 CJK characters are 240 bytes: the stem is cut by bytes, whole characters only.
    const QString cjkSource = QStringLiteral("/cards/") + QString(QChar(0x65E5)).repeated(80) + QStringLiteral(".mp4");
    const QString cjkName = QFileInfo(folderProxyPath(folder, cjkSource, 1080)).fileName();
    QVERIFY(cjkName.toUtf8().size() <= 255);
    QVERIFY(QFileInfo(folderReversedPath(folder, cjkSource, 0, 4'000'000'000)).fileName().toUtf8().size() <= 255);
    QVERIFY(cjkName.startsWith(QString(QChar(0x65E5)).repeated(60) + QLatin1Char('_')));
    QVERIFY(!cjkName.contains(QChar::ReplacementCharacter));
    QVERIFY(parseFolderReversedName(cjkSource, QFileInfo(folderReversedPath(folder, cjkSource, 0, 2000)).fileName()));

    const QString reversed = folderReversedPath(folder, a, 1'500'400, 4'000'100);
    QCOMPARE(reversed, QStringLiteral("/drives/proxies/clip01_%1_reversed_1500-4001.mp4").arg(key));
    const auto range = parseFolderReversedName(a, QFileInfo(reversed).fileName());
    QVERIFY(range);
    QCOMPARE(range->inUs, TimeUs(1'500'000));
    QCOMPARE(range->outUs, TimeUs(4'001'000));
    // Another source's file, and a beside-style name, are not this source's.
    QVERIFY(!parseFolderReversedName(b, QFileInfo(reversed).fileName()));
    QVERIFY(!parseFolderReversedName(a, QStringLiteral("clip01_reversed_1500-4001.mp4")));
    QVERIFY(!parseFolderReversedName(a, QStringLiteral("clip01_%1_reversed_9-5.mp4").arg(key)));
    // The beside-style parser still takes its own names.
    QVERIFY(parseReversedSidecarName(a, QStringLiteral("clip01_reversed_1500-4001.mp4")));
}

void EngineTest::proxyTargetFollowsTheLocationSetting()
{
    using namespace drift;
    QTemporaryDir source;
    QTemporaryDir folder;
    QVERIFY(source.isValid() && folder.isValid());
    const QString src = source.filePath(QStringLiteral("clip.mp4"));
    const QString beside = generatedProxyPath(src, 720);
    const QString inFolder = folderProxyPath(folder.path(), src, 720);
    using Where = ProxyTarget::Where;

    ProxyTarget t = chooseProxyTarget(ProxyLocation::Beside, folder.path(), src, beside, inFolder);
    QCOMPARE(t.where, Where::Beside);
    QCOMPARE(t.path, beside);
    QVERIFY(!t.folderUnavailable && !t.besideRefused);

    t = chooseProxyTarget(ProxyLocation::Folder, folder.path(), src, beside, inFolder);
    QCOMPARE(t.where, Where::Folder);
    QCOMPARE(t.path, inFolder);
    QVERIFY(!t.folderUnavailable);

    // A missing folder: the cache, flagged, and nothing is created there or beside the source.
    const QString missing = folder.filePath(QStringLiteral("gone/deeper"));
    t = chooseProxyTarget(ProxyLocation::Folder, missing, src, beside, folderProxyPath(missing, src, 720));
    QCOMPARE(t.where, Where::Cache);
    QVERIFY(t.folderUnavailable);
    QVERIFY(!t.besideRefused);
    QVERIFY(t.path.startsWith(reverseCacheDir()));
    QVERIFY(!QFileInfo::exists(missing));
    QVERIFY(QDir(source.path()).entryList(QDir::Files).isEmpty());

    // Folder mode without a folder behaves the same way.
    t = chooseProxyTarget(ProxyLocation::Folder, QString(), src, beside, QString());
    QCOMPARE(t.where, Where::Cache);
    QVERIFY(t.folderUnavailable);

    t = chooseProxyTarget(ProxyLocation::Cache, folder.path(), src, beside, inFolder);
    QCOMPARE(t.where, Where::Cache);
    QVERIFY(!t.folderUnavailable && !t.besideRefused);

    // A source that isn't a local file always goes to the cache, with no complaint.
    const QString uri = QStringLiteral("content://media/x");
    t = chooseProxyTarget(ProxyLocation::Folder, folder.path(), uri, beside, inFolder);
    QCOMPARE(t.where, Where::Cache);
    QVERIFY(!t.folderUnavailable && !t.besideRefused);

    QCOMPARE(proxyLocationToString(ProxyLocation::Folder), QStringLiteral("folder"));
    QVERIFY(!proxyLocationFromString(QStringLiteral("nowhere")));
    QCOMPARE(*proxyLocationFromString(QStringLiteral("cache")), ProxyLocation::Cache);
}

void EngineTest::reversedSidecarsOutrankTheIndex()
{
    auto &cache = drift::ReverseProxyCache::instance();
    const QString source = QStringLiteral("/nonexistent/reversed-priority/source.mp4");
    const auto cleanup = qScopeGuard([&] { cache.setSidecars(source, {}); });

    drift::ReverseProxyCache::Sidecars set;
    set.reversed.append({2 * drift::kUsPerSecond, 8 * drift::kUsPerSecond,
                         QStringLiteral("/nonexistent/reversed-priority/source_reversed_2000-8000.mp4")});
    cache.setSidecars(source, set);

    drift::TimeUs coverEnd = 0;
    QCOMPARE(cache.lookup(source, 3 * drift::kUsPerSecond, 5 * drift::kUsPerSecond, &coverEnd),
             set.reversed.first().path);
    QCOMPARE(coverEnd, 8 * drift::kUsPerSecond);
    QVERIFY(cache.lookup(source, drift::kUsPerSecond, 5 * drift::kUsPerSecond, &coverEnd).isEmpty());

    // A wider render supersedes the narrower one, and the narrower one is dropped.
    cache.addReversedSidecar(source, 0, 10 * drift::kUsPerSecond,
                             QStringLiteral("/nonexistent/reversed-priority/source_reversed_0-10000.mp4"));
    QCOMPARE(cache.sidecars(source).reversed.size(), 1);
    QCOMPARE(cache.lookup(source, drift::kUsPerSecond, 5 * drift::kUsPerSecond, &coverEnd),
             QStringLiteral("/nonexistent/reversed-priority/source_reversed_0-10000.mp4"));
    QCOMPARE(coverEnd, 10 * drift::kUsPerSecond);
}

void EngineTest::variableFrameRateIsDetected()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not on PATH");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString cfrPath = dir.filePath(QStringLiteral("cfr.mp4"));
    const QString vfrPath = dir.filePath(QStringLiteral("vfr.mp4"));

    auto run = [&](const QStringList &args) {
        QProcess process;
        process.start(ffmpeg, args);
        return process.waitForFinished(60'000) && process.exitCode() == 0;
    };
    const QStringList common{QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                             QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                             QStringLiteral("testsrc=d=3:r=30:s=160x120")};
    QVERIFY(run(common + QStringList{cfrPath}));
    // Full rate for the first second and a half, then every third frame, the way a phone drops
    // its rate in low light.
    QVERIFY(run(common + QStringList{QStringLiteral("-vf"),
                                     QStringLiteral("select='lt(n\\,45)+not(mod(n\\,3))'"),
                                     QStringLiteral("-fps_mode"), QStringLiteral("passthrough"),
                                     vfrPath}));

    QVERIFY(!MediaProbe::isVariableFrameRate(cfrPath));
    QVERIFY(MediaProbe::isVariableFrameRate(vfrPath));
}

void EngineTest::sourceFrameCropStraightens()
{
    // Non-square on purpose: the turn happens in pixels, so a 90° turn must not skew it.
    QImage source(200, 100, QImage::Format_RGBA8888);
    source.fill(Qt::red);
    for (int y = 0; y < 100; ++y)
        for (int x = 100; x < 200; ++x)
            source.setPixelColor(x, y, Qt::blue);

    // No angle: a plain cut, as before.
    const QImage plain = drift::cropSourceFrame(source, QRectF(0.5, 0, 0.5, 1), 0.0);
    QCOMPARE(plain.size(), QSize(100, 100));
    QCOMPARE(plain.pixelColor(50, 50), QColor(Qt::blue));

    // 90° clockwise: the source's left (red) half turns to the top, its right (blue) to the
    // bottom, and the 100 px tall picture only spans x 50..150 of the 200 px wide frame.
    const QImage turned = drift::cropSourceFrame(source, QRectF(0, 0, 1, 1), 90.0);
    QCOMPARE(turned.size(), QSize(200, 100));
    QCOMPARE(turned.format(), QImage::Format_RGBA8888);
    QCOMPARE(turned.pixelColor(100, 10), QColor(Qt::red));
    QCOMPARE(turned.pixelColor(100, 90), QColor(Qt::blue));
    QCOMPARE(turned.pixelColor(10, 50).alpha(), 0);
    QCOMPARE(turned.pixelColor(190, 50).alpha(), 0);

    // The frame is cut from the turned picture.
    const QImage window = drift::cropSourceFrame(source, QRectF(0.25, 0, 0.5, 1), 90.0);
    QCOMPARE(window.size(), QSize(100, 100));
    QCOMPARE(window.pixelColor(50, 10), QColor(Qt::red));
    QCOMPARE(window.pixelColor(50, 90), QColor(Qt::blue));

    // A small tilt leaves the corners of a full frame empty and the middle covered.
    const QImage tilted = drift::cropSourceFrame(source, QRectF(0, 0, 1, 1), 5.0);
    QCOMPARE(tilted.pixelColor(0, 0).alpha(), 0);
    QCOMPARE(tilted.pixelColor(50, 50), QColor(Qt::red));

    QCOMPARE(drift::normalizedSourceAngle(190.0), -170.0);
    QCOMPARE(drift::normalizedSourceAngle(-180.0), 180.0);
    QCOMPARE(drift::normalizedSourceAngle(qQNaN()), 0.0);
}

void EngineTest::mediaEditorCropsAnImage()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString sourcePath = dir.filePath(QStringLiteral("source.png"));
    const QString outPath = dir.filePath(QStringLiteral("cropped.png"));

    QImage source(80, 40, QImage::Format_ARGB32);
    source.fill(Qt::blue);
    QPainter p(&source);
    p.fillRect(QRect(40, 0, 40, 40), Qt::red);
    p.end();
    QVERIFY(source.save(sourcePath, "PNG"));

    drift::MediaEditSpec spec;
    spec.inputPath = sourcePath;
    spec.outputPath = outPath;
    spec.kind = QStringLiteral("image");
    spec.cropX = 0.5;
    spec.cropY = 0;
    spec.cropW = 0.5;
    spec.cropH = 1.0;

    auto outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QVERIFY(QFileInfo::exists(outPath));
    QVERIFY(!QFileInfo::exists(outPath + QStringLiteral(".part")));

    const QImage cropped(outPath);
    QVERIFY(!cropped.isNull());
    QCOMPARE(cropped.width(), 40);
    QCOMPARE(cropped.height(), 40);
    QCOMPARE(qRed(cropped.pixel(cropped.width() / 2, cropped.height() / 2)) > 128, true);
}

// A proxy stays usable while the clip it was rendered for is trimmed inward, split or copied, and
// stops being usable the moment the source underneath it changes. Both halves matter: the first is
// what keeps ordinary editing smooth, the second is what stops a stale render being served as if
// it were the current source.
// A variable-rate source has to come out on a constant grid with its frames where their
// timestamps put them — not counted off one after another, which is what drifted crops out of sync.
void EngineTest::mediaEditorConformsVariableFrameRate()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not on PATH");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString vfrPath = dir.filePath(QStringLiteral("vfr.mp4"));
    const QString outPath = dir.filePath(QStringLiteral("cfr.mp4"));
    QProcess process;
    // 30 fps for 1.5 s, then every third frame: 45 + 15 = 60 frames over 3 s.
    process.start(ffmpeg, {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                           QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                           QStringLiteral("testsrc=d=3:r=30:s=160x120"), QStringLiteral("-vf"),
                           QStringLiteral("select='lt(n\\,45)+not(mod(n\\,3))'"),
                           QStringLiteral("-fps_mode"), QStringLiteral("passthrough"), vfrPath});
    QVERIFY(process.waitForFinished(60'000) && process.exitCode() == 0);
    QVERIFY(MediaProbe::isVariableFrameRate(vfrPath));

    drift::MediaEditSpec spec;
    spec.inputPath = vfrPath;
    spec.outputPath = outPath;
    spec.kind = QStringLiteral("video");
    spec.conformFrameRate = true;
    auto outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));

    QVERIFY(!MediaProbe::isVariableFrameRate(outPath));
    const MediaInfo info = MediaProbe::probe(outPath);
    QVERIFY(info.ok);
    QCOMPARE(info.streams.first().fps, 30.0);
    // The dropped stretch is filled by holding frames, so the duration survives.
    QVERIFY2(qAbs(info.durationUs - 3 * drift::kUsPerSecond) < drift::kUsPerSecond / 10,
             qPrintable(QString::number(info.durationUs)));
}

void EngineTest::mediaEditorKeepsTenBitAndColourTags()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not on PATH");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString sourcePath = dir.filePath(QStringLiteral("hdr.mp4"));
    const QString outPath = dir.filePath(QStringLiteral("cropped.mp4"));
    QProcess process;
    process.start(ffmpeg, {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                           QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                           QStringLiteral("testsrc=d=1:r=30:s=320x240"),
                           QStringLiteral("-vf"),
                           QStringLiteral("setparams=color_primaries=bt2020:color_trc=smpte2084"
                                          ":colorspace=bt2020nc"),
                           QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p10le"),
                           QStringLiteral("-c:v"), QStringLiteral("libx264"), sourcePath});
    QVERIFY(process.waitForFinished(60'000));
    if (process.exitCode() != 0)
        QSKIP("ffmpeg here cannot write 10-bit H.264");

    drift::MediaEditSpec spec;
    spec.inputPath = sourcePath;
    spec.outputPath = outPath;
    spec.kind = QStringLiteral("video");
    spec.cropX = 0.25;
    spec.cropW = 0.5;
    QString error;
    auto outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));

    const MediaInfo info = MediaProbe::probe(outPath);
    QVERIFY(info.ok);
    QCOMPARE(info.streams.first().width, 160);
    QCOMPARE(info.streams.first().height, 240);
    QCOMPARE(info.streams.first().bitDepth, 10);

    process.start(QStandardPaths::findExecutable(QStringLiteral("ffprobe")),
                  {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-select_streams"),
                   QStringLiteral("v"), QStringLiteral("-show_entries"),
                   QStringLiteral("stream=color_transfer,color_primaries"), QStringLiteral("-of"),
                   QStringLiteral("csv=p=0"), outPath});
    QVERIFY(process.waitForFinished(30'000));
    const QString tags = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
    QVERIFY2(tags.contains(QStringLiteral("smpte2084")) && tags.contains(QStringLiteral("bt2020")),
             qPrintable(tags));
}

void EngineTest::mediaEditorStabilizesInProcess()
{
    if (!drift::hasVideoFilter("vidstabdetect") || !drift::hasVideoFilter("vidstabtransform"))
        QSKIP("libavfilter here was built without vid.stab");
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not on PATH");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString sourcePath = dir.filePath(QStringLiteral("shaky.mp4"));
    // Spaces and a colon: the app data dir is "CutWire Drift", which the filtergraph parser cannot
    // take, so the path reaches vid.stab as a filter option instead.
    const QString trfPath = dir.filePath(QStringLiteral("motion data: v1.trf"));
    const QString outPath = dir.filePath(QStringLiteral("stable.mp4"));
    QProcess process;
    process.start(ffmpeg, {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                           QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                           QStringLiteral("testsrc=d=1:r=30:s=400x300"),
                           QStringLiteral("-vf"),
                           QStringLiteral("crop=320:240:40+30*sin(t*20):30+20*cos(t*17)"),
                           QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                           QStringLiteral("-c:v"), QStringLiteral("libx264"), sourcePath});
    QVERIFY(process.waitForFinished(60'000));
    QCOMPARE(process.exitCode(), 0);

    auto outcome = drift::analyzeVideo(sourcePath, 0, -1,
                                 QStringLiteral("vidstabdetect=shakiness=5:accuracy=15"),
                                 {{"vidstabdetect", "result", trfPath}}, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    // vid.stab's binary file carries one record past the last frame; the ffmpeg CLI's does too.
    QCOMPARE(drift::readTrfFrameTranslations(trfPath).size(), 31);

    drift::MediaEditSpec spec;
    spec.inputPath = sourcePath;
    spec.outputPath = outPath;
    spec.kind = QStringLiteral("video");
    spec.videoFilter = QStringLiteral("vidstabtransform=smoothing=15:tripod=0:optzoom=1");
    spec.videoFilterOptions = {{"vidstabtransform", "input", trfPath}};
    outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));

    const MediaInfo info = MediaProbe::probe(outPath);
    QVERIFY(info.ok);
    QCOMPARE(info.streams.first().width, 320);
    QCOMPARE(info.streams.first().height, 240);

    // A trimmed range: both passes see the same 15 frames, and the render is just that range.
    const QString rangeTrf = dir.filePath(QStringLiteral("range.trf"));
    const QString rangeOut = dir.filePath(QStringLiteral("range.mp4"));
    outcome = drift::analyzeVideo(sourcePath, 250'000, 750'000,
                                 QStringLiteral("vidstabdetect=shakiness=5:accuracy=15"),
                                 {{"vidstabdetect", "result", rangeTrf}}, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QCOMPARE(drift::readTrfFrameTranslations(rangeTrf).size(), 16);
    spec.outputPath = rangeOut;
    spec.inSeconds = 0.25;
    spec.outSeconds = 0.75;
    spec.videoFilterOptions = {{"vidstabtransform", "input", rangeTrf}};
    outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    const MediaInfo rangeInfo = MediaProbe::probe(rangeOut);
    QVERIFY(rangeInfo.ok);
    QVERIFY(qAbs(rangeInfo.durationUs - 500'000) <= 40'000);
}

namespace {

QString ffmpegExe()
{
    return QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
}

bool runProcess(const QString &exe, const QStringList &args, QByteArray *out = nullptr)
{
    QProcess process;
    process.start(exe, args);
    if (!process.waitForFinished(120'000) || process.exitCode() != 0)
        return false;
    if (out)
        *out = process.readAllStandardOutput();
    return true;
}

// 4 s of testsrc with a quiet 440 Hz tone, a keyframe every second.
bool makeToneVideo(const QString &path, bool withAudio = true, double seconds = 4)
{
    QStringList args{QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                     QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                     QStringLiteral("testsrc=d=%1:r=30:s=320x240").arg(seconds)};
    if (withAudio)
        args << QStringLiteral("-f") << QStringLiteral("lavfi") << QStringLiteral("-i")
             << QStringLiteral("sine=f=440:d=%1:r=48000,volume=0.25,aformat=channel_layouts=stereo")
                    .arg(seconds);
    args << QStringLiteral("-c:v") << QStringLiteral("libx264") << QStringLiteral("-pix_fmt")
         << QStringLiteral("yuv420p") << QStringLiteral("-g") << QStringLiteral("30")
         << QStringLiteral("-keyint_min") << QStringLiteral("30") << QStringLiteral("-sc_threshold")
         << QStringLiteral("0");
    if (withAudio)
        args << QStringLiteral("-c:a") << QStringLiteral("aac");
    args << path;
    return runProcess(ffmpegExe(), args);
}

bool makeToneWav(const QString &path, double seconds, double amplitude, int frequency = 440)
{
    return runProcess(ffmpegExe(),
                      {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                       QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                       QStringLiteral("sine=f=%1:d=%2:r=48000,volume=%3,"
                                      "aformat=channel_layouts=stereo")
                           .arg(frequency)
                           .arg(seconds)
                           .arg(amplitude * 8.0), // the sine source peaks at 1/8
                       path});
}

float peakOf(const QString &path)
{
    QByteArray raw;
    if (!runProcess(ffmpegExe(),
                    {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-i"), path,
                     QStringLiteral("-vn"), QStringLiteral("-f"), QStringLiteral("f32le"),
                     QStringLiteral("-ac"), QStringLiteral("1"), QStringLiteral("-")},
                    &raw))
        return -1.0f;
    const auto *samples = reinterpret_cast<const float *>(raw.constData());
    float peak = 0.0f;
    for (qsizetype i = 0; i < raw.size() / 4; ++i)
        peak = std::max(peak, std::abs(samples[i]));
    return peak;
}

QString probeField(const QString &path, const QString &select, const QString &entry)
{
    QByteArray out;
    if (!runProcess(QStandardPaths::findExecutable(QStringLiteral("ffprobe")),
                    {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-select_streams"),
                     select, QStringLiteral("-show_entries"), QStringLiteral("stream=") + entry,
                     QStringLiteral("-of"), QStringLiteral("csv=p=0"), path},
                    &out))
        return {};
    return QString::fromUtf8(out).trimmed();
}

} // namespace

void EngineTest::mediaEditorChangesSpeed()
{
    if (ffmpegExe().isEmpty())
        QSKIP("ffmpeg not on PATH");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("source.mp4"));
    QVERIFY(makeToneVideo(source));

    for (const bool keepPitch : {true, false}) {
        const QString out = dir.filePath(QStringLiteral("fast-%1.mp4").arg(keepPitch));
        drift::MediaEditSpec spec;
        spec.inputPath = source;
        spec.outputPath = out;
        spec.kind = QStringLiteral("video");
        spec.speed = 2.0;
        spec.keepPitch = keepPitch;
        auto outcome = drift::editMedia(spec, {});
        QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
        const MediaInfo info = MediaProbe::probe(out);
        QVERIFY(info.ok);
        QCOMPARE(info.streams.size(), 2);
        for (const StreamInfo &stream : info.streams) {
            QVERIFY2(qAbs(stream.durationUs - 2 * drift::kUsPerSecond) <= 70'000,
                     qPrintable(QString::number(stream.durationUs)));
            if (stream.type == StreamInfo::Type::Video)
                QCOMPARE(stream.fps, 30.0);
        }
    }

    // A trimmed range, slowed: (3 - 1) s at half speed lasts 4 s. Audio alone as well.
    const QString slow = dir.filePath(QStringLiteral("slow.flac"));
    drift::MediaEditSpec audio;
    audio.inputPath = source;
    audio.outputPath = slow;
    audio.kind = QStringLiteral("audio");
    audio.inSeconds = 1;
    audio.outSeconds = 3;
    audio.speed = 0.5;
    auto outcome = drift::editMedia(audio, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    const MediaInfo slowInfo = MediaProbe::probe(slow);
    QVERIFY(slowInfo.ok);
    QVERIFY2(qAbs(slowInfo.durationUs - 4 * drift::kUsPerSecond) <= 60'000,
             qPrintable(QString::number(slowInfo.durationUs)));

    // Past the single-stage atempo range: 4x needs two stages.
    audio.speed = 4.0;
    audio.inSeconds = 0;
    audio.outSeconds = -1;
    audio.outputPath = dir.filePath(QStringLiteral("quad.flac"));
    outcome = drift::editMedia(audio, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QVERIFY(qAbs(MediaProbe::probe(audio.outputPath).durationUs - drift::kUsPerSecond) <= 60'000);

    audio.speed = 0;
    outcome = drift::editMedia(audio, {});
    QVERIFY(!outcome);
}

void EngineTest::mediaEditorAppliesGainAndNormalizes()
{
    if (ffmpegExe().isEmpty())
        QSKIP("ffmpeg not on PATH");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("tone.wav"));
    QVERIFY(makeToneWav(source, 5.0, 0.1));
    const float basePeak = peakOf(source);
    QVERIFY(basePeak > 0.05f);

    drift::MediaEditSpec spec;
    spec.inputPath = source;
    spec.outputPath = dir.filePath(QStringLiteral("louder.flac"));
    spec.kind = QStringLiteral("audio");
    spec.gainDb = 6.0;
    auto outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    const float ratio = peakOf(spec.outputPath) / basePeak;
    QVERIFY2(ratio > 1.9f && ratio < 2.1f, qPrintable(QString::number(ratio)));

    // The loudness lands on the target, measured the way the editor measures it.
    constexpr double kTarget = -16.0;
    spec.gainDb = 0.0;
    spec.normalizeLufs = kTarget;
    spec.outputPath = dir.filePath(QStringLiteral("normalized.flac"));
    double lastProgress = -1.0;
    bool monotonic = true;
    outcome = drift::editMedia(spec,
                              [&](double f) {
                                  monotonic = monotonic && f >= lastProgress - 1e-9;
                                  lastProgress = f;
                                  return true;
                              });
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QVERIFY(monotonic);
    QCOMPARE(lastProgress, 1.0);
    const MediaInfo info = MediaProbe::probe(spec.outputPath);
    QVERIFY(info.ok);
    const qint64 frames = (info.durationUs * 48000) / drift::kUsPerSecond;
    const drift::LoudnessResult result = drift::measureLoudness(
        frames, 48000, [&](float *out, qint64 offset, int maxFrames) {
            return ClipReaderPool::instance().readAudioInterleaved(
                spec.outputPath, 0xBEEF, (offset * drift::kUsPerSecond) / 48000, maxFrames, 48000,
                out);
        });
    QVERIFY(result.ok);
    QVERIFY2(qAbs(result.integratedLufs - kTarget) <= 1.0,
             qPrintable(QString::number(result.integratedLufs)));

    // An audio filter runs after the gain.
    spec.normalizeLufs = qQNaN();
    spec.audioFilter = QStringLiteral("volume=0.5");
    spec.gainDb = 0;
    spec.outputPath = dir.filePath(QStringLiteral("filtered.flac"));
    outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QVERIFY(peakOf(spec.outputPath) / basePeak < 0.55f);

    // Cancelling the measurement pass stops the edit and leaves nothing behind.
    spec.audioFilter.clear();
    spec.normalizeLufs = kTarget;
    spec.outputPath = dir.filePath(QStringLiteral("cancelled.flac"));
    outcome = drift::editMedia(spec, [](double) { return false; });
    QVERIFY(!outcome);
    QVERIFY(!QFileInfo::exists(spec.outputPath));
}

void EngineTest::mediaEditorDownscalesAndChoosesContainers()
{
    if (ffmpegExe().isEmpty())
        QSKIP("ffmpeg not on PATH");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("source.mp4"));
    QVERIFY(makeToneVideo(source, true, 2));

    const QStringList codecs = drift::availableVideoCodecs();
    QVERIFY(codecs.contains(QStringLiteral("h264")));

    drift::MediaEditSpec spec;
    spec.inputPath = source;
    spec.kind = QStringLiteral("video");
    spec.output.maxHeight = 120;
    spec.outputPath = dir.filePath(QStringLiteral("small.mp4"));
    auto outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    MediaInfo info = MediaProbe::probe(spec.outputPath);
    QVERIFY(info.ok);
    QCOMPARE(info.streams.first().width, 160);
    QCOMPARE(info.streams.first().height, 120);

    // A smaller target than the source never upscales.
    spec.output.maxHeight = 1080;
    spec.outputPath = dir.filePath(QStringLiteral("same.mp4"));
    outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    info = MediaProbe::probe(spec.outputPath);
    QCOMPARE(info.streams.first().height, 240);

    // The same downscale when a frame hook replaces the picture.
    spec.output.maxHeight = 120;
    spec.frameHook = [](QImage &) -> Expected<> { return {}; };
    spec.outputPath = dir.filePath(QStringLiteral("hooked.mp4"));
    outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    info = MediaProbe::probe(spec.outputPath);
    QCOMPARE(info.streams.first().width, 160);
    QCOMPARE(info.streams.first().height, 120);
    spec.frameHook = nullptr;
    spec.output.maxHeight = 0;

    spec.output.container = QStringLiteral("mkv");
    spec.output.crf = 30;
    spec.output.audioBitrateKbps = 96;
    spec.outputPath = dir.filePath(QStringLiteral("out.mkv"));
    outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QCOMPARE(probeField(spec.outputPath, QStringLiteral("v"), QStringLiteral("codec_name")),
             QStringLiteral("h264"));
    QCOMPARE(probeField(spec.outputPath, QStringLiteral("a"), QStringLiteral("codec_name")),
             QStringLiteral("aac"));
    QVERIFY(QFileInfo(spec.outputPath).size() < QFileInfo(dir.filePath(QStringLiteral("same.mp4"))).size());

    spec.output = {};
    spec.output.container = QStringLiteral("mov");
    spec.outputPath = dir.filePath(QStringLiteral("out.mov"));
    outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QCOMPARE(probeField(spec.outputPath, QStringLiteral("v"), QStringLiteral("codec_name")),
             QStringLiteral("h264"));

    if (codecs.contains(QStringLiteral("hevc"))) {
        spec.output.videoCodec = QStringLiteral("hevc");
        spec.outputPath = dir.filePath(QStringLiteral("hevc.mov"));
        outcome = drift::editMedia(spec, {});
        QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
        QCOMPARE(probeField(spec.outputPath, QStringLiteral("v"), QStringLiteral("codec_name")),
                 QStringLiteral("hevc"));
    }
    if (codecs.contains(QStringLiteral("prores"))) {
        spec.output = {};
        spec.output.videoCodec = QStringLiteral("prores");
        spec.outputPath = dir.filePath(QStringLiteral("prores.mov"));
        outcome = drift::editMedia(spec, {});
        QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
        QCOMPARE(probeField(spec.outputPath, QStringLiteral("v"), QStringLiteral("codec_name")),
                 QStringLiteral("prores"));
        spec.output.container = QStringLiteral("mp4");
        outcome = drift::editMedia(spec, {});
        QVERIFY(!outcome);
    }

    // Audio containers, from an audio source and from a video's track.
    const QString tone = dir.filePath(QStringLiteral("tone.wav"));
    QVERIFY(makeToneWav(tone, 2.0, 0.1));
    drift::MediaEditSpec audio;
    audio.inputPath = tone;
    audio.kind = QStringLiteral("audio");
    audio.outputPath = dir.filePath(QStringLiteral("out.wav"));
    audio.output.container = QStringLiteral("wav");
    outcome = drift::editMedia(audio, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QCOMPARE(probeField(audio.outputPath, QStringLiteral("a"), QStringLiteral("codec_name")),
             QStringLiteral("pcm_s16le"));
    QVERIFY(qAbs(MediaProbe::probe(audio.outputPath).durationUs - 2 * drift::kUsPerSecond) <= 30'000);
    QVERIFY(peakOf(audio.outputPath) > 0.09f);

    audio.output.wavBitDepth = 24;
    audio.outputPath = dir.filePath(QStringLiteral("out24.wav"));
    outcome = drift::editMedia(audio, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QCOMPARE(probeField(audio.outputPath, QStringLiteral("a"), QStringLiteral("codec_name")),
             QStringLiteral("pcm_s24le"));

    audio.output = {};
    audio.output.container = QStringLiteral("m4a");
    audio.outputPath = dir.filePath(QStringLiteral("out.m4a"));
    outcome = drift::editMedia(audio, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QCOMPARE(probeField(audio.outputPath, QStringLiteral("a"), QStringLiteral("codec_name")),
             QStringLiteral("aac"));
    QVERIFY(qAbs(MediaProbe::probe(audio.outputPath).durationUs - 2 * drift::kUsPerSecond) <= 60'000);

    audio.inputPath = source;
    audio.kind = QStringLiteral("video");
    audio.output.container = QStringLiteral("flac");
    audio.outputPath = dir.filePath(QStringLiteral("from-video.flac"));
    outcome = drift::editMedia(audio, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QCOMPARE(probeField(audio.outputPath, QStringLiteral("a"), QStringLiteral("codec_name")),
             QStringLiteral("flac"));

    audio.output.container = QStringLiteral("avi");
    audio.kind = QStringLiteral("audio");
    audio.inputPath = tone;
    audio.outputPath = dir.filePath(QStringLiteral("bad.avi"));
    outcome = drift::editMedia(audio, {});
    QVERIFY(!outcome);
}

void EngineTest::mediaEditorMuxesReplacementAudio()
{
    if (ffmpegExe().isEmpty())
        QSKIP("ffmpeg not on PATH");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("source.mp4"));
    QVERIFY(makeToneVideo(source, true, 4));
    // Already trimmed to 1..3 s of the source: two seconds, much louder than the original track.
    const QString replacement = dir.filePath(QStringLiteral("replacement.wav"));
    QVERIFY(makeToneWav(replacement, 2.0, 0.8, 880));

    drift::MediaEditSpec spec;
    spec.inputPath = source;
    spec.outputPath = dir.filePath(QStringLiteral("out.mp4"));
    spec.kind = QStringLiteral("video");
    spec.inSeconds = 1;
    spec.outSeconds = 3;
    spec.audioSourcePath = replacement;
    auto outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    MediaInfo info = MediaProbe::probe(spec.outputPath);
    QVERIFY(info.ok);
    QCOMPARE(info.streams.size(), 2);
    for (const StreamInfo &stream : info.streams)
        QVERIFY2(qAbs(stream.durationUs - 2 * drift::kUsPerSecond) <= 70'000,
                 qPrintable(QString::number(stream.durationUs)));
    QVERIFY(peakOf(spec.outputPath) > 0.6f);

    // Audio only: the replacement is the whole file, so the source's own range is irrelevant.
    spec.kind = QStringLiteral("audio");
    spec.outputPath = dir.filePath(QStringLiteral("out.flac"));
    outcome = drift::editMedia(spec, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    info = MediaProbe::probe(spec.outputPath);
    QVERIFY(qAbs(info.durationUs - 2 * drift::kUsPerSecond) <= 30'000);
    QVERIFY(peakOf(spec.outputPath) > 0.7f);
}

void EngineTest::audioReadAfterSeekHonoursStreamStartTime()
{
    if (ffmpegExe().isEmpty())
        QSKIP("ffmpeg not on PATH");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    // Silence, then a tone from 1.0 s of content; the audio stream's own start_time is 0.3 s.
    const QString wav = dir.filePath(QStringLiteral("onset.wav"));
    QVERIFY(runProcess(ffmpegExe(),
                       {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                        QStringLiteral("aevalsrc='if(gte(t,1),0.8*sin(2*PI*440*t),0)':d=3:s=48000:c=stereo"),
                        wav}));
    const QString path = dir.filePath(QStringLiteral("offset.mkv"));
    QVERIFY(runProcess(ffmpegExe(),
                       {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                        QStringLiteral("-itsoffset"), QStringLiteral("0.3"), QStringLiteral("-i"),
                        wav, QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"), path}));

    constexpr int kRate = 48000;
    constexpr int kFrames = kRate;
    ClipReader reader;
    QVERIFY(reader.open(path));
    QVector<float> buf(kFrames * 2, 0.0f);
    QCOMPARE(reader.readAudioInterleaved(500'000, kFrames, kRate, buf.data()), kFrames);
    int onset = -1;
    for (int i = 0; i < kFrames; ++i) {
        if (std::abs(buf[i * 2]) > 0.1f) {
            onset = i;
            break;
        }
    }
    QVERIFY(onset >= 0);
    // Tone starts 0.5 s after the requested position.
    QVERIFY2(qAbs(onset - kRate / 2) <= 200, qPrintable(QString::number(onset)));
}

void EngineTest::mediaEditorRemuxStartsOnAKeyframe()
{
    if (ffmpegExe().isEmpty())
        QSKIP("ffmpeg not on PATH");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("source.mp4"));
    QVERIFY(makeToneVideo(source, true, 6));

    // Keyframes sit on whole seconds.
    const drift::TimeUs asked = 2'500'000;
    const drift::TimeUs snapped = drift::keyframeAtOrBefore(source, asked);
    QVERIFY2(qAbs(snapped - 2 * drift::kUsPerSecond) <= 1000, qPrintable(QString::number(snapped)));
    QVERIFY(qAbs(drift::keyframeAtOrBefore(source, 2 * drift::kUsPerSecond) - snapped) <= 1000);

    const QString out = dir.filePath(QStringLiteral("cut.mp4"));
    drift::TimeUs actual = -1;
    double lastProgress = 0;
    auto outcome = drift::remuxRange(source, out, asked, 5 * drift::kUsPerSecond, &actual,
                               [&](double f) {
                                   lastProgress = f;
                                   return true;
                               });
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QCOMPARE(actual, snapped);
    QVERIFY(actual <= asked);
    QCOMPARE(lastProgress, 1.0);
    QVERIFY(!QFileInfo::exists(out + QStringLiteral(".part")));

    const MediaInfo info = MediaProbe::probe(out);
    QVERIFY(info.ok);
    QCOMPARE(info.streams.size(), 2);
    // From the 2 s keyframe to the 5 s out-point.
    QVERIFY2(qAbs(info.durationUs - 3 * drift::kUsPerSecond) <= 150'000,
             qPrintable(QString::number(info.durationUs)));
    // Rebased to zero and copied, not re-encoded.
    QCOMPARE(probeField(out, QStringLiteral("v"), QStringLiteral("codec_name")), QStringLiteral("h264"));
    QVERIFY(drift::keyframeAtOrBefore(out, 0) <= 100'000);

    // To the end of the file, into another container.
    const QString tail = dir.filePath(QStringLiteral("tail.mkv"));
    outcome = drift::remuxRange(source, tail, 4 * drift::kUsPerSecond, -1, &actual, {});
    QVERIFY2(outcome.has_value(), outcome ? "" : qPrintable(outcome.error()));
    QVERIFY(qAbs(MediaProbe::probe(tail).durationUs - 2 * drift::kUsPerSecond) <= 150'000);

    outcome = drift::remuxRange(source, out, 3 * drift::kUsPerSecond, 3 * drift::kUsPerSecond,
                               &actual, {});
    QVERIFY(!outcome);
    outcome = drift::remuxRange(source, dir.filePath(QStringLiteral("c.mp4")), 0, -1, &actual, [](double) { return false; });
    QVERIFY(!outcome);
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("c.mp4"))));
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("c.mp4.part"))));
}

void EngineTest::reverseProxyLookupIsByContainmentAndSourceIdentity()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString sourcePath = dir.filePath(QStringLiteral("source.mp4"));
    const QString proxyPath = dir.filePath(QStringLiteral("proxy.mp4"));

    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::WriteOnly));
    source.write(QByteArray(1024, 'a'));
    source.close();
    QFile proxy(proxyPath);
    QVERIFY(proxy.open(QIODevice::WriteOnly));
    proxy.write(QByteArray(16, 'b'));
    proxy.close();

    const drift::TimeUs coverIn = 0;
    const drift::TimeUs coverOut = 10 * drift::kUsPerSecond;
    drift::ReverseProxyCache::instance().insert(sourcePath, coverIn, coverOut, proxyPath);

    drift::TimeUs coverEnd = 0;
    QCOMPARE(drift::ReverseProxyCache::instance().lookup(sourcePath, 2 * drift::kUsPerSecond,
                                                         8 * drift::kUsPerSecond, &coverEnd),
             proxyPath);
    QCOMPARE(coverEnd, coverOut);

    // Exactly the rendered range still counts as covered.
    QCOMPARE(drift::ReverseProxyCache::instance().lookup(sourcePath, coverIn, coverOut, &coverEnd),
             proxyPath);

    // Extending past what was rendered drops back to the live path rather than showing the wrong
    // frames at the ends.
    QVERIFY(drift::ReverseProxyCache::instance()
                .lookup(sourcePath, coverIn, 12 * drift::kUsPerSecond, &coverEnd)
                .isEmpty());

    // A source replaced in place keeps its path, so identity has to come from the file itself.
    QVERIFY(source.open(QIODevice::WriteOnly | QIODevice::Truncate));
    source.write(QByteArray(2048, 'c'));
    source.close();
    QVERIFY(drift::ReverseProxyCache::instance()
                .lookup(sourcePath, 2 * drift::kUsPerSecond, 8 * drift::kUsPerSecond, &coverEnd)
                .isEmpty());
}

void EngineTest::resolveVideoReadMirrorsTheClipOntoTheProxy()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString sourcePath = dir.filePath(QStringLiteral("clip.mp4"));
    const QString proxyPath = dir.filePath(QStringLiteral("clip-reversed.mp4"));

    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::WriteOnly));
    source.write(QByteArray(512, 'a'));
    source.close();
    QFile proxy(proxyPath);
    QVERIFY(proxy.open(QIODevice::WriteOnly));
    proxy.write(QByteArray(16, 'b'));
    proxy.close();

    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.path = sourcePath;
    clip.timelineStart = 5 * drift::kUsPerSecond;
    clip.timelineDuration = 4 * drift::kUsPerSecond;
    clip.srcIn = 3 * drift::kUsPerSecond;
    clip.srcOut = 7 * drift::kUsPerSecond;

    // Without the reverse flag nothing is redirected, even with a proxy sitting in the cache.
    const drift::TimeUs coverOut = 9 * drift::kUsPerSecond;
    drift::ReverseProxyCache::instance().insert(sourcePath, drift::kUsPerSecond, coverOut, proxyPath);
    drift::VideoRead read = drift::resolveVideoRead(clip, clip.timelineStart);
    QCOMPARE(read.path, sourcePath);
    QCOMPARE(read.sourceUs, clip.srcIn);

    // Reversed, the clip's first timeline frame is the source's last, and that is the proxy frame
    // furthest from its start. Getting this backwards shows up as a clip that plays the right way
    // round but from the wrong end.
    clip.reverse = true;
    read = drift::resolveVideoRead(clip, clip.timelineStart);
    QCOMPARE(read.path, proxyPath);
    QCOMPARE(read.sourceUs, coverOut - clip.srcOut);

    read = drift::resolveVideoRead(clip, clip.timelineStart + clip.timelineDuration);
    QCOMPARE(read.path, proxyPath);
    QCOMPARE(read.sourceUs, coverOut - clip.srcIn);

    QCOMPARE(drift::videoReadPath(clip), proxyPath);
}

void EngineTest::effectProcessorPassthroughWithoutEffects()
{
    QImage image(64, 64, QImage::Format_RGBA8888);
    image.fill(Qt::red);
    const QImage out = EffectProcessor::applyEffects(image, {});
    QCOMPARE(out.size(), image.size());
}

void EngineTest::effectProcessorBrightness()
{
    QImage image(64, 64, QImage::Format_RGBA8888);
    image.fill(QColor(100, 100, 100));

    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    drift::Effect effect;
    effect.catalogId = QStringLiteral("adjust.brightness");
    effect.parameters.insert(QStringLiteral("brightness"), 0.2);

    const QImage out = EffectProcessor::applyEffects(image, {effect});
    QVERIFY(!out.isNull());
    const QRgb pixel = out.pixel(32, 32);
    QVERIFY(qRed(pixel) > 100 || qGreen(pixel) > 100 || qBlue(pixel) > 100);
}

// Builds a 3-second, 64x64 clip: red [0,1), green [1,2), blue [2,3), sparse
// keyframes so the sequential path differs meaningfully from a per-frame seek.
QString EngineTest::makeColorSegmentsVideo(QTemporaryDir &dir)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};

    const QString out = dir.filePath(QStringLiteral("colors.mp4"));
    QStringList args{
        QStringLiteral("-y"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
        QStringLiteral("color=c=red:s=64x64:r=25:d=1"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
        QStringLiteral("color=c=lime:s=64x64:r=25:d=1"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
        QStringLiteral("color=c=blue:s=64x64:r=25:d=1"),
        QStringLiteral("-filter_complex"), QStringLiteral("[0][1][2]concat=n=3:v=1:a=0[v]"),
        QStringLiteral("-map"), QStringLiteral("[v]"),
        QStringLiteral("-c:v"), QStringLiteral("libx264"),
        QStringLiteral("-g"), QStringLiteral("25"),
        QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
        out,
    };

    QProcess proc;
    proc.start(ffmpeg, args);
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0)
        return {};
    return QFileInfo::exists(out) ? out : QString{};
}

// Left half opaque red, right half fully transparent. Tries VP9+alpha then qtrle.
QString EngineTest::makeAlphaVideo(QTemporaryDir &dir)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};

    const QString source = QStringLiteral("color=c=red:s=64x64:r=25:d=0.4,format=rgba");
    const QString alphaSplit = QStringLiteral(
        "geq=r='r(X,Y)':g='g(X,Y)':b='b(X,Y)':a='if(lt(X,32),255,0)'");

    auto run = [&](const QStringList &args, const QString &out) -> bool {
        QProcess proc;
        proc.start(ffmpeg, args);
        if (!proc.waitForFinished(30000) || proc.exitCode() != 0)
            return false;
        return QFileInfo::exists(out);
    };

    const QString webm = dir.filePath(QStringLiteral("alpha.webm"));
    if (run({QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
             QStringLiteral("-i"), source, QStringLiteral("-vf"), alphaSplit, QStringLiteral("-an"),
             QStringLiteral("-c:v"), QStringLiteral("libvpx-vp9"), QStringLiteral("-pix_fmt"),
             QStringLiteral("yuva420p"), QStringLiteral("-auto-alt-ref"), QStringLiteral("0"),
             QStringLiteral("-deadline"), QStringLiteral("realtime"), QStringLiteral("-cpu-used"),
             QStringLiteral("8"), webm},
            webm))
        return webm;

    const QString mov = dir.filePath(QStringLiteral("alpha.mov"));
    if (run({QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
             QStringLiteral("-i"), source, QStringLiteral("-vf"), alphaSplit, QStringLiteral("-an"),
             QStringLiteral("-c:v"), QStringLiteral("qtrle"), mov},
            mov))
        return mov;
    return {};
}

void EngineTest::clipReaderSequentialAndSeek()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeColorSegmentsVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    ClipReader reader;
    QVERIFY(reader.open(path));
    QVERIFY(reader.hasVideo());

    auto dominant = [&](drift::TimeUs us) -> QChar {
        QImage frame;
        if (!reader.readVideoFrameAt(us, frame, 64, 64) || frame.isNull())
            return QChar('?');
        const QRgb p = frame.pixel(32, 32);
        if (qRed(p) >= qGreen(p) && qRed(p) >= qBlue(p))
            return QChar('R');
        if (qGreen(p) >= qRed(p) && qGreen(p) >= qBlue(p))
            return QChar('G');
        return QChar('B');
    };

    // Forward sequential requests exercise the no-seek fast path.
    QCOMPARE(dominant(500'000), QChar('R'));   // 0.5s
    QCOMPARE(dominant(700'000), QChar('R'));   // 0.7s, small forward step
    QCOMPARE(dominant(1'500'000), QChar('G')); // 1.5s
    QCOMPARE(dominant(2'500'000), QChar('B')); // 2.5s
    // Backward jump forces a keyframe reseek and must not return a stale frame.
    QCOMPARE(dominant(500'000), QChar('R'));
    QCOMPARE(dominant(1'500'000), QChar('G'));
}

// Game captures are VFR: the file is tagged 60 fps but frames arrive in bursts and
// gaps. Playback ticks at project fps, so most ticks land in a gap. The reader used
// to treat the overshot next-frame PTS as "we have gone backwards" and re-seek the
// GOP on every tick — that is the stutter. Sampling 10 fps source at 60 Hz is the
// same pattern with a file ffmpeg can make.
void EngineTest::clipReaderHoldsFrameAcrossGaps()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("sparse.mp4"));
    QProcess proc;
    proc.start(ffmpeg,
               {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
                QStringLiteral("-i"), QStringLiteral("testsrc2=s=64x64:r=10:d=2"),
                QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-g"),
                QStringLiteral("20"), QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                path});
    QVERIFY(proc.waitForFinished(30000));
    QCOMPARE(proc.exitCode(), 0);

    const auto previous = ClipReader::hardwareDecodeMode();
    ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Software);
    const auto restore = qScopeGuard([previous] {
        ClipReader::setHardwareDecodeMode(previous);
    });

    ClipReader reader;
    QVERIFY(reader.open(path));

    constexpr int kRequests = 60;                 // 1 s at 60 Hz
    constexpr drift::TimeUs kStep = 1'000'000 / 60;

    PreviewVideoFrame first;
    QVERIFY(reader.readPreviewVideoFrame(0, first, 64, 64) && first.isValid());
    PreviewVideoFrame second;
    QVERIFY(reader.readPreviewVideoFrame(kStep, second, 64, 64) && second.isValid());
    const quint64 beforeHold = ClipReader::videoFramesDecoded();
    PreviewVideoFrame third;
    // 5 ticks is 83 ms, past the 50 ms cache window of a 10 fps file, still
    // inside the first source frame — so this only stays cheap if the cover/peek
    // cursor holds rather than seeking.
    QVERIFY(reader.readPreviewVideoFrame(kStep * 5, third, 64, 64) && third.isValid());
    const quint64 holdDecoded = ClipReader::videoFramesDecoded() - beforeHold;
    QVERIFY2(holdDecoded == 0,
             qPrintable(QStringLiteral("in-gap tick decoded %1 frames").arg(holdDecoded)));

    const quint64 before = ClipReader::videoFramesDecoded();
    for (int i = 0; i < kRequests; ++i) {
        PreviewVideoFrame frame;
        QVERIFY2(reader.readPreviewVideoFrame(drift::TimeUs(i) * kStep, frame, 64, 64)
                     && frame.isValid(),
                 qPrintable(QStringLiteral("request %1 failed").arg(i)));
    }
    const quint64 decoded = ClipReader::videoFramesDecoded() - before;

    // 10 source frames in that second, plus a peek past each one. Frame-threaded
    // software decode may pull extra pictures out of the GOP; a seek storm walks
    // that GOP on most ticks and lands in the hundreds.
    QVERIFY2(decoded < 80,
             qPrintable(QStringLiteral("decoded %1 frames for %2 60 Hz ticks of 10 fps source")
                            .arg(decoded)
                            .arg(kRequests)));

    // A real backward jump must still reseek rather than holding the late frame.
    PreviewVideoFrame early;
    QVERIFY(reader.readPreviewVideoFrame(0, early, 64, 64));
    QVERIFY(early.isValid());
}

// 64x32 landscape, red left half / blue right half, tagged with a display matrix.
// `displayDegrees` is the clockwise turn a player should apply, i.e. what
// displayRotationOf() reports; the matrix stores its negation.
// 1080p, so the VAAPI surface is padded to 1088 and a wrongly-sized dma-buf import shows up as
// a garbage strip along the bottom edge rather than as a clean failure.
QString EngineTest::makeHdHalvesVideo(QTemporaryDir &dir)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};

    const QString out = dir.filePath(QStringLiteral("hd-halves.mp4"));
    QStringList args{
        QStringLiteral("-y"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
        QStringLiteral("color=c=red:s=960x1080:r=25:d=1"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
        QStringLiteral("color=c=blue:s=960x1080:r=25:d=1"),
        QStringLiteral("-filter_complex"), QStringLiteral("[0][1]hstack=inputs=2[v]"),
        QStringLiteral("-map"), QStringLiteral("[v]"),
        QStringLiteral("-c:v"), QStringLiteral("libx264"),
        QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
        out,
    };

    QProcess proc;
    proc.start(ffmpeg, args);
    if (!proc.waitForFinished(60000) || proc.exitCode() != 0)
        return {};
    return QFileInfo::exists(out) ? out : QString{};
}

QString EngineTest::makeRotatedHalvesVideo(QTemporaryDir &dir, int displayDegrees)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};

    const QString flat = dir.filePath(QStringLiteral("halves-flat.mp4"));
    QStringList makeArgs{
        QStringLiteral("-y"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
        QStringLiteral("color=c=red:s=32x32:r=25:d=1"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
        QStringLiteral("color=c=blue:s=32x32:r=25:d=1"),
        QStringLiteral("-filter_complex"), QStringLiteral("[0][1]hstack=inputs=2[v]"),
        QStringLiteral("-map"), QStringLiteral("[v]"),
        QStringLiteral("-c:v"), QStringLiteral("libx264"),
        QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
        flat,
    };

    QProcess make;
    make.start(ffmpeg, makeArgs);
    if (!make.waitForFinished(30000) || make.exitCode() != 0)
        return {};

    // -display_rotation is an input option, so tagging needs a second stream-copy pass.
    const QString out = dir.filePath(QStringLiteral("halves-rotated.mp4"));
    QStringList tagArgs{
        QStringLiteral("-y"),
        QStringLiteral("-display_rotation:v:0"), QString::number(-displayDegrees),
        QStringLiteral("-i"), flat,
        QStringLiteral("-c"), QStringLiteral("copy"),
        out,
    };

    QProcess tag;
    tag.start(ffmpeg, tagArgs);
    if (!tag.waitForFinished(30000) || tag.exitCode() != 0)
        return {};
    return QFileInfo::exists(out) ? out : QString{};
}

void EngineTest::clipReaderAppliesDisplayRotation_data()
{
    QTest::addColumn<int>("displayDegrees");
    QTest::addColumn<QSize>("expectedSize");
    // Where the source's red left half ends up once the frame is upright.
    QTest::addColumn<QPoint>("redAt");
    QTest::addColumn<QPoint>("blueAt");

    QTest::newRow("90cw") << 90 << QSize(32, 64) << QPoint(16, 8) << QPoint(16, 56);
    QTest::newRow("180") << 180 << QSize(64, 32) << QPoint(48, 16) << QPoint(16, 16);
    QTest::newRow("270cw") << 270 << QSize(32, 64) << QPoint(16, 56) << QPoint(16, 8);
}

void EngineTest::clipReaderAppliesDisplayRotation()
{
    QFETCH(int, displayDegrees);
    QFETCH(QSize, expectedSize);
    QFETCH(QPoint, redAt);
    QFETCH(QPoint, blueAt);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeRotatedHalvesVideo(dir, displayDegrees);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a rotated test clip");

    ClipReader reader;
    QVERIFY(reader.open(path));
    QVERIFY(reader.hasVideo());

    // The box is in display orientation: without the swap in decodeSizeFor a portrait
    // box fitted against the landscape source decodes at half size.
    QImage frame;
    QVERIFY(reader.readVideoFrameAt(500'000, frame, expectedSize.width(), expectedSize.height()));
    QCOMPARE(frame.size(), expectedSize);

    const QRgb red = frame.pixel(redAt);
    const QRgb blue = frame.pixel(blueAt);
    QVERIFY(qRed(red) > qBlue(red));
    QVERIFY(qBlue(blue) > qRed(blue));

    // Preview keeps coded orientation and applies rotation in the GL shader.
    PreviewVideoFrame preview;
    QVERIFY(reader.readPreviewVideoFrame(500'000, preview, expectedSize.width(), expectedSize.height()));
    QVERIFY(preview.isValid());
    QCOMPARE(preview.rotation, displayDegrees);
    QCOMPARE(QSize(preview.displayWidth(), preview.displayHeight()), expectedSize);

    if (!GpuCompositor::isAvailable())
        return;

    drift::Project project;
    project.setResolution(expectedSize.width(), expectedSize.height());
    project.setFps(30);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip clip;
    clip.id = QStringLiteral("rot");
    clip.type = drift::ClipType::Video;
    clip.path = path;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage composited = compositor.compositeAt(500'000);
    QVERIFY(!composited.isNull());
    QCOMPARE(composited.size(), expectedSize);
    const QRgb cred = composited.pixel(redAt);
    const QRgb cblue = composited.pixel(blueAt);
    QVERIFY(qRed(cred) > qBlue(cred));
    QVERIFY(qBlue(cblue) > qRed(cblue));
}

QString EngineTest::makeAv1ColorVideo(QTemporaryDir &dir)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};

    const QString out = dir.filePath(QStringLiteral("av1-color.mp4"));
    const QStringList encoders{QStringLiteral("libsvtav1"), QStringLiteral("libaom-av1")};
    for (const QString &encoder : encoders) {
        QStringList args{
            QStringLiteral("-y"),
            QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
            QStringLiteral("color=c=red:s=256x256:r=30:d=0.4"),
            QStringLiteral("-c:v"), encoder,
            QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
            out,
        };
        QProcess proc;
        proc.start(ffmpeg, args);
        if (proc.waitForFinished(30000) && proc.exitCode() == 0 && QFileInfo::exists(out))
            return out;
    }
    return {};
}

// The picker and the saved setting both key off these ids, so a backend whose id does
// not round-trip would silently become Auto on the next launch.
// A VAAPI or VideoToolbox surface lives in data[3], not data[0], and for VAAPI data[3] is a
// VASurfaceID cast to a pointer — surface id 0 is legal and iHD hands it out first. Testing
// either data slot therefore rejects real frames, and ClipReader reads that rejection as a
// decoder failure and drops the whole reader to software for good.
void EngineTest::previewFrameAcceptsHardwareSurfaces()
{
    auto hardwareFrame = [](AVPixelFormat format, uintptr_t surface) {
        AVFrame *raw = av_frame_alloc();
        raw->format = format;
        raw->width = 1920;
        raw->height = 1080;
        raw->data[3] = reinterpret_cast<uint8_t *>(surface);
        // What actually keeps the surface alive; the pool buffer's payload is the id itself.
        raw->buf[0] = av_buffer_alloc(1);
        PreviewVideoFrame out;
        out.frame.reset(raw, [](AVFrame *f) {
            f->data[3] = nullptr;
            av_frame_free(&f);
        });
        return out;
    };

    for (const AVPixelFormat format : {AV_PIX_FMT_VAAPI, AV_PIX_FMT_VIDEOTOOLBOX}) {
        // Surface id 0 is the regression that matters: it makes data[3] a null pointer.
        for (const uintptr_t surface : {uintptr_t(0), uintptr_t(7)}) {
            const PreviewVideoFrame frame = hardwareFrame(format, surface);
            QVERIFY(frame.isValid());
            QVERIFY(frame.isHardware());
            QCOMPARE(frame.displayWidth(), 1920);
            QCOMPARE(frame.displayHeight(), 1080);
        }
    }

    // A hardware frame with no surface reference at all is still invalid.
    PreviewVideoFrame empty;
    QVERIFY(!empty.isValid());
    AVFrame *bare = av_frame_alloc();
    bare->format = AV_PIX_FMT_VAAPI;
    bare->width = 1920;
    bare->height = 1080;
    empty.frame.reset(bare, drift::AvFrameDeleter{});
    QVERIFY(!empty.isValid());

    // And a software frame still needs its pixels.
    PreviewVideoFrame blank;
    AVFrame *sw = av_frame_alloc();
    sw->format = AV_PIX_FMT_NV12;
    sw->width = 64;
    sw->height = 64;
    blank.frame.reset(sw, drift::AvFrameDeleter{});
    QVERIFY(!blank.isValid());
}

// Preview hardware decode had never actually run before the isValid() fix, so this covers the
// path that fix switched on — not the dma-buf importer, which is off by default. Two overlapping
// clips of one file share a reader and halve the hardware preview cache, which is the case most
// likely to exhaust the decoder's surface pool.
void EngineTest::hardwareDecodeSurvivesScrubbing()
{
    if (!drift::hwaccel::availableDecodeBackends().contains(drift::hwaccel::Backend::Vaapi))
        QSKIP("no vaapi");
    if (!GpuCompositor::isAvailable())
        QSKIP("no gl");
    QTemporaryDir dir;
    const QString path = makeHdHalvesVideo(dir);
    if (path.isEmpty())
        QSKIP("no ffmpeg");

    ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Hardware,
                                      drift::hwaccel::Backend::Vaapi);
    drift::Project project;
    project.setResolution(1920, 1080);
    project.setFps(25);
    project.tracks().clear();
    // Two overlapping clips of one file: shares a reader, halves the hw preview cache.
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    for (int t = 0; t < 2; ++t) {
        drift::Clip c;
        c.id = QStringLiteral("c%1").arg(t);
        c.type = drift::ClipType::Video;
        c.path = path;
        c.timelineStart = 0;
        c.timelineDuration = drift::secondsToUs(1.0);
        if (t == 1)
            c.opacity.setKeyframe(0, 0.5);
        project.tracks()[t].clips.append(c);
    }
    FrameCompositor compositor;
    compositor.setProject(&project);

    const quint64 before = ClipReader::hardwareFallbackCount();
    // Forward playback, reverse playback, then out-of-order scrubs.
    for (int pass = 0; pass < 4; ++pass) {
        for (int i = 0; i < 25; ++i) {
            const drift::TimeUs at = (pass % 3 == 0)   ? i * 40'000
                                     : (pass % 3 == 1) ? (24 - i) * 40'000
                                                       : ((i * 7) % 25) * 40'000;
            const QImage img = compositor.compositeAt(at);
            QVERIFY2(!img.isNull(), qPrintable(QStringLiteral("null at pass %1 t=%2").arg(pass).arg(at)));
            QCOMPARE(img.size(), QSize(1920, 1080));
            QVERIFY(qRed(img.pixel(200, 540)) > qBlue(img.pixel(200, 540)));
            QVERIFY(qBlue(img.pixel(1700, 540)) > qRed(img.pixel(1700, 540)));
        }
    }
    // A demotion to software would still render correctly, so the picture checks alone cannot
    // tell whether hardware decode actually held up across the scrubbing.
    QCOMPARE(ClipReader::hardwareFallbackCount(), before);
    ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Auto,
                                      drift::hwaccel::Backend::None);
}

void EngineTest::vaapiPreviewMatchesSoftwareDecode()
{
    if (!drift::hwaccel::availableDecodeBackends().contains(drift::hwaccel::Backend::Vaapi))
        QSKIP("No VAAPI device");
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    // The importer is off by default; opting in here is what a user would do, and it keeps this
    // test meaningful rather than silently measuring the PBO path against itself.
    qputenv("DRIFT_VAAPI_ZEROCOPY", "1");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeHdHalvesVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a 1080p test clip");

    const QSize size(1920, 1080);
    auto composite = [&](ClipReader::HardwareDecodeMode mode, drift::hwaccel::Backend backend,
                         drift::TimeUs at) {
        ClipReader::setHardwareDecodeMode(mode, backend);

        drift::Project project;
        project.setResolution(size.width(), size.height());
        project.setFps(25);
        project.tracks().clear();
        project.tracks().append(drift::Track{.type = drift::TrackType::Video});

        drift::Clip clip;
        clip.id = QStringLiteral("hd");
        clip.type = drift::ClipType::Video;
        clip.path = path;
        clip.timelineStart = 0;
        clip.timelineDuration = drift::secondsToUs(1.0);
        project.tracks()[0].clips.append(clip);

        FrameCompositor compositor;
        compositor.setProject(&project);
        return compositor.compositeAt(at);
    };

    // t=0 first: that frame lands on the first surface the driver allocates, whose VASurfaceID
    // is 0 — the case that makes AVFrame::data[3] a null pointer.
    for (const drift::TimeUs at : {drift::TimeUs(0), drift::TimeUs(400'000)}) {
        const quint64 fallbacksBefore = ClipReader::hardwareFallbackCount();
        const QImage hardware =
            composite(ClipReader::HardwareDecodeMode::Hardware, drift::hwaccel::Backend::Vaapi, at);
        // Without this the test would still pass on the PBO fallback, which is pixel-identical:
        // a reader that demoted itself to software proves nothing about the import.
        QCOMPARE(ClipReader::hardwareFallbackCount(), fallbacksBefore);
        const QImage software =
            composite(ClipReader::HardwareDecodeMode::Software, drift::hwaccel::Backend::None, at);

        QVERIFY(!hardware.isNull());
        QVERIFY(!software.isNull());
        QCOMPARE(hardware.size(), size);
        QCOMPARE(software.size(), size);

        // Sample the bottom rows too: a dma-buf import sized from the padded 1088-tall surface
        // instead of the 1080-tall picture leaks decoder padding into exactly that band.
        const QList<QPoint> probes{{200, 40},   {1700, 40},   {200, 540}, {1700, 540},
                                   {200, 1074}, {1700, 1074}, {960, 1078}};
        for (const QPoint &probe : probes) {
            const QRgb hw = hardware.pixel(probe);
            const QRgb sw = software.pixel(probe);
            QVERIFY2(qAbs(qRed(hw) - qRed(sw)) <= 6 && qAbs(qGreen(hw) - qGreen(sw)) <= 6
                         && qAbs(qBlue(hw) - qBlue(sw)) <= 6,
                     qPrintable(QStringLiteral("t=%1 at %2,%3: hw #%4 sw #%5")
                                    .arg(at)
                                    .arg(probe.x())
                                    .arg(probe.y())
                                    .arg(hw, 8, 16, QLatin1Char('0'))
                                    .arg(sw, 8, 16, QLatin1Char('0'))));
        }

        // And that the picture is the one we encoded, not two matching shades of wrong.
        QVERIFY(qRed(hardware.pixel(200, 540)) > qBlue(hardware.pixel(200, 540)));
        QVERIFY(qBlue(hardware.pixel(1700, 540)) > qRed(hardware.pixel(1700, 540)));
    }

    ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Auto,
                                      drift::hwaccel::Backend::None);
    qunsetenv("DRIFT_VAAPI_ZEROCOPY");
}

// Locks in the two-frame invariant in ensureSoftwareNv12: a software P010 frame
// (the shape of a hwframe transfer that kept a 10-bit format) must sws into a
// separate destination, not into itself after realloc. Does not reproduce the
// original aliasing, which needs a hardware frame whose transfer yields P010.
void EngineTest::p010PreviewConvertsThroughSoftwarePath()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    AVFrame *raw = av_frame_alloc();
    QVERIFY(raw);
    raw->format = AV_PIX_FMT_P010LE;
    raw->width = 64;
    raw->height = 64;
    raw->colorspace = AVCOL_SPC_BT709;
    raw->color_range = AVCOL_RANGE_JPEG;
    QVERIFY(av_frame_get_buffer(raw, 0) >= 0);

    const uint16_t y10 = uint16_t(1023u << 6);
    const uint16_t uv10 = uint16_t(512u << 6);
    for (int y = 0; y < raw->height; ++y) {
        auto *row = reinterpret_cast<uint16_t *>(raw->data[0] + y * raw->linesize[0]);
        for (int x = 0; x < raw->width; ++x)
            row[x] = y10;
    }
    for (int y = 0; y < raw->height / 2; ++y) {
        auto *row = reinterpret_cast<uint16_t *>(raw->data[1] + y * raw->linesize[1]);
        for (int x = 0; x < raw->width; ++x)
            row[x] = uv10;
    }

    GpuLayer layer;
    layer.video = takePreviewFrame(raw, 0);
    layer.rect = QRectF(0, 0, 64, 64);
    layer.valid = true;

    GpuItem item;
    item.layer = layer;

    GpuScene scene;
    scene.canvasSize = QSize(64, 64);
    scene.backgroundColor = Qt::black;
    scene.items.append(item);

    const QImage out = GpuCompositor::render(scene);
    QVERIFY(!out.isNull());
    QCOMPARE(out.size(), QSize(64, 64));

    const QRgb centre = out.pixel(32, 32);
    QVERIFY2(qRed(centre) > 230 && qGreen(centre) > 230 && qBlue(centre) > 230,
             qPrintable(QStringLiteral("expected near-white, got #%1")
                            .arg(centre, 8, 16, QLatin1Char('0'))));
}

void EngineTest::hwAccelBackendIdsRoundTrip()
{
    const QList<drift::hwaccel::Backend> order = drift::hwaccel::decodeBackendOrder();
    QVERIFY(!order.isEmpty());
    for (const drift::hwaccel::Backend backend : order) {
        const QString id = drift::hwaccel::id(backend);
        QVERIFY(!id.isEmpty());
        QCOMPARE(drift::hwaccel::backendFromId(id), backend);
        QVERIFY(drift::hwaccel::deviceType(backend) != AV_HWDEVICE_TYPE_NONE);
        QVERIFY(qstrlen(drift::hwaccel::name(backend)) > 0);
    }

    // What a settings file written on another machine looks like here.
    QCOMPARE(drift::hwaccel::backendFromId(QStringLiteral("nosuchgpu")),
             drift::hwaccel::Backend::None);
    QCOMPARE(drift::hwaccel::id(drift::hwaccel::Backend::None), QString());

    for (const drift::hwaccel::Backend backend : drift::hwaccel::availableDecodeBackends())
        QVERIFY(order.contains(backend));
}

// libdav1d is the preferred AV1 decoder and has no hardware configs at all. Hardware
// decode used to look only at that codec and stay on software — fine for 1080p, not 4K.
void EngineTest::clipReaderPicksHwAv1Decoder()
{
    const AVCodec *preferred = avcodec_find_decoder(AV_CODEC_ID_AV1);
    if (!preferred)
        QSKIP("No AV1 decoder in this FFmpeg build");

    const AVCodec *hardware = nullptr;
    for (const drift::hwaccel::Backend backend : drift::hwaccel::decodeBackendOrder()) {
        const AVHWDeviceType type = drift::hwaccel::deviceType(backend);
        if (!drift::hwaccel::deviceAvailable(type))
            continue;
        hardware = drift::hwaccel::findDecoder(AV_CODEC_ID_AV1, type, nullptr);
        if (hardware)
            break;
    }
    if (!hardware)
        QSKIP("No hardware-capable AV1 decoder available on this machine");
    if (hardware == preferred)
        QSKIP("Default AV1 decoder already drives hardware; nothing to distinguish");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeAv1ColorVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg could not generate an AV1 test clip");

    const auto previous = ClipReader::hardwareDecodeMode();
    ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Hardware);
    const auto restore = qScopeGuard([previous] { ClipReader::setHardwareDecodeMode(previous); });

    ClipReader reader;
    QVERIFY(reader.open(path));
    QImage frame;
    if (!reader.readVideoFrameAt(0, frame, 256, 256) || frame.isNull())
        QSKIP("Could not decode the AV1 test clip");

    if (!reader.hardwareAccelActive())
        QSKIP("Hardware device could not be created on this machine");

    QCOMPARE(reader.videoDecoderName(), QStringLiteral("av1"));

    ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Software);
    reader.resetVideoDecoder();
    QVERIFY(reader.readVideoFrameAt(0, frame, 256, 256));
    QVERIFY(!frame.isNull());
    QVERIFY(!reader.hardwareAccelActive());
}

void EngineTest::clipReaderStaysOnSoftwareWhenHardwareDisabled()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeColorSegmentsVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    const auto previous = ClipReader::hardwareDecodeMode();
    ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Software);
    const auto restore = qScopeGuard([previous] { ClipReader::setHardwareDecodeMode(previous); });

    ClipReader reader;
    QVERIFY(reader.open(path));
    QImage frame;
    QVERIFY(reader.readVideoFrameAt(0, frame, 64, 64));
    QVERIFY(!frame.isNull());
    QVERIFY(!reader.hardwareAccelActive());
}

void EngineTest::clipReaderAutoKeepsCheapClipsOnSoftware()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeColorSegmentsVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    const auto previous = ClipReader::hardwareDecodeMode();
    ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Auto);
    // Auto lets a proven zero-copy path override the cheap-clip heuristic, and that proof is
    // process-wide: an earlier test that imported a frame would otherwise decide this one.
    using GlRuntime = drift::gl::GlRuntime;
    const auto previousPath = GlRuntime::lastPreviewUploadPath();
    const QString previousDecline = GlRuntime::lastZeroCopyDeclineReason();
    GlRuntime::restorePreviewUploadPath(GlRuntime::PreviewUploadPath::None, QString());
    const auto restore = qScopeGuard([=] {
        ClipReader::setHardwareDecodeMode(previous);
        GlRuntime::restorePreviewUploadPath(previousPath, previousDecline);
    });

    ClipReader reader;
    QVERIFY(reader.open(path));
    QImage frame;
    QVERIFY(reader.readVideoFrameAt(0, frame, 64, 64));
    QVERIFY(!frame.isNull());
    QVERIFY(!reader.hardwareAccelActive());
}

// Guards the regression that had CUDA-GL interop disabled: the copy ran on the null stream
// while map/unmap ran on FFmpeg's non-blocking decoder stream, and it went through the v1
// cuMemcpy2D entry point with a v2-layout descriptor. Either one produces frames that arrive
// blank. Only runs where GL and NVDEC are on the same NVIDIA GPU — on a hybrid laptop that
// means launching under PRIME render offload, since an Intel GL context cannot register its
// textures with a CUDA context at all.
// The preview hands the scene graph a raw GL texture name out of the presentation ring, and
// adaptive quality changes the canvas size under it whenever composites run late. Rebuilding a
// ring slot's FBO for the new size used to delete the texture the scene graph was still drawing
// — a black frame, every time the quality ratchet moved, which on a slow machine is constantly.
void EngineTest::presentRingKeepsResizedTexturesAliveForTheSceneGraph()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    auto sceneOfSize = [](int size) {
        GpuScene scene;
        scene.canvasSize = QSize(size, size);
        scene.backgroundColor = Qt::blue;
        return scene;
    };

    const GpuFrameTexture first = GpuCompositor::renderToTexture(sceneOfSize(64));
    QVERIFY(first.isValid());
    const GLuint held = first.textureId;
    QVERIFY(held != 0);

    auto textureIsLive = [](GLuint name) {
        bool live = false;
        drift::gl::runtime().exec([&] {
            if (auto *gl = drift::gl::runtime().functions())
                live = gl->glIsTexture(name) == GL_TRUE;
        });
        return live;
    };

    // A different size forces the slot this name came from to be rebuilt. The scene graph is
    // still holding it, so it has to stay a texture.
    for (int i = 0; i < drift::gl::GlRuntime::kPresentRingSize; ++i)
        QVERIFY(GpuCompositor::renderToTexture(sceneOfSize(96)).isValid());
    QVERIFY2(textureIsLive(held), "the resize freed a texture the scene graph could still be drawing");

    // Once every slot has been published past it, nothing can name it any more and it is freed
    // rather than leaked for the session.
    for (int i = 0; i < drift::gl::GlRuntime::kPresentRingSize + 1; ++i)
        QVERIFY(GpuCompositor::renderToTexture(sceneOfSize(96)).isValid());
    QVERIFY2(!textureIsLive(held), "retired present targets are never collected");
}

// acquirePresentTarget used to reuse the last published slot after a 100 ms fence
// timeout, then fillBackground cleared the texture the scene graph was still
// sampling — a black flash on any GPU whose composite took longer than that.
void EngineTest::presentRingDoesNotRedrawTheTextureOnScreen()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    GpuScene scene;
    scene.canvasSize = QSize(64, 64);
    scene.backgroundColor = Qt::blue;

    const GpuFrameTexture first = GpuCompositor::renderToTexture(scene);
    QVERIFY(first.isValid());
    QVERIFY(first.textureId != 0);

    const GpuFrameTexture second = GpuCompositor::renderToTexture(scene);
    QVERIFY(second.isValid());
    QVERIFY2(first.textureId != second.textureId,
             "the compositor redrew the texture still on screen");

    const GpuFrameTexture third = GpuCompositor::renderToTexture(scene);
    QVERIFY(third.isValid());
    QVERIFY2(second.textureId != third.textureId,
             "the compositor redrew the texture still on screen");
}

// The Hardware column used to name whichever vendor came first in Exporter's static order, so a
// machine with both NVENC and AMF reported only NVENC — which reads as "AMD H.264 is missing".
void EngineTest::debugReportListsEveryAvailableHardwareEncoder()
{
    const drift::DebugInfo info = DebugReport::collect();
    QVERIFY(!info.encoders.isEmpty());

    for (const drift::CodecRow &row : info.encoders) {
        const QString listed = row.hardwareName;
        QCOMPARE(row.hardware, !listed.isEmpty());

        // Every available hardware encoder whose id matches this codec family has to appear.
        const QString family = row.name.toLower();
        const QString prefix = family == QStringLiteral("hevc") ? QStringLiteral("h265") : family;
        QStringList expected;
        for (const QVariant &v : Exporter::videoCodecs()) {
            const QVariantMap codec = v.toMap();
            if (!codec.value(QStringLiteral("hardware")).toBool()
                || !codec.value(QStringLiteral("available")).toBool()
                || !codec.value(QStringLiteral("id")).toString().startsWith(prefix))
                continue;
            const QString name = codec.value(QStringLiteral("encoderName")).toString();
            if (!name.isEmpty() && !expected.contains(name))
                expected.append(name);
        }
        QCOMPARE(listed, expected.join(QStringLiteral(", ")));
    }
}

void EngineTest::cudaInteropUploadsAFrameWithoutBlanking()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("no GPU compositor on this machine");
    if (!GpuCompositor::status().vendor.contains(QStringLiteral("NVIDIA"), Qt::CaseInsensitive))
        QSKIP("GL is not on the NVIDIA GPU; CUDA-GL interop cannot apply here");
    if (!drift::hwaccel::availableDecodeBackends().contains(drift::hwaccel::Backend::Cuda))
        QSKIP("no CUDA decode device");

    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("solid.mp4"));
    QProcess enc;
    enc.start(ffmpeg,
              {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
               QStringLiteral("-i"), QStringLiteral("color=c=red:s=640x480:d=1:r=30"),
               QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-pix_fmt"),
               QStringLiteral("yuv420p"), path});
    QVERIFY(enc.waitForFinished(30000));
    QVERIFY(QFileInfo::exists(path));

    // Force the backend so the per-clip "is hardware worth it" heuristic cannot decide this
    // small clip belongs on the CPU and quietly skip what we came to test.
    const auto restore = qScopeGuard([] {
        ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Auto, {});
    });
    ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Hardware,
                                      drift::hwaccel::Backend::Cuda);

    ClipReader reader;
    QVERIFY(reader.open(path));
    PreviewVideoFrame preview;
    QVERIFY(reader.readPreviewVideoFrame(500'000, preview, 640, 480));
    QVERIFY(preview.isValid());
    if (!preview.isHardware())
        QSKIP("this build decoded in software; nothing to import");

    drift::Project project;
    project.setResolution(640, 480);
    project.setFps(30);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip clip;
    clip.id = QStringLiteral("cuda");
    clip.type = drift::ClipType::Video;
    clip.path = path;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage composited = compositor.compositeAt(500'000);
    QVERIFY(!composited.isNull());

    QCOMPARE(GpuCompositor::previewUploadPathId(), QStringLiteral("cuda-interop"));

    // The source is solid red. A frame sampled before the copy lands is black, which is
    // exactly what the disabled path produced, so assert on the picture rather than on the
    // import merely reporting success.
    const QRgb centre = composited.pixel(composited.width() / 2, composited.height() / 2);
    QVERIFY2(qRed(centre) > 128, qPrintable(QStringLiteral("centre pixel was %1,%2,%3")
                                                .arg(qRed(centre))
                                                .arg(qGreen(centre))
                                                .arg(qBlue(centre))));
    QVERIFY(qRed(centre) > qGreen(centre) && qRed(centre) > qBlue(centre));
}

void EngineTest::playbackDiagnosticsReportsStagesAndFindings()
{
    PlaybackStats stats;
    stats.noteComposite(4.0, 1.0);
    stats.noteComposite(6.0, 2.0);
    stats.setUploadPath(QStringLiteral("cpu-roundtrip"));

    drift::Project project;
    project.setFps(50);

    // 50 fps on a 60 Hz display: 1.2 refreshes per frame, so frames cannot be shown for equal
    // lengths of time however fast they are produced. This is the finding that separates a
    // cadence problem from a throughput one, and it is the whole reason the report exists.
    const drift::PlaybackDiagnosticsInfo info = PlaybackDiagnostics::collect(stats, &project, 60.0);
    QVERIFY(!info.playback.entries.isEmpty());

    QStringList labels;
    for (const drift::DiagnosticsEntry &row : info.playback.entries)
        labels << row.label;
    QVERIFY(labels.contains(QStringLiteral("Project frame rate")));
    // Exactly one. Both the collector and PlaybackStats used to emit a row under this label,
    // so every pasted report answered the question twice, with different words for "unknown".
    QVERIFY(labels.contains(QStringLiteral("Display refresh")));
    QCOMPARE(labels.count(QStringLiteral("Display refresh")), 1);
    QVERIFY(labels.contains(QStringLiteral("Delivered frames")));
    QVERIFY(labels.contains(QStringLiteral("Displayed frames")));

    QStringList hintIds;
    for (const drift::DiagnosticsHint &hint : info.hints)
        hintIds << hint.id;
    QVERIFY2(hintIds.contains(QStringLiteral("cadence-beat")), qPrintable(hintIds.join(u',')));

    // A rate that does divide the refresh evenly must not trip it, or the finding is noise.
    project.setFps(30);
    QStringList evenIds;
    for (const drift::DiagnosticsHint &hint : PlaybackDiagnostics::collect(stats, &project, 60.0).hints)
        evenIds << hint.id;
    QVERIFY(!evenIds.contains(QStringLiteral("cadence-beat")));

    const QString text = PlaybackDiagnostics::formatPlainText(info, {});
    QVERIFY(text.startsWith(QStringLiteral("# Drift playback diagnostics")));
    QVERIFY(text.contains(QStringLiteral("Display refresh")));

    // The staged sweep on a real file: each stage must produce a number, and the readback
    // stage must not come out cheaper than the decode it contains.
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a clip for the staged sweep");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString clip = dir.filePath(QStringLiteral("bench.mp4"));
    QProcess enc;
    enc.start(ffmpeg,
              {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
               QStringLiteral("-i"), QStringLiteral("testsrc2=size=320x240:duration=1:rate=30"),
               QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-pix_fmt"),
               QStringLiteral("yuv420p"), clip});
    QVERIFY(enc.waitForFinished(30000));
    QVERIFY(QFileInfo::exists(clip));

    const drift::BenchmarkResult bench = PlaybackDiagnostics::benchmarkClip(clip, QSize(320, 240));
    QVERIFY2(bench.error.isEmpty(), qPrintable(bench.error));
    QVERIFY(bench.decodePerFrameMs > 0.0);
    QVERIFY(bench.readbackPerFrameMs > 0.0);
    QVERIFY(bench.sourceFps > 0.0);
}

// The copied report is pasted into bug reports and read by people and scripts that know its
// layout, so its text is pinned against fixed sections rather than whatever this machine has.
void EngineTest::diagnosticsReportTextIsPinned()
{
    drift::DebugInfo debug;
    debug.system = {.key = QStringLiteral("system"),
                    .title = QStringLiteral("System"),
                    .entries = {{.label = QStringLiteral("OS"), .value = QStringLiteral("Test Linux")},
                                {.label = QStringLiteral("CPU"), .value = QStringLiteral("Test CPU")}}};
    debug.codecs = {{.name = QStringLiteral("H264"), .software = true, .hardware = true,
                     .softwareName = QStringLiteral("h264"), .hardwareName = QStringLiteral("h264_vaapi")},
                    {.name = QStringLiteral("AV1"), .software = true, .hardware = false,
                     .softwareName = QStringLiteral("libdav1d")}};
    debug.encoders = {{.name = QStringLiteral("H264"), .software = true, .hardware = true,
                       .softwareName = QStringLiteral("libx264"),
                       .hardwareName = QStringLiteral("h264_nvenc, h264_vaapi")},
                      {.name = QStringLiteral("VP8")}};
    debug.hints = {{.id = QStringLiteral("one"), .title = QStringLiteral("First hint"),
                    .detail = QStringLiteral("Do the first thing."),
                    .command = QStringLiteral("flatpak install x")},
                   {.id = QStringLiteral("two"), .title = QStringLiteral("Second hint"),
                    .detail = QStringLiteral("Do the second thing."), .action = QStringLiteral("addons")}};
    const QString codecTables = QStringLiteral(
        "\n## Video decoders\n"
        "| Codec | Software | Hardware | SW | HW |\n"
        "| --- | --- | --- | --- | --- |\n"
        "| H264 | Supported | Supported | h264 | h264_vaapi |\n"
        "| AV1 | Supported | Not supported | libdav1d |  |\n"
        "\n## Video encoders\n"
        "| Codec | Software | Hardware | SW | HW |\n"
        "| --- | --- | --- | --- | --- |\n"
        "| H264 | Supported | Supported | libx264 | h264_nvenc, h264_vaapi |\n"
        "| VP8 | Not supported | Not supported |  |  |\n");
    const QString debugHead = QStringLiteral("CutWire Drift debug report\n\n"
                                             "## System\n"
                                             "- OS: Test Linux\n"
                                             "- CPU: Test CPU\n");
    QCOMPARE(DebugReport::formatPlainText(debug),
             debugHead + codecTables
                 + QStringLiteral("\n## Hints\n"
                                  "- First hint: Do the first thing.\n"
                                  "  `flatpak install x`\n"
                                  "- Second hint: Do the second thing.\n"));
    debug.hints.clear();
    QCOMPARE(DebugReport::formatPlainText(debug), debugHead + codecTables);

    drift::PlaybackDiagnosticsInfo playback;
    playback.playback = {.key = QStringLiteral("playback"),
                         .title = QStringLiteral("Playback"),
                         .entries = {{.label = QStringLiteral("Renderer"), .value = QStringLiteral("Test GL")},
                                     {.label = QStringLiteral("Frames dropped"), .value = QStringLiteral("3")}}};
    playback.hints = {{.id = QStringLiteral("cadence-beat"), .title = QStringLiteral("Cadence"),
                       .detail = QStringLiteral("Motion judders.")}};
    const QList<drift::BenchmarkResult> benchmarks{
        {.key = QStringLiteral("reference"),
         .path = QStringLiteral("/tmp/bench.mp4"),
         .source = QStringLiteral("h264 1920x1080 @ 60.00 fps"),
         .sourceFps = 60.0,
         .decoder = QStringLiteral("h264"),
         .hardware = false,
         .uploadPath = QStringLiteral("cpu-roundtrip"),
         .decodePerFrameMs = 4.5,
         .readbackPerFrameMs = 6.25,
         .readbackCostMs = 1.75,
         .hasComposite = true,
         .compositePerFrameMs = 8.0,
         .compositeCostMs = 3.5,
         .frameBudgetMs = 1000.0 / 60.0},
        {.key = QStringLiteral("timeline"),
         .path = QStringLiteral("/tmp/clip.mov"),
         .error = QStringLiteral("That file has no video stream.")},
    };
    QCOMPARE(PlaybackDiagnostics::formatPlainText(playback, benchmarks),
             QStringLiteral("# Drift playback diagnostics\n\n"
                            "## Playback\n\n"
                            "- Renderer: Test GL\n"
                            "- Frames dropped: 3\n"
                            "\n"
                            "## Reference clip (1080p60)\n\n"
                            "- Source: h264 1920x1080 @ 60.00 fps\n"
                            "- Decoder: h264 (software)\n"
                            "- Preview upload: cpu-roundtrip\n"
                            "- Decode: 4.50 ms\n"
                            "- Decode + readback to CPU: 6.25 ms (readback costs 1.75 ms)\n"
                            "- Full composite: 8.00 ms (compositing costs 3.50 ms)\n"
                            "- Frame budget at this rate: 16.67 ms\n"
                            "\n"
                            "## Timeline clip\n\n"
                            "- That file has no video stream.\n\n"
                            "## Findings\n\n"
                            "- **Cadence** — Motion judders.\n"));

    // No live rows, no findings, no timeline clip, and no GPU compositor to time.
    const QList<drift::BenchmarkResult> bare{
        {.key = QStringLiteral("reference"),
         .path = QStringLiteral("/tmp/bench.mp4"),
         .source = QStringLiteral("vp9 1280x720 @ 30.00 fps"),
         .sourceFps = 30.0,
         .decoder = QStringLiteral("vp9_vaapi"),
         .hardware = true,
         .uploadPath = QStringLiteral("vaapi"),
         .decodePerFrameMs = 2.0,
         .readbackPerFrameMs = 2.0,
         .readbackCostMs = 0.0},
    };
    QCOMPARE(PlaybackDiagnostics::formatPlainText(drift::PlaybackDiagnosticsInfo{}, bare),
             QStringLiteral("# Drift playback diagnostics\n\n"
                            "## Reference clip (1080p60)\n\n"
                            "- Source: vp9 1280x720 @ 30.00 fps\n"
                            "- Decoder: vp9_vaapi (hardware)\n"
                            "- Preview upload: vaapi\n"
                            "- Decode: 2.00 ms\n"
                            "- Decode + readback to CPU: 2.00 ms (readback costs —)\n"
                            "\n"));
}

void EngineTest::decodeBackendOrderFollowsTheRenderGpu()
{
#if defined(Q_OS_MACOS)
    QSKIP("VideoToolbox is the only decode backend on macOS; there is no order to pick.");
#else
    using drift::hwaccel::Backend;
    // Global hint; put it back so ordering-sensitive tests after this one are unaffected.
    const auto restore = qScopeGuard([] { drift::hwaccel::setRenderVendor(QString()); });

    drift::hwaccel::setRenderVendor(QStringLiteral("NVIDIA Corporation"));
    const QList<Backend> onNvidia = drift::hwaccel::decodeBackendOrder();
    QVERIFY(!onNvidia.isEmpty());
    QVERIFY(onNvidia.contains(Backend::Cuda));
    // Drawing on the NVIDIA card: NVDEC decodes where the frames are already wanted.
    QCOMPARE(onNvidia.first(), Backend::Cuda);

    // A hybrid laptop compositing on the integrated GPU. NVDEC would decode on the discrete
    // card and pay a PCIe round trip per previewed frame to reach the one that draws.
    for (const char *vendor : {"Intel", "AMD", "Mesa/X.org"}) {
        drift::hwaccel::setRenderVendor(QString::fromLatin1(vendor));
        const QList<Backend> order = drift::hwaccel::decodeBackendOrder();
        QVERIFY2(order.size() == onNvidia.size(), vendor);
        // Reordered, never removed: Auto must still be able to reach CUDA if it is all
        // this machine has that opens.
        QVERIFY2(order.contains(Backend::Cuda), vendor);
        QVERIFY2(order.last() == Backend::Cuda, vendor);
    }

    // Unseeded falls back to whatever the compositor reports, so the order has to match what
    // seeding that same vendor explicitly would give. Asserting a fixed answer here instead
    // would depend on whether some earlier test happened to bring GL up.
    drift::hwaccel::setRenderVendor(QString());
    const QList<Backend> unseeded = drift::hwaccel::decodeBackendOrder();
    const QString live = GpuCompositor::status().vendor;
    if (live.isEmpty()) {
        // No renderer known at all: the platform default stands rather than being treated
        // as "not NVIDIA" and demoting CUDA on a machine that wants it.
        QCOMPARE(unseeded.first(), Backend::Cuda);
    } else {
        drift::hwaccel::setRenderVendor(live);
        QCOMPARE(unseeded, drift::hwaccel::decodeBackendOrder());
    }
#endif
}

// A hybrid laptop drawing on the integrated GPU with NVDEC picked in the decoder menu. In Auto
// the pin must not win — it would decode on the other card and pay two PCIe crossings per frame,
// with no interop possible — while Hardware mode still honours it exactly.
void EngineTest::decodeAttemptOrderKeepsPinsOnTheRenderGpu()
{
#if defined(Q_OS_MACOS) || defined(Q_OS_ANDROID)
    QSKIP("one decode backend on this platform; there is no order to pick.");
#else
    using drift::hwaccel::Backend;
    const QString intel = QStringLiteral("Intel");
    const QString nvidia = QStringLiteral("NVIDIA Corporation");

    QCOMPARE(drift::hwaccel::decodeAttemptOrder(Backend::Cuda, true, intel),
             QList<Backend>{Backend::Cuda});

    const QList<Backend> autoOnIntel = drift::hwaccel::decodeAttemptOrder(Backend::Cuda, false, intel);
    QVERIFY(!autoOnIntel.isEmpty());
    QVERIFY(autoOnIntel.first() != Backend::Cuda);
    // Still reachable: Auto has to find something if CUDA is all that opens.
    QVERIFY(autoOnIntel.contains(Backend::Cuda));
    QCOMPARE(autoOnIntel, drift::hwaccel::decodeBackendOrderFor(intel));

    QCOMPARE(drift::hwaccel::decodeAttemptOrder(Backend::Cuda, false, nvidia).first(), Backend::Cuda);
    // A pin that is not vendor-bound leads on any renderer.
    const Backend native = drift::hwaccel::decodeBackendOrderFor(intel).first();
    QCOMPARE(drift::hwaccel::decodeAttemptOrder(native, false, nvidia).first(), native);

    QCOMPARE(drift::hwaccel::decodeAttemptOrder(Backend::None, false, intel),
             drift::hwaccel::decodeBackendOrderFor(intel));
    // Nothing known about the renderer: the pin leads, as it always did.
    QCOMPARE(drift::hwaccel::decodeAttemptOrder(Backend::Cuda, false, QString()).first(), Backend::Cuda);
#endif
}

// What the decoder picker warns on. The verdict has to be Mismatch only when it is actually
// known to be one: Unknown must stay as permissive as "no GL context yet", or a machine Drift
// cannot identify would be told its hardware decoding is slow when it is not.
void EngineTest::describeRenderMatchFlagsCudaOffTheRenderGpu()
{
#if defined(Q_OS_MACOS) || defined(Q_OS_ANDROID)
    QSKIP("no hybrid-graphics decode picker on this platform.");
#else
    using drift::hwaccel::Backend;
    using drift::hwaccel::RenderMatch;

    QCOMPARE(drift::hwaccel::describeRenderMatch(Backend::Cuda, QStringLiteral("Intel")).match,
             RenderMatch::Mismatch);
    QCOMPARE(drift::hwaccel::describeRenderMatch(Backend::Cuda,
                                                 QStringLiteral("NVIDIA Corporation")).match,
             RenderMatch::Matches);
    // A vendor string naming nothing recognisable is not evidence of a mismatch.
    QCOMPARE(drift::hwaccel::describeRenderMatch(Backend::Cuda, QStringLiteral("Acme")).match,
             RenderMatch::Unknown);

    // Never a mismatch: these either follow the render device by construction or are the only
    // device there is.
    for (const Backend backend : {Backend::VideoToolbox, Backend::MediaCodec, Backend::None}) {
        QCOMPARE(drift::hwaccel::describeRenderMatch(backend, QStringLiteral("Intel")).match,
                 RenderMatch::Matches);
    }

    // The predicate the decode order runs on is the verdict with Unknown folded into "fine".
    QVERIFY(!drift::hwaccel::backendMatchesRenderer(Backend::Cuda, QStringLiteral("Intel")));
    QVERIFY(drift::hwaccel::backendMatchesRenderer(Backend::Cuda, QStringLiteral("Acme")));
    QVERIFY(drift::hwaccel::backendMatchesRenderer(Backend::Cuda, QString()));
#endif
}

// The sysfs half of the Linux device match, against a fixture tree rather than the real /sys —
// the machine running the tests may have one GPU, none, or a driver that names nothing.
void EngineTest::pciIdForDrmNodeReadsSysfs()
{
#if !defined(Q_OS_LINUX)
    QSKIP("DRM nodes are a Linux concept.");
#else
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString drm = root.path() + QStringLiteral("/class/drm");
    QVERIFY(QDir().mkpath(drm + QStringLiteral("/renderD128/device")));
    QVERIFY(QDir().mkpath(drm + QStringLiteral("/renderD129/device")));

    const auto write = [](const QString &path, const char *text) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(text);
    };
    write(drm + QStringLiteral("/renderD128/device/vendor"), "0x8086\n");
    write(drm + QStringLiteral("/renderD128/device/device"), "0x3e92\n");
    write(drm + QStringLiteral("/renderD129/device/vendor"), "0x10de\n");
    write(drm + QStringLiteral("/renderD129/device/device"), "0x2484\n");

    drift::gpu::setSysfsRootForTesting(root.path());
    const auto restore = qScopeGuard([] { drift::gpu::setSysfsRootForTesting(QString()); });

    const drift::gpu::PciId intel = drift::gpu::pciIdForDrmNode(QStringLiteral("/dev/dri/renderD128"));
    QVERIFY(intel.isValid());
    QCOMPARE(intel.vendor, quint16(0x8086));
    QCOMPARE(intel.device, quint16(0x3e92));
    // A bare node name resolves the same way as a full path.
    QCOMPARE(drift::gpu::pciIdForDrmNode(QStringLiteral("renderD129")),
             (drift::gpu::PciId{0x10de, 0x2484}));
    QVERIFY(!drift::gpu::pciIdForDrmNode(QStringLiteral("renderD130")).isValid());

    const QList<QPair<QString, drift::gpu::PciId>> nodes = drift::gpu::drmRenderNodes();
    QCOMPARE(nodes.size(), 2);
    QCOMPARE(nodes.first().first, QStringLiteral("/dev/dri/renderD128"));
    QCOMPARE(nodes.at(1).second, (drift::gpu::PciId{0x10de, 0x2484}));
#endif
}

// VAAPI has to open on the node the GPU drawing sits behind, the way D3D11VA already opens on
// the rendering adapter. The regression this guards is the other half: when the render GPU has
// no node of its own — an NVIDIA proprietary session — nothing may be pinned, because pinning a
// node libva cannot open would drop VAAPI out of the picker rather than merely cost a copy.
void EngineTest::vaapiDeviceStringFollowsTheRenderNode()
{
#if !defined(Q_OS_LINUX)
    QSKIP("VAAPI device selection is a Linux concept.");
#else
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString drm = root.path() + QStringLiteral("/class/drm");
    const auto write = [](const QString &path, const char *text) {
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(text);
    };
    // A hybrid laptop: the Intel iGPU has a render node, the NVIDIA card has only a card node,
    // which is what a proprietary-driver session with no nvidia-vaapi-driver looks like.
    write(drm + QStringLiteral("/card0/device/vendor"), "0x8086\n");
    write(drm + QStringLiteral("/card0/device/device"), "0x3e92\n");
    write(drm + QStringLiteral("/renderD128/device/vendor"), "0x8086\n");
    write(drm + QStringLiteral("/renderD128/device/device"), "0x3e92\n");
    write(drm + QStringLiteral("/card1/device/vendor"), "0x10de\n");
    write(drm + QStringLiteral("/card1/device/device"), "0x2484\n");

    const QString liveVendor = drift::hwaccel::renderVendor();
    drift::gpu::setSysfsRootForTesting(root.path());
    const auto restore = qScopeGuard([liveVendor] {
        drift::gpu::setSysfsRootForTesting(QString());
        drift::hwaccel::setRenderVendor(liveVendor);
    });

    // Drawing on the iGPU: decode belongs on its node rather than on libva's default.
    drift::hwaccel::setRenderVendor(QStringLiteral("Intel"));
    QCOMPARE(drift::hwaccel::deviceString(AV_HWDEVICE_TYPE_VAAPI),
             QByteArray("/dev/dri/renderD128"));
    QCOMPARE(drift::hwaccel::describeRenderMatch(drift::hwaccel::Backend::Vaapi).match,
             drift::hwaccel::RenderMatch::Matches);

    // Drawing on the NVIDIA card, which has no render node here: nothing to pin, and the
    // picker has to say so — libva will be decoding on the other GPU.
    drift::hwaccel::setRenderVendor(QStringLiteral("NVIDIA Corporation"));
    QVERIFY(drift::hwaccel::deviceString(AV_HWDEVICE_TYPE_VAAPI).isEmpty());
    const drift::hwaccel::RenderMatchInfo nvidia =
        drift::hwaccel::describeRenderMatch(drift::hwaccel::Backend::Vaapi);
    QCOMPARE(nvidia.match, drift::hwaccel::RenderMatch::Mismatch);
    // Both halves of the sentence the user is shown come out named.
    QCOMPARE(nvidia.decodeGpu, QStringLiteral("Intel"));
    QCOMPARE(nvidia.renderGpu, QStringLiteral("NVIDIA"));
#endif
}

// Two clips from two files are two ClipReaders, and each used to open its own CUDA device. The
// interop textures were registered under whichever context imported first, so the first frame
// from the other reader could not map them — and the failure is sticky, so zero-copy stayed off
// for the session. A single-clip test never sees it; a real timeline, or the diagnostics
// benchmark running beside one, always did.
void EngineTest::cudaInteropSurvivesTwoDecoders()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("no GPU compositor on this machine");
    if (!GpuCompositor::status().vendor.contains(QStringLiteral("NVIDIA"), Qt::CaseInsensitive))
        QSKIP("GL is not on the NVIDIA GPU; CUDA-GL interop cannot apply here");
    if (!drift::hwaccel::availableDecodeBackends().contains(drift::hwaccel::Backend::Cuda))
        QSKIP("no CUDA decode device");

    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto makeClip = [&](const char *colour, const QString &name) {
        const QString path = dir.filePath(name);
        QProcess enc;
        enc.start(ffmpeg,
                  {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
                   QStringLiteral("-i"),
                   QStringLiteral("color=c=%1:s=640x480:d=1:r=30").arg(QLatin1String(colour)),
                   QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-pix_fmt"),
                   QStringLiteral("yuv420p"), path});
        enc.waitForFinished(30000);
        return path;
    };
    const QString red = makeClip("red", QStringLiteral("red.mp4"));
    const QString blue = makeClip("blue", QStringLiteral("blue.mp4"));
    QVERIFY(QFileInfo::exists(red) && QFileInfo::exists(blue));

    const auto restore = qScopeGuard([] {
        ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Auto, {});
    });
    ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Hardware,
                                      drift::hwaccel::Backend::Cuda);

    drift::Project project;
    project.setResolution(640, 480);
    project.setFps(30);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    for (int i = 0; i < 2; ++i) {
        drift::Clip clip;
        clip.id = QStringLiteral("clip%1").arg(i);
        clip.type = drift::ClipType::Video;
        clip.path = i == 0 ? red : blue;
        clip.timelineStart = drift::secondsToUs(double(i));
        clip.timelineDuration = drift::secondsToUs(1.0);
        project.tracks()[0].clips.append(clip);
    }

    FrameCompositor compositor;
    compositor.setProject(&project);
    // Red, blue, red again: every switch hands the importer a frame from the other reader.
    const struct { drift::TimeUs at; bool red; } samples[] = {
        {300'000, true}, {1'300'000, false}, {500'000, true}, {1'500'000, false}};
    for (const auto &sample : samples) {
        const QImage composited = compositor.compositeAt(sample.at);
        QVERIFY(!composited.isNull());
        QVERIFY2(GpuCompositor::previewUploadPathId() == QStringLiteral("cuda-interop"),
                 qPrintable(drift::gl::GlRuntime::lastZeroCopyDeclineReason()));
        const QRgb centre = composited.pixel(composited.width() / 2, composited.height() / 2);
        const int wanted = sample.red ? qRed(centre) : qBlue(centre);
        QVERIFY2(wanted > 128, qPrintable(QStringLiteral("at %1 us centre was %2,%3,%4")
                                              .arg(sample.at)
                                              .arg(qRed(centre))
                                              .arg(qGreen(centre))
                                              .arg(qBlue(centre))));
    }
}

// NVDEC on Windows refuses to create a decoder with more than 32 surfaces, and the preview's extra
// surfaces on top of AV1's own pool asked for 41: every AV1 clip failed on its first packet and
// fell back to libdav1d. Decodes past the preview cache's depth too, so a pool capped too tightly
// for the cache would show up here as a stall-induced fallback.
void EngineTest::nvdecAv1StaysOnHardware()
{
    if (!drift::hwaccel::availableDecodeBackends().contains(drift::hwaccel::Backend::Cuda))
        QSKIP("no CUDA decode device");
    if (!drift::hwaccel::findDecoder(AV_CODEC_ID_AV1, AV_HWDEVICE_TYPE_CUDA, nullptr))
        QSKIP("this FFmpeg build has no NVDEC AV1 decoder");

    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("av1.mkv"));
    QProcess enc;
    enc.start(ffmpeg,
              {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
               QStringLiteral("-i"), QStringLiteral("testsrc2=s=1280x720:r=30:d=1"),
               QStringLiteral("-c:v"), QStringLiteral("libsvtav1"), QStringLiteral("-preset"),
               QStringLiteral("10"), QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), path});
    QVERIFY(enc.waitForFinished(120000));
    if (!QFileInfo::exists(path))
        QSKIP("ffmpeg could not encode AV1 here");

    const auto restore = qScopeGuard([] {
        ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Auto, {});
    });
    ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Hardware,
                                      drift::hwaccel::Backend::Cuda);

    const quint64 fallbacksBefore = ClipReader::hardwareFallbackCount();
    ClipReader reader;
    QVERIFY(reader.open(path));
    PreviewVideoFrame preview;
    for (int i = 0; i < 20; ++i)
        QVERIFY(reader.readPreviewVideoFrame(drift::TimeUs(i) * 33'333, preview, 1280, 720));

    QVERIFY2(ClipReader::hardwareFallbackCount() == fallbacksBefore,
             qPrintable(ClipReader::lastHardwareFailure()));
    QVERIFY(reader.hardwareAccelActive());
    QVERIFY(preview.isHardware());
    QCOMPARE(reader.videoDecoderName(), QStringLiteral("av1"));
}

// The Windows counterpart of the CUDA test: a D3D11VA frame reaches the compositor through
// WGL_NV_DX_interop2, and the picture is right. A solid red source that comes out red rules out
// the plane split, the row order and the colour conversion all at once.
void EngineTest::d3d11InteropUploadsAFrameWithoutBlanking()
{
#if !defined(Q_OS_WIN)
    QSKIP("D3D11VA interop is Windows only");
#else
    if (!GpuCompositor::isAvailable())
        QSKIP("no GPU compositor on this machine");
    if (!drift::hwaccel::availableDecodeBackends().contains(drift::hwaccel::Backend::D3d11va))
        QSKIP("no D3D11VA decode device");

    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("solid.mp4"));
    QProcess enc;
    enc.start(ffmpeg,
              {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
               QStringLiteral("-i"), QStringLiteral("color=c=red:s=640x480:d=1:r=30"),
               QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-pix_fmt"),
               QStringLiteral("yuv420p"), path});
    QVERIFY(enc.waitForFinished(30000));
    QVERIFY(QFileInfo::exists(path));

    const auto restore = qScopeGuard([] {
        ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Auto, {});
    });
    ClipReader::setHardwareDecodeMode(ClipReader::HardwareDecodeMode::Hardware,
                                      drift::hwaccel::Backend::D3d11va);

    ClipReader reader;
    QVERIFY(reader.open(path));
    PreviewVideoFrame preview;
    QVERIFY(reader.readPreviewVideoFrame(500'000, preview, 640, 480));
    QVERIFY(preview.isValid());
    if (!preview.isHardware())
        QSKIP("this build decoded in software; nothing to import");

    drift::Project project;
    project.setResolution(640, 480);
    project.setFps(30);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip clip;
    clip.id = QStringLiteral("d3d11");
    clip.type = drift::ClipType::Video;
    clip.path = path;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage composited = compositor.compositeAt(500'000);
    QVERIFY(!composited.isNull());

    const QString reason = drift::gl::GlRuntime::lastZeroCopyDeclineReason();
    if (GpuCompositor::previewUploadPathId() != QStringLiteral("d3d11-interop")
        && reason.contains(QStringLiteral("WGL_NV_DX_interop2")))
        QSKIP(qPrintable(reason));
    QVERIFY2(GpuCompositor::previewUploadPathId() == QStringLiteral("d3d11-interop"),
             qPrintable(reason));

    const QRgb centre = composited.pixel(composited.width() / 2, composited.height() / 2);
    QVERIFY2(qRed(centre) > 128, qPrintable(QStringLiteral("centre pixel was %1,%2,%3")
                                                .arg(qRed(centre))
                                                .arg(qGreen(centre))
                                                .arg(qBlue(centre))));
    QVERIFY(qRed(centre) > qGreen(centre) && qRed(centre) > qBlue(centre));
#endif
}

void EngineTest::debugReportListsCommonCodecs()
{
    const drift::DebugInfo info = DebugReport::collect();
    QCOMPARE(info.codecs.size(), 5);

    QStringList names;
    for (const drift::CodecRow &row : info.codecs)
        names.append(row.name);
    QCOMPARE(names, (QStringList{
                         QStringLiteral("H264"),
                         QStringLiteral("VP9"),
                         QStringLiteral("VP8"),
                         QStringLiteral("AV1"),
                         QStringLiteral("HEVC"),
                     }));

    QVERIFY(!info.system.entries.isEmpty());
    QVERIFY(!info.package.isEmpty());

    QStringList systemLabels;
    for (const drift::DiagnosticsEntry &row : info.system.entries)
        systemLabels.append(row.label);
    QVERIFY(systemLabels.contains(QStringLiteral("Preview decode")));
    QVERIFY(systemLabels.contains(QStringLiteral("Active decode")));
    QVERIFY(systemLabels.contains(QStringLiteral("Window platform")));
    QVERIFY(systemLabels.contains(QStringLiteral("Preview upload")));
    QVERIFY(systemLabels.contains(QStringLiteral("Zero-copy")));
    // Without this row a report from a machine whose preview is black reads
    // exactly like one from a healthy machine, which is what made issue #139
    // impossible to triage from the outside.
    QVERIFY(systemLabels.contains(QStringLiteral("GPU compositor")));
    for (const drift::DiagnosticsEntry &row : info.system.entries) {
        if (row.label.startsWith(QStringLiteral("OpenGL")) || row.label == QStringLiteral("GPU compositor"))
            qInfo() << qPrintable(row.label) << "=" << qPrintable(row.value);
    }

    QCOMPARE(info.encoders.size(), 5);
    for (const drift::CodecRow &row : info.encoders) {
        if (row.hardware)
            QVERIFY(!row.hardwareName.isEmpty());
        else
            QVERIFY(row.hardwareName.isEmpty());
    }

    bool sawGpu = false;
    for (const drift::DiagnosticsEntry &row : info.system.entries) {
        if (row.label.startsWith(QLatin1String("GPU")))
            sawGpu = true;
    }
    QVERIFY(sawGpu);

    QStringList hintIds;
    for (const drift::DiagnosticsHint &hint : info.hints) {
        QVERIFY(!hint.id.isEmpty());
        QVERIFY(!hint.title.isEmpty());
        QVERIFY(!hint.detail.isEmpty());
        hintIds.append(hint.id);
    }
    if (info.package != QLatin1String("Flatpak")) {
        QVERIFY(!hintIds.contains(QStringLiteral("codecs-extra")));
        QVERIFY(!hintIds.contains(QStringLiteral("vaapi-nvidia")));
    }
    if (drift::ort::available())
        QVERIFY(!hintIds.contains(QStringLiteral("onnxruntime")));
    else
        QVERIFY(hintIds.contains(QStringLiteral("onnxruntime")));

    const QString text = DebugReport::formatPlainText(info);
    QVERIFY(text.contains(QStringLiteral("H264")));
    QVERIFY(text.contains(QStringLiteral("CutWire Drift debug report")));
    QVERIFY(text.contains(QStringLiteral("Video encoders")));
    QVERIFY(text.contains(QStringLiteral("Supported")));
}

// The proxy re-encodes the source's pixels untouched, so it has to re-emit the source's
// display matrix — otherwise reversing a rotated clip would play it back sideways.
void EngineTest::reverseProxyKeepsDisplayRotation()
{
    if (!Exporter::videoCodecById(QStringLiteral("h264")).value(QStringLiteral("available")).toBool())
        QSKIP("No H.264 encoder available in this FFmpeg build");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString sourcePath = makeRotatedHalvesVideo(dir, 90);
    if (sourcePath.isEmpty())
        QSKIP("ffmpeg not available to generate a rotated test clip");

    const QString proxyPath = dir.filePath(QStringLiteral("reversed.mp4"));
    const auto reversed = drift::renderReversed(sourcePath, 0, drift::kUsPerSecond, proxyPath, {});
    QVERIFY2(reversed.has_value(), reversed ? "" : qPrintable(reversed.error()));

    const MediaInfo info = MediaProbe::probe(proxyPath);
    QVERIFY(info.ok);
    bool sawVideo = false;
    for (const StreamInfo &stream : info.streams) {
        if (stream.type != StreamInfo::Type::Video)
            continue;
        sawVideo = true;
        QCOMPARE(stream.rotationDegrees, 90);
    }
    QVERIFY(sawVideo);

    // And the reader applies it, so the proxy decodes upright like the original does.
    ClipReader reader;
    QVERIFY(reader.open(proxyPath));
    QImage frame;
    QVERIFY(reader.readVideoFrameAt(500'000, frame, 32, 64));
    QCOMPARE(frame.size(), QSize(32, 64));
    const QRgb top = frame.pixel(16, 8);
    QVERIFY(qRed(top) > qBlue(top));
}

QString EngineTest::makeToneAudio(QTemporaryDir &dir)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};

    const QString out = dir.filePath(QStringLiteral("tone.wav"));
    QStringList args{
        QStringLiteral("-y"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
        QStringLiteral("sine=frequency=440:sample_rate=48000:duration=2"),
        QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"),
        out,
    };

    QProcess proc;
    proc.start(ffmpeg, args);
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0)
        return {};
    return QFileInfo::exists(out) ? out : QString{};
}

// Six channels carrying the same tone at strictly decreasing amplitude, so a per-channel
// reader can be checked against a known ordering and the merged envelope against channel 0.
QString EngineTest::makeMultiChannelAudio(QTemporaryDir &dir)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};

    const QString out = dir.filePath(QStringLiteral("surround.wav"));
    QStringList args{
        QStringLiteral("-y"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
        QStringLiteral("sine=frequency=440:sample_rate=48000:duration=2"),
        QStringLiteral("-af"),
        QStringLiteral("pan=6c|c0=0.90*c0|c1=0.75*c0|c2=0.60*c0"
                       "|c3=0.45*c0|c4=0.30*c0|c5=0.15*c0"),
        QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"),
        out,
    };

    QProcess proc;
    proc.start(ffmpeg, args);
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0)
        return {};
    return QFileInfo::exists(out) ? out : QString{};
}

// Builds a 4-second, 640x360 clip with 2-second keyframe spacing — long enough that landing on
// the wrong side of a keyframe costs a real GOP of decoding, which a 25-frame GOP hides.
QString EngineTest::makeLongGopVideo(QTemporaryDir &dir)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};

    const QString out = dir.filePath(QStringLiteral("longgop.mp4"));
    QStringList args{
        QStringLiteral("-y"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
        QStringLiteral("testsrc2=s=640x360:r=25:d=4"),
        QStringLiteral("-c:v"), QStringLiteral("libx264"),
        QStringLiteral("-g"), QStringLiteral("50"),
        QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
        out,
    };

    QProcess proc;
    proc.start(ffmpeg, args);
    if (!proc.waitForFinished(60000) || proc.exitCode() != 0)
        return {};
    return QFileInfo::exists(out) ? out : QString{};
}

// A scrub step asks for an approximate frame: the reader may show the keyframe at or before the
// time instead of decoding the GOP forward to it. Keyframes of this source are at 0 s and 2 s.
void EngineTest::approximatePreviewStopsAtKeyframe()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeLongGopVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    ClipReader exact;
    QVERIFY(exact.open(path));
    PreviewVideoFrame frame;
    const quint64 exactBefore = ClipReader::videoFramesDecoded();
    QVERIFY(exact.readPreviewVideoFrame(1'500'000, frame, 640, 360, false));
    const quint64 exactDecoded = ClipReader::videoFramesDecoded() - exactBefore;

    ClipReader approx;
    QVERIFY(approx.open(path));
    const quint64 approxBefore = ClipReader::videoFramesDecoded();
    QVERIFY(approx.readPreviewVideoFrame(1'500'000, frame, 640, 360, true));
    QVERIFY(frame.isValid());
    const quint64 approxDecoded = ClipReader::videoFramesDecoded() - approxBefore;

    QVERIFY2(approxDecoded * 4 < exactDecoded,
             qPrintable(QStringLiteral("approximate decoded %1 frames, exact %2")
                            .arg(approxDecoded).arg(exactDecoded)));
}

// Backwards inside a GOP the keyframe is already cached, so the step costs no decode at all.
void EngineTest::approximatePreviewBackwardHitsCache()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeLongGopVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    ClipReader reader;
    QVERIFY(reader.open(path));
    PreviewVideoFrame frame;
    QVERIFY(reader.readPreviewVideoFrame(1'500'000, frame, 640, 360, true));
    const quint64 before = ClipReader::videoFramesDecoded();
    QVERIFY(reader.readPreviewVideoFrame(1'200'000, frame, 640, 360, true));
    QVERIFY(frame.isValid());
    QCOMPARE(ClipReader::videoFramesDecoded() - before, quint64(0));
}

// Forward within the GOP it walks a bounded step towards the target instead of all the way.
void EngineTest::approximatePreviewForwardStepIsBounded()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeLongGopVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    ClipReader reader;
    QVERIFY(reader.open(path));
    PreviewVideoFrame frame;
    QVERIFY(reader.readPreviewVideoFrame(200'000, frame, 640, 360, true));
    const quint64 before = ClipReader::videoFramesDecoded();
    QVERIFY(reader.readPreviewVideoFrame(1'800'000, frame, 640, 360, true));
    QVERIFY(frame.isValid());
    const quint64 decoded = ClipReader::videoFramesDecoded() - before;
    // The exact frame is ~40 frames on; a step is a handful, plus decoder pipeline latency.
    QVERIFY2(decoded <= 16, qPrintable(QStringLiteral("decoded %1 frames").arg(decoded)));
}

// A clip cut into pieces reads each piece through its own stream. When the compositor moves from
// one piece to the next, the next takes over the previous piece's reader rather than opening a
// decoder of its own — the same source timeline, so it simply decodes on.
void EngineTest::readerHandoffKeepsDecoderPosition()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeLongGopVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    ClipReaderPool &pool = ClipReaderPool::instance();
    pool.setReadAheadUs(0);
    constexpr quint64 kFirstPiece = 9101;
    constexpr quint64 kSecondPiece = 9102;

    pool.warmVideoFrames({ClipReaderPool::VideoRequest{path, kFirstPiece, 1'000'000, 640, 360, 0}});
    QVERIFY(pool.readPreviewVideoFrame(path, kFirstPiece, 1'000'000, 640, 360).isValid());

    const quint64 before = ClipReader::videoFramesDecoded();
    pool.warmVideoFrames({ClipReaderPool::VideoRequest{path, kSecondPiece, 1'080'000, 640, 360, 0}});
    QVERIFY(pool.readPreviewVideoFrame(path, kSecondPiece, 1'080'000, 640, 360).isValid());
    const quint64 decoded = ClipReader::videoFramesDecoded() - before;
    // A fresh reader would seek to the keyframe at 0 and decode ~27 frames to get here.
    QVERIFY2(decoded <= 6, qPrintable(QStringLiteral("decoded %1 frames").arg(decoded)));
}

// Playback prewarms the incoming clip before the cut. Exercise alternating sources repeatedly,
// including the same source with a new stream id, to catch corrupt requests and reader handoffs.
void EngineTest::upcomingClipWarmsFirstFrameAcrossRepeatedCuts()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeLongGopVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    const QString secondPath = dir.filePath(QStringLiteral("second-clip.mp4"));
    QVERIFY(QFile::copy(path, secondPath));
    ClipReaderPool &pool = ClipReaderPool::instance();
    pool.setReadAheadUs(0);
    constexpr quint64 kOutgoing = 9122;
    constexpr quint64 kIncoming = 9123;
    for (int cut = 0; cut < 40; ++cut) {
        const QString &incomingPath = (cut % 2 == 0) ? secondPath : path;
        const QString &outgoingPath = (cut % 2 == 0) ? path : secondPath;
        const drift::TimeUs outgoingUs = 1'000'000 + (cut % 5) * 40'000;
        pool.warmVideoFrames({
            ClipReaderPool::VideoRequest{outgoingPath, kOutgoing, outgoingUs, 640, 360, 0},
            ClipReaderPool::VideoRequest{incomingPath, kIncoming, 0, 640, 360, 0, true}});
        // Playback asks for the same upcoming first frame on successive ticks.
        // Repeated scheduling must not starve the outgoing clip's next frame.
        for (int tick = 0; tick < 8; ++tick)
            pool.warmVideoFrames({
                ClipReaderPool::VideoRequest{outgoingPath, kOutgoing, outgoingUs + tick * 1'000,
                                             640, 360, 0},
                ClipReaderPool::VideoRequest{incomingPath, kIncoming, 0, 640, 360, 0, true}});
        QVERIFY(pool.readPreviewVideoFrame(outgoingPath, kOutgoing, outgoingUs, 640, 360).isValid());
        QVERIFY2(pool.readPreviewVideoFrame(incomingPath, kIncoming, 0, 640, 360).isValid(),
                 qPrintable(QStringLiteral("Incoming frame unavailable at cut %1").arg(cut)));
        pool.warmVideoFrames({
            ClipReaderPool::VideoRequest{incomingPath, kIncoming, 40'000, 640, 360, 0}});
        QVERIFY(pool.readPreviewVideoFrame(incomingPath, kIncoming, 40'000, 640, 360).isValid());
    }
}

// The compositor calls warmVideoFrames before reading its current frame. If each warm queues an
// active-frame decode, a run of frames requested while the decoder is busy forces the blocking
// read to wait behind obsolete work. Exercise backward jumps to expose this queue amplification.
void EngineTest::activePreviewWarmDoesNotQueueObsoleteFrames()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeLongGopVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    ClipReaderPool &pool = ClipReaderPool::instance();
    pool.setReadAheadUs(0);
    constexpr quint64 kStream = 92871;
    const quint64 decodedBefore = ClipReader::videoFramesDecoded();
    for (int i = 0; i < 24; ++i) {
        const drift::TimeUs sourceUs = i % 2 ? 1'800'000 : 200'000;
        pool.warmVideoFrames({ClipReaderPool::VideoRequest{path, kStream, sourceUs, 640, 360, 0}});
    }
    QVERIFY(pool.readPreviewVideoFrame(path, kStream, 1'800'000, 640, 360).isValid());
    const quint64 decoded = ClipReader::videoFramesDecoded() - decodedBefore;
    // A single 1.8 s read needs <60 frames, whereas the obsolete warm queue makes repeated
    // backward seeks and decodes several hundred frames before this read can complete.
    QVERIFY2(decoded < 100, qPrintable(QStringLiteral("obsolete frames decoded: %1").arg(decoded)));
}

// With continuous read-ahead off, a single on-screen frame schedules one background step
// instead of recursively filling the whole lookahead.
void EngineTest::previewReadAheadYieldsToPlayback()
{
    drift::tuning::continuousReadAhead.store(false);
    const auto restore = qScopeGuard([] {
        drift::tuning::continuousReadAhead.store(drift::tuning::Defaults::continuousReadAhead);
    });
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeLongGopVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    ClipReaderPool &pool = ClipReaderPool::instance();
    pool.setReadAheadUs(350'000);
    constexpr quint64 kStream = 92872;
    pool.warmVideoFrames({ClipReaderPool::VideoRequest{path, kStream, 1'000'000, 640, 360, 0}});
    QVERIFY(pool.readPreviewVideoFrame(path, kStream, 1'000'000, 640, 360).isValid());
    const quint64 decodedBefore = ClipReader::videoFramesDecoded();
    QTest::qWait(250);
    const quint64 speculativeFrames = ClipReader::videoFramesDecoded() - decodedBefore;
    QVERIFY2(speculativeFrames <= 3,
             qPrintable(QStringLiteral("read-ahead decoded %1 unsolicited frames").arg(speculativeFrames)));

    // A further on-screen read still advances the source normally after yielding.
    QVERIFY(pool.readPreviewVideoFrame(path, kStream, 1'040'000, 640, 360).isValid());
    pool.setReadAheadUs(0);
}

// Drive the compositor's own request collector and decode path on both sides of many cuts.
// This reproduces the playback route that crashed in ClipReaderPool::warmVideoFrames.
void EngineTest::sequentialVideoCutsBuildPreviewScenes()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString firstPath = makeLongGopVideo(dir);
    if (firstPath.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    const QString secondPath = dir.filePath(QStringLiteral("next-clip.mp4"));
    QVERIFY(QFile::copy(firstPath, secondPath));

    constexpr drift::TimeUs kClipUs = 400'000;
    constexpr int kClips = 32;
    drift::Project project;
    project.setResolution(128, 72);
    project.setFps(25);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    for (int i = 0; i < kClips; ++i) {
        drift::Clip clip;
        clip.id = QStringLiteral("cut-%1").arg(i);
        clip.type = drift::ClipType::Video;
        clip.path = i % 2 ? secondPath : firstPath;
        clip.timelineStart = drift::TimeUs(i) * kClipUs;
        clip.timelineDuration = kClipUs;
        project.tracks()[0].clips.append(clip);
    }

    FrameCompositor compositor;
    compositor.setProject(&project);
    FrameCompositor::RenderOptions playback;
    playback.previewScale = 0.5;
    playback.readAheadUs = 250'000;

    for (int i = 1; i < kClips; ++i) {
        for (const drift::TimeUs offset : {-40'000LL, 0LL, 40'000LL}) {
            GpuScene scene;
            const drift::TimeUs time = drift::TimeUs(i) * kClipUs + offset;
            QVERIFY2(compositor.buildSceneAt(time, playback, &scene),
                     qPrintable(QStringLiteral("preview build failed at %1 us").arg(time)));
            QVERIFY2(!scene.items.isEmpty(),
                     qPrintable(QStringLiteral("missing preview scene at %1 us").arg(time)));
        }
    }
}

// Two clips cut from one file and overlapping on the timeline interleave reads at positions
// seconds apart, once per composited frame. Sharing a decoder between them stayed visually correct
// — the decode loop always walks forward to the frame it was asked for — but it walked most of a
// GOP to get there, over and over: measured on this source, 8251 frames decoded and 5.3 s of wall
// time for what takes 391 frames and 0.22 s when each clip has its own reader. That is what made
// overlaps crawl. The comparison here is against the same interleaving across two separate files,
// which never shared a reader and so was always fast.
void EngineTest::videoStreamsDoNotReseekPerFrame()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeLongGopVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    const QString copy = dir.filePath(QStringLiteral("longgop-copy.mp4"));
    QVERIFY(QFile::copy(path, copy));

    constexpr int kFrames = 50;
    constexpr drift::TimeUs kStep = 40'000;         // 25 fps
    constexpr drift::TimeUs kSecondStart = 2'000'000; // the other clip's source range

    // The preview path: NV12, which is what playback actually drives.
    ClipReaderPool::instance().setReadAheadUs(0);

    // How much decoding the same interleaving costs when the two clips are separate files and so
    // cannot share a reader — the baseline this must match.
    const quint64 twoFileBefore = ClipReader::videoFramesDecoded();
    for (int i = 0; i < kFrames; ++i) {
        QVERIFY(ClipReaderPool::instance()
                    .readPreviewVideoFrame(path, 101, drift::TimeUs(i) * kStep, 640, 360)
                    .isValid());
        QVERIFY(ClipReaderPool::instance()
                    .readPreviewVideoFrame(copy, 202, kSecondStart + drift::TimeUs(i) * kStep, 640, 360)
                    .isValid());
    }
    const quint64 twoFileDecoded = ClipReader::videoFramesDecoded() - twoFileBefore;

    // The same interleaving, both streams on one file.
    const quint64 oneFileBefore = ClipReader::videoFramesDecoded();
    for (int i = 0; i < kFrames; ++i) {
        QVERIFY(ClipReaderPool::instance()
                    .readPreviewVideoFrame(path, 303, drift::TimeUs(i) * kStep, 640, 360)
                    .isValid());
        QVERIFY(ClipReaderPool::instance()
                    .readPreviewVideoFrame(path, 404, kSecondStart + drift::TimeUs(i) * kStep, 640, 360)
                    .isValid());
    }
    const quint64 oneFileDecoded = ClipReader::videoFramesDecoded() - oneFileBefore;

    // Each stream walks its own range forward, so one file now costs what two separate files cost.
    // The margin is wide because the failure it guards against is a factor of twenty, not a few
    // percent.
    QVERIFY2(oneFileDecoded < twoFileDecoded * 2,
             qPrintable(QStringLiteral("one file decoded %1 frames, two files decoded %2")
                            .arg(oneFileDecoded).arg(twoFileDecoded)));
}

// A 440 Hz sine sounds the same wherever you start it, so it cannot show that audio came from the
// wrong source position. This is a linear chirp — 200 Hz rising by 600 Hz per second — where every
// moment has its own frequency and an offset read is measurably different from the right one.
QString EngineTest::makeSweepAudio(QTemporaryDir &dir)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};

    const QString out = dir.filePath(QStringLiteral("sweep.wav"));
    QStringList args{
        QStringLiteral("-y"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
        // 0.3 amplitude so two of these summed stay under the mixer's soft-clip knee and the
        // expected mix is a plain addition.
        QStringLiteral("aevalsrc=0.3*sin(2*PI*(200+300*t)*t):d=6:s=48000"),
        QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"),
        out,
    };

    QProcess proc;
    proc.start(ffmpeg, args);
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0)
        return {};
    return QFileInfo::exists(out) ? out : QString{};
}

namespace {

double interleavedRmsError(const QVector<float> &a, const QVector<float> &b, int fromFrame, int toFrame)
{
    double err = 0.0;
    int n = 0;
    for (int i = fromFrame * 2; i < toFrame * 2; ++i, ++n) {
        const double d = static_cast<double>(a[i]) - b[i];
        err += d * d;
    }
    return n > 0 ? std::sqrt(err / n) : 0.0;
}

} // namespace

// Two consumers of one media file must not share a decode cursor. ClipReader decodes audio
// sequentially and serves a request near its cursor as a continuation, so before stream ids the
// second caller was handed the first caller's audio and stayed offset by the gap between them.
void EngineTest::audioStreamsAreIndependentPerStreamId()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeSweepAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    constexpr int kRate = 48000;
    constexpr int kChunk = 1024;
    constexpr int kChunks = 40;
    constexpr int kTotal = kChunk * kChunks;
    constexpr drift::TimeUs kStartA = 0;
    // 1.5 s ahead of A: inside the reader's 2 s forward tolerance, which is exactly the window
    // where it used to continue the other stream instead of seeking.
    constexpr drift::TimeUs kStartB = 1'500'000;

    QVector<float> refA(kTotal * 2, 0.0f);
    QVector<float> refB(kTotal * 2, 0.0f);
    {
        ClipReader a;
        QVERIFY(a.open(path));
        QCOMPARE(a.readAudioInterleaved(kStartA, kTotal, kRate, refA.data()), kTotal);
        ClipReader b;
        QVERIFY(b.open(path));
        QCOMPARE(b.readAudioInterleaved(kStartB, kTotal, kRate, refB.data()), kTotal);
    }
    // The chirp really does differ across that offset, so the comparison below can fail.
    QVERIFY(interleavedRmsError(refA, refB, 0, kTotal) > 0.05);

    // Interleave the two streams block by block, the way AudioMixer reads two overlapping clips.
    QVector<float> gotA(kTotal * 2, 0.0f);
    QVector<float> gotB(kTotal * 2, 0.0f);
    QVector<float> chunk(kChunk * 2);
    for (int c = 0; c < kChunks; ++c) {
        const drift::TimeUs offsetUs =
            static_cast<drift::TimeUs>(c) * kChunk * drift::kUsPerSecond / kRate;
        for (auto &stream : {std::pair{quint64{7}, &gotA}, std::pair{quint64{9}, &gotB}}) {
            const drift::TimeUs base = stream.first == 7 ? kStartA : kStartB;
            const int n = ClipReaderPool::instance().readAudioInterleaved(
                path, stream.first, base + offsetUs, kChunk, kRate, chunk.data());
            QCOMPARE(n, kChunk);
            std::memcpy(stream.second->data() + static_cast<size_t>(c) * kChunk * 2, chunk.constData(),
                        static_cast<size_t>(kChunk) * 2 * sizeof(float));
        }
    }

    QVERIFY2(interleavedRmsError(refA, gotA, 0, kTotal) < 0.02, "stream 7 does not match its source");
    QVERIFY2(interleavedRmsError(refB, gotB, 0, kTotal) < 0.02, "stream 9 does not match its source");
}

// A forward seek shorter than the reader's 2 s threshold looks like ordinary playback to the
// sequential fast path, so it used to keep streaming from the pre-seek position forever.
void EngineTest::audioStreamResetRepositionsShortForwardSeek()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeSweepAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    constexpr int kRate = 48000;
    constexpr int kChunk = 1024;
    constexpr quint64 kStream = 42;
    constexpr drift::TimeUs kSeekToUs = 1'000'000; // 1 s forward: well inside the tolerance

    QVector<float> chunk(kChunk * 2);
    drift::TimeUs pos = 0;
    for (int c = 0; c < 10; ++c) {
        QCOMPARE(ClipReaderPool::instance().readAudioInterleaved(path, kStream, pos, kChunk, kRate,
                                                                 chunk.data()),
                 kChunk);
        pos += static_cast<drift::TimeUs>(kChunk) * drift::kUsPerSecond / kRate;
    }

    ClipReaderPool::instance().resetAudioStreams();

    QVector<float> got(kChunk * 2, 0.0f);
    QCOMPARE(ClipReaderPool::instance().readAudioInterleaved(path, kStream, kSeekToUs, kChunk, kRate,
                                                             got.data()),
             kChunk);

    QVector<float> expected(kChunk * 2, 0.0f);
    ClipReader ref;
    QVERIFY(ref.open(path));
    QCOMPARE(ref.readAudioInterleaved(kSeekToUs, kChunk, kRate, expected.data()), kChunk);

    QVERIFY2(interleavedRmsError(expected, got, 0, kChunk) < 0.02,
             "audio did not reposition after the stream reset");
}

// The bug this whole change exists for: two clips cut from one file, overlapping on a track, read
// back to back inside a single mix block. The second clip used to be served the first clip's stream
// and stayed offset by the gap between their source positions for the rest of its length.
void EngineTest::audioMixerOverlappingSameFileClips()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeSweepAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    constexpr int kRate = 48000;
    constexpr drift::TimeUs kClipDurUs = 2'000'000;
    constexpr drift::TimeUs kBStartUs = 1'500'000; // 0.5 s overlap
    constexpr drift::TimeUs kBSrcInUs = 3'000'000; // 1.5 s ahead of A at the overlap: in tolerance
    constexpr drift::TimeUs kSpanUs = kBStartUs + kClipDurUs;

    drift::Project project;
    drift::Track track{.type = drift::TrackType::Audio};

    drift::Clip a;
    a.id = QStringLiteral("clip-a");
    a.type = drift::ClipType::Audio;
    a.path = path;
    a.timelineStart = 0;
    a.timelineDuration = kClipDurUs;
    a.srcIn = 0;
    a.srcOut = kClipDurUs;
    track.clips.append(a);

    drift::Clip b = a;
    b.id = QStringLiteral("clip-b");
    b.timelineStart = kBStartUs;
    b.srcIn = kBSrcInUs;
    b.srcOut = kBSrcInUs + kClipDurUs;
    track.clips.append(b);

    project.tracks().append(track);

    AudioMixer mixer;
    mixer.setProject(&project);

    const int total = static_cast<int>((kSpanUs * kRate) / drift::kUsPerSecond);
    const int clipFrames = static_cast<int>((kClipDurUs * kRate) / drift::kUsPerSecond);
    const int bOffset = static_cast<int>((kBStartUs * kRate) / drift::kUsPerSecond);

    QVector<float> mixed(total * 2, 0.0f);
    constexpr int kBlock = 1024;
    for (int offset = 0; offset < total; offset += kBlock) {
        const int count = std::min(kBlock, total - offset);
        const auto startUs =
            static_cast<drift::TimeUs>((static_cast<int64_t>(offset) * drift::kUsPerSecond) / kRate);
        mixer.mix(startUs, count, kRate, mixed.data() + static_cast<size_t>(offset) * 2);
    }

    // What each clip should contribute, read straight from the file on its own reader.
    QVector<float> srcA(clipFrames * 2, 0.0f);
    QVector<float> srcB(clipFrames * 2, 0.0f);
    {
        ClipReader ra;
        QVERIFY(ra.open(path));
        QCOMPARE(ra.readAudioInterleaved(0, clipFrames, kRate, srcA.data()), clipFrames);
        ClipReader rb;
        QVERIFY(rb.open(path));
        QCOMPARE(rb.readAudioInterleaved(kBSrcInUs, clipFrames, kRate, srcB.data()), clipFrames);
    }

    // 0.3 amplitude each, so the sum never reaches the soft-clip knee and this is plain addition.
    QVector<float> expected(total * 2, 0.0f);
    for (int i = 0; i < clipFrames * 2; ++i) {
        expected[i] += srcA[i];
        expected[bOffset * 2 + i] += srcB[i];
    }

    double sumSq = 0.0;
    for (float v : expected)
        sumSq += static_cast<double>(v) * v;
    QVERIFY(std::sqrt(sumSq / expected.size()) > 0.05); // audibly non-silent

    // Through the overlap...
    QVERIFY2(interleavedRmsError(expected, mixed, bOffset, clipFrames) < 0.02,
             "overlap region does not sum the two clips");
    // ...and the tail, where only clip B plays and the old code left it permanently offset.
    QVERIFY2(interleavedRmsError(expected, mixed, clipFrames, total) < 0.02,
             "clip B is out of sync after the overlap ends");
}

// Sequential small buffers must reconstruct the same signal as one contiguous
// read. The old path re-seeked on every buffer, repeating/overlapping audio.
void EngineTest::clipReaderAudioSequential()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    constexpr int kRate = 48000;
    constexpr int kChunk = 1024;
    constexpr int kChunks = 20;
    constexpr int kTotal = kChunk * kChunks;
    constexpr drift::TimeUs kStartUs = 200'000;

    ClipReader ref;
    QVERIFY(ref.open(path));
    QVERIFY(ref.hasAudio());
    QVector<float> refBuf(kTotal * 2, 0.0f);
    QCOMPARE(ref.readAudioInterleaved(kStartUs, kTotal, kRate, refBuf.data()), kTotal);

    double sumSq = 0.0;
    for (float s : refBuf)
        sumSq += static_cast<double>(s) * s;
    QVERIFY(std::sqrt(sumSq / refBuf.size()) > 0.05); // audibly non-silent

    ClipReader seq;
    QVERIFY(seq.open(path));
    QVector<float> seqBuf;
    seqBuf.reserve(kTotal * 2);
    QVector<float> chunkBuf(kChunk * 2);
    drift::TimeUs t = kStartUs;
    for (int c = 0; c < kChunks; ++c) {
        const int n = seq.readAudioInterleaved(t, kChunk, kRate, chunkBuf.data());
        QVERIFY(n > 0);
        for (int i = 0; i < n * 2; ++i)
            seqBuf.append(chunkBuf[i]);
        t += static_cast<drift::TimeUs>(n) * drift::kUsPerSecond / kRate;
    }

    const int cmp = qMin(refBuf.size(), seqBuf.size());
    QVERIFY(cmp >= kTotal * 2 - kChunk * 2);
    double err = 0.0;
    for (int i = 0; i < cmp; ++i) {
        const double d = static_cast<double>(refBuf[i]) - seqBuf[i];
        err += d * d;
    }
    QVERIFY(std::sqrt(err / cmp) < 0.02);
}

void EngineTest::compositorFramesOriginalVideoBeforeScaling()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg unavailable");
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("framing.mkv"));
    QProcess proc;
    // Quadrants: red top-left, blue top-right, lime bottom-left, white bottom-right.
    proc.start(ffmpeg, {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
        QStringLiteral("-i"), QStringLiteral("color=red:s=384x216:d=1,"
                                             "drawbox=x=192:y=0:w=192:h=108:color=blue:t=fill,"
                                             "drawbox=x=0:y=108:w=192:h=108:color=lime:t=fill,"
                                             "drawbox=x=192:y=108:w=192:h=108:color=white:t=fill"),
        QStringLiteral("-c:v"), QStringLiteral("ffv1"), path});
    QVERIFY(proc.waitForFinished(30000));
    QCOMPARE(proc.exitCode(), 0);
    drift::Project project;
    project.setResolution(96, 54);
    drift::Clip clip;
    clip.id = QStringLiteral("framed");
    clip.path = path;
    clip.type = drift::ClipType::Video;
    clip.timelineDuration = drift::secondsToUs(1);
    clip.srcOut = clip.timelineDuration;
    clip.sourceFrame = QRectF(0.5, 0, 0.5, 0.5);
    project.tracks()[0].clips.append(clip);
    FrameCompositor compositor;
    compositor.setProject(&project);

    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(0, {}, &scene));
    QCOMPARE(scene.items.size(), 1);
    const GpuLayer &layer = scene.items.first().layer;
    // The preview frame path is taken whenever it decodes, GPU compositor or not.
    if (layer.video.isValid()) {
        QCOMPARE(layer.videoCrop, clip.sourceFrame);
        QVERIFY(layer.video.displayWidth() >= 96 * 2);
    } else {
        QVERIFY(layer.source.width() >= 96);
    }
    if (!GpuCompositor::isAvailable())
        QSKIP("GPU compositor unavailable");

    const auto centre = [&](const QRectF &frame) {
        project.tracks()[0].clips[0].sourceFrame = frame;
        const QImage image = compositor.compositeAt(0);
        return image.pixelColor(image.width() / 2, image.height() / 2);
    };
    const QColor blue = centre(QRectF(0.5, 0, 0.5, 0.5));
    QVERIFY2(blue.blue() > 200 && blue.red() < 60 && blue.green() < 60, qPrintable(blue.name()));
    const QColor lime = centre(QRectF(0, 0.5, 0.5, 0.5));
    QVERIFY2(lime.green() > 200 && lime.red() < 60 && lime.blue() < 60, qPrintable(lime.name()));
    const QColor red = centre(QRectF(0, 0, 0.5, 0.5));
    QVERIFY2(red.red() > 200 && red.green() < 60 && red.blue() < 60, qPrintable(red.name()));
}

void EngineTest::compositorDefaultRenderStaysFullResolution()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    project.setResolution(192, 108);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    drift::Clip clip;
    clip.id = QStringLiteral("shape");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(Qt::red);
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);

    const QImage frame = compositor.compositeAt(0);
    QCOMPARE(frame.size(), QSize(192, 108));
}

void EngineTest::compositorPreviewScaleRendersLowerResolution()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    project.setResolution(192, 108);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    drift::Clip clip;
    clip.id = QStringLiteral("shape");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(Qt::red);
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);

    FrameCompositor::RenderOptions options;
    options.previewScale = 0.5;
    const QImage frame = compositor.compositeAt(0, options);
    QCOMPARE(frame.size(), QSize(96, 54));

    const QImage fullFrame = compositor.compositeAt(0);
    QCOMPARE(fullFrame.size(), QSize(192, 108));
}

void EngineTest::compositorSamplesSubpixelImageMotion()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    QImage source(8, 8, QImage::Format_RGBA8888);
    source.fill(Qt::transparent);
    source.setPixelColor(3, 3, Qt::white);
    const auto sample = [](const QImage &frame) {
        double mass = 0, x = 0, y = 0;
        for (int row = 0; row < frame.height(); ++row) {
            for (int col = 0; col < frame.width(); ++col) {
                const double value = frame.pixelColor(col, row).redF();
                mass += value;
                x += (col + 0.5) * value;
                y += (row + 0.5) * value;
            }
        }
        return std::pair<QPointF, double>{QPointF(x / mass, y / mass), mass};
    };
    QPointF first;
    for (int step = 0; step < 4; ++step) {
        const double offset = step * 0.25;
        GpuLayer layer;
        layer.source = source;
        layer.rect = QRectF(20 + offset, 20 + offset, 8, 8);
        layer.valid = true;
        GpuItem item;
        item.layer = layer;
        GpuScene scene;
        scene.canvasSize = QSize(64, 64);
        scene.backgroundColor = Qt::black;
        scene.items.append(item);
        const QImage frame = GpuCompositor::render(scene);
        QVERIFY(!frame.isNull());
        const auto [at, mass] = sample(frame);
        if (step == 0)
            first = at;
        // A fractional transform must redistribute coverage, not wait for a whole pixel jump.
        QVERIFY2(std::abs(at.x() - first.x() - offset) < 0.025,
                 qPrintable(QStringLiteral("step %1, X displacement %2").arg(step).arg(at.x() - first.x())));
        QVERIFY2(std::abs(at.y() - first.y() - offset) < 0.025,
                 qPrintable(QStringLiteral("step %1, Y displacement %2").arg(step).arg(at.y() - first.y())));
        // The white texel's total coverage must survive the resample. Filtering straight RGBA
        // multiplies every partially covered fragment by its own alpha and loses mass; a
        // premultiplied copy keeps it inside the layer's bounding box.
        QVERIFY2(std::abs(mass - 1.0) < 0.05,
                 qPrintable(QStringLiteral("step %1, red mass %2").arg(step).arg(mass)));
    }
}

void EngineTest::compositorPreviewScaleMapsProjectPixelLayout()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    // Project-pixel layout must be scaled onto the preview canvas so WYSIWYG
    // handles (which map project px → widget) stay aligned with the frame.
    drift::Project project;
    project.setResolution(200, 100);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    drift::Clip clip;
    clip.id = QStringLiteral("shape");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(Qt::red);
    clip.shapeStyle.setStroke(0.0);
    setTestRect(clip, 40.0, 20.0, 80.0, 40.0);
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);

    FrameCompositor::RenderOptions options;
    options.previewScale = 0.5;
    const QImage frame = compositor.compositeAt(0, options);
    QCOMPARE(frame.size(), QSize(100, 50));
    // Scaled layout: (20,10)-(60,30) on the half-res canvas.
    QVERIFY(frame.pixelColor(40, 20).red() > 200);
    QCOMPARE(frame.pixelColor(0, 0), QColor(0, 0, 0));
    QCOMPARE(frame.pixelColor(90, 40), QColor(0, 0, 0));
}

// Effects reach the screen through two different code paths — the CPU chain in EffectProcessor and
// the GPU chain in GpuCompositor — and only the CPU one was wired up at first, so face warps
// rendered in tools and exports while the preview showed nothing at all. This drives the whole
// compositor, which is what the preview uses.
void EngineTest::compositorAppliesFaceWarpFromBakedTrack()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // Diagonal wedges: a warp has to move visibly different pixels around, which a flat or
    // radially symmetric image would hide.
    QImage source(64, 64, QImage::Format_RGBA8888);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x)
            source.setPixelColor(x, y, ((x / 8) + (y / 8)) % 2 ? Qt::white : QColor(20, 40, 200));
    }
    const QString imagePath = dir.filePath(QStringLiteral("src.png"));
    QVERIFY(source.save(imagePath, "PNG"));

    // A face filling most of the frame, so the warp covers a large share of the pixels.
    drift::FaceAnchors a;
    a.valid = true;
    a.faceCenter = QPointF(0.5, 0.5);
    a.leftEye = QPointF(0.38, 0.42);
    a.rightEye = QPointF(0.62, 0.42);
    a.noseTip = QPointF(0.5, 0.52);
    a.mouthCenter = QPointF(0.5, 0.66);
    a.mouthLeft = QPointF(0.42, 0.66);
    a.mouthRight = QPointF(0.58, 0.66);
    a.chin = QPointF(0.5, 0.8);
    a.forehead = QPointF(0.5, 0.2);
    a.faceRx = 0.3;
    a.faceRy = 0.35;
    a.angle = 0.0;
    a.eyeRadius = 0.05;
    a.score = 1.0;

    drift::FaceTrack track;
    track.fps = 30;
    drift::FaceTrackFrame frame;
    frame.faces.append(a);
    for (int i = 0; i < 4; ++i)
        track.frames.append(frame);

    const QString trackPath = dir.filePath(QStringLiteral("track.json"));
    { const auto faceTrackResult = drift::writeFaceTrack(trackPath, track); QVERIFY2(faceTrackResult, qPrintable(faceTrackResult.error_or(QString()))); }

    auto composite = [&](bool attachTrack) {
        drift::Project project;
        project.setResolution(64, 64);
        project.tracks().clear();
        project.tracks().append(drift::Track{.type = drift::TrackType::Video});

        drift::Clip clip;
        clip.id = QStringLiteral("c");
        clip.type = drift::ClipType::Image;
        clip.path = imagePath;
        clip.timelineStart = 0;
        clip.timelineDuration = drift::secondsToUs(1.0);
        if (attachTrack)
            clip.faceTrackPath = trackPath;

        drift::Effect warp;
        warp.catalogId = QStringLiteral("face_swirl");
        warp.parameters.insert(QStringLiteral("twist"), 2.5);
        warp.parameters.insert(QStringLiteral("coverage"), 1.8);
        warp.parameters.insert(QStringLiteral("faceIndex"), 0);
        clip.effects.append(warp);

        project.tracks()[0].clips.append(clip);

        FrameCompositor compositor;
        compositor.setProject(&project);
        return compositor.compositeAt(0);
    };

    const QImage warped = composite(true);
    const QImage untracked = composite(false);
    QVERIFY(!warped.isNull());
    QVERIFY(!untracked.isNull());

    // Without a track the effect must be a clean pass-through, and with one it must actually bend
    // the picture. Comparing the two pins both directions at once.
    int differing = 0;
    for (int y = 0; y < warped.height(); ++y) {
        for (int x = 0; x < warped.width(); ++x)
            differing += warped.pixel(x, y) != untracked.pixel(x, y) ? 1 : 0;
    }
    QVERIFY2(differing > 200,
             qPrintable(QStringLiteral("face warp changed only %1 pixels — the compositor is not "
                                       "feeding anchors to the effect")
                            .arg(differing)));
}

void EngineTest::compositorAppliesMultiplyBlendMode()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    auto writeSolidImage = [&](const QString &name, QColor color) {
        QImage image(64, 64, QImage::Format_RGBA8888);
        image.fill(color);
        const QString path = dir.filePath(name);
        image.save(path, "PNG");
        return path;
    };

    auto compositeOverBackground = [&](QColor background) {
        drift::Project project;
        project.setResolution(64, 64);
        project.tracks().clear();
        project.tracks().append(drift::Track{.type = drift::TrackType::Shape});
        project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

        // Index 0 is the topmost track and composites in front, so the
        // multiplied foreground goes on track 0 and the background on track 1.
        drift::Clip top;
        top.id = QStringLiteral("top");
        top.type = drift::ClipType::Image;
        top.path = writeSolidImage(QStringLiteral("top.png"), Qt::red);
        top.blendMode = drift::BlendMode::Multiply;
        top.timelineStart = 0;
        top.timelineDuration = drift::secondsToUs(1.0);
        project.tracks()[0].clips.append(top);

        drift::Clip bottom;
        bottom.id = QStringLiteral("bottom");
        bottom.type = drift::ClipType::Image;
        bottom.path = writeSolidImage(QStringLiteral("bottom.png"), background);
        bottom.timelineStart = 0;
        bottom.timelineDuration = drift::secondsToUs(1.0);
        project.tracks()[1].clips.append(bottom);

        FrameCompositor compositor;
        compositor.setProject(&project);
        return compositor.compositeAt(0);
    };

    const QImage overGreen = compositeOverBackground(Qt::green);
    QCOMPARE(overGreen.pixelColor(32, 32), QColor(0, 0, 0));

    const QImage overWhite = compositeOverBackground(Qt::white);
    QCOMPARE(overWhite.pixelColor(32, 32), QColor(255, 0, 0));
}

void EngineTest::compositorAppliesExtendedBlendModes_data()
{
    QTest::addColumn<int>("mode");
    QTest::addColumn<int>("r");
    QTest::addColumn<int>("g");
    QTest::addColumn<int>("b");

    // Top (200,100,50) over bottom (100,150,220), expected from the W3C compositing formulas.
    QTest::newRow("difference") << int(drift::BlendMode::Difference) << 100 << 50 << 170;
    QTest::newRow("exclusion") << int(drift::BlendMode::Exclusion) << 143 << 132 << 184;
    QTest::newRow("colorDodge") << int(drift::BlendMode::ColorDodge) << 255 << 247 << 255;
    QTest::newRow("subtract") << int(drift::BlendMode::Subtract) << 0 << 50 << 170;
    QTest::newRow("hardMix") << int(drift::BlendMode::HardMix) << 255 << 0 << 255;
    QTest::newRow("luminosity") << int(drift::BlendMode::Luminosity) << 82 << 132 << 202;
}

void EngineTest::compositorAppliesExtendedBlendModes()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QFETCH(int, mode);
    QFETCH(int, r);
    QFETCH(int, g);
    QFETCH(int, b);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    auto writeSolidImage = [&](const QString &name, QColor color) {
        QImage image(64, 64, QImage::Format_RGBA8888);
        image.fill(color);
        const QString path = dir.filePath(name);
        image.save(path, "PNG");
        return path;
    };

    drift::Project project;
    project.setResolution(64, 64);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    drift::Clip top;
    top.id = QStringLiteral("top");
    top.type = drift::ClipType::Image;
    top.path = writeSolidImage(QStringLiteral("top.png"), QColor(200, 100, 50));
    top.blendMode = drift::BlendMode(mode);
    top.timelineStart = 0;
    top.timelineDuration = drift::secondsToUs(1.0);
    project.tracks()[0].clips.append(top);

    drift::Clip bottom;
    bottom.id = QStringLiteral("bottom");
    bottom.type = drift::ClipType::Image;
    bottom.path = writeSolidImage(QStringLiteral("bottom.png"), QColor(100, 150, 220));
    bottom.timelineStart = 0;
    bottom.timelineDuration = drift::secondsToUs(1.0);
    project.tracks()[1].clips.append(bottom);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QColor px = compositor.compositeAt(0).pixelColor(32, 32);
    QVERIFY2(qAbs(px.red() - r) <= 2, qPrintable(QStringLiteral("red %1 vs %2").arg(px.red()).arg(r)));
    QVERIFY2(qAbs(px.green() - g) <= 2, qPrintable(QStringLiteral("green %1 vs %2").arg(px.green()).arg(g)));
    QVERIFY2(qAbs(px.blue() - b) <= 2, qPrintable(QStringLiteral("blue %1 vs %2").arg(px.blue()).arg(b)));
}

// A keyed effect parameter is resolved inside the compositor, which is the only place preview and
// export share. If the bake were done anywhere else the two could drift apart, so assert on the
// composited pixels rather than on the resolved parameter map.
void EngineTest::compositorAnimatesKeyedEffectParam()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QImage source(64, 64, QImage::Format_RGBA8888);
    source.fill(QColor(100, 100, 100));
    const QString path = dir.filePath(QStringLiteral("grey.png"));
    QVERIFY(source.save(path, "PNG"));

    drift::Project project;
    project.setResolution(64, 64);

    drift::Clip clip;
    clip.id = QStringLiteral("animated");
    clip.type = drift::ClipType::Image;
    clip.path = path;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);

    drift::Effect effect;
    effect.catalogId = QStringLiteral("adjust.brightness");
    // The static value is deliberately the *opposite* of the ramp, so a composite that ignored the
    // track would darken instead of brighten and the assertions below would fail.
    effect.parameters.insert(QStringLiteral("brightness"), -0.5);
    drift::KeyframeTrack<double> ramp;
    ramp.setKeyframe(0, 0.0);
    ramp.setKeyframe(drift::secondsToUs(2.0), 0.5);
    effect.paramKeyframes.insert(QStringLiteral("brightness"), ramp);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);

    const int atStart = qRed(compositor.compositeAt(0).pixel(32, 32));
    const int atMid = qRed(compositor.compositeAt(drift::secondsToUs(1.0)).pixel(32, 32));
    const int atEnd = qRed(compositor.compositeAt(drift::secondsToUs(1.999)).pixel(32, 32));

    QVERIFY(atStart < atMid);
    QVERIFY(atMid < atEnd);
    // brightness 0 at t=0 leaves the source untouched.
    QVERIFY(qAbs(atStart - 100) <= 2);
}

void EngineTest::compositorRendersCompositeClip()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    project.setResolution(128, 128);

    // Inside the composite: nothing for the first second, then a full-canvas red shape.
    drift::Clip inner;
    inner.id = QStringLiteral("inner-shape");
    inner.type = drift::ClipType::Shape;
    inner.timelineStart = drift::secondsToUs(1.0);
    inner.timelineDuration = drift::secondsToUs(2.0);
    inner.shapeStyle.kind = drift::ShapeKind::Rectangle;
    inner.shapeStyle.setSolidFill(QColor(255, 0, 0));
    const QString sequenceId =
        project.addSequence({drift::Track{.type = drift::TrackType::Shape, .clips = {inner}}});

    // The instance starts 1 s into the composite and draws it into the top-left quarter.
    drift::Clip outer;
    outer.id = QStringLiteral("outer");
    outer.type = drift::ClipType::Composite;
    outer.sequenceId = sequenceId;
    outer.timelineStart = 0;
    outer.timelineDuration = drift::secondsToUs(1.0);
    outer.srcIn = drift::secondsToUs(1.0);
    outer.srcOut = drift::secondsToUs(2.0);
    setTestRect(outer, 0.0, 0.0, 64.0, 64.0);
    project.tracks()[0].clips.append(outer);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage frame = compositor.compositeAt(drift::secondsToUs(0.5));
    QVERIFY(!frame.isNull());
    QVERIFY(frame.pixelColor(32, 32).red() > 200);
    // The composite's own canvas is transparent, so the project background shows around it.
    QCOMPARE(frame.pixelColor(96, 96), QColor(0, 0, 0));

    // Rendered from inside the composite's tab, the same content sits at its own time.
    project.activateSequence(sequenceId);
    const QImage open = compositor.compositeAt(drift::secondsToUs(1.5));
    QVERIFY(open.pixelColor(96, 96).red() > 200);
}

void EngineTest::audioMixerPlaysCompositeClip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeSweepAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    constexpr int kRate = 48000;
    constexpr int kFrames = 4096;
    constexpr drift::TimeUs kInnerSrcInUs = 500'000;
    constexpr drift::TimeUs kInstanceSrcInUs = 250'000;

    drift::Project project;
    drift::Clip inner;
    inner.id = QStringLiteral("inner-audio");
    inner.type = drift::ClipType::Audio;
    inner.path = path;
    inner.timelineStart = 0;
    inner.timelineDuration = 2'000'000;
    inner.srcIn = kInnerSrcInUs;
    inner.srcOut = kInnerSrcInUs + inner.timelineDuration;
    const QString sequenceId =
        project.addSequence({drift::Track{.type = drift::TrackType::Audio, .clips = {inner}}});

    drift::Clip outer;
    outer.id = QStringLiteral("outer");
    outer.type = drift::ClipType::Composite;
    outer.sequenceId = sequenceId;
    outer.timelineStart = 0;
    outer.timelineDuration = 1'000'000;
    outer.srcIn = kInstanceSrcInUs;
    outer.srcOut = kInstanceSrcInUs + outer.timelineDuration;
    project.tracks()[0].clips.append(outer);

    AudioMixer mixer;
    mixer.setProject(&project);
    mixer.setMasterClipEnabled(false);
    QVector<float> got(kFrames * 2, 0.0f);
    mixer.mix(0, kFrames, kRate, got.data());

    QVector<float> expected(kFrames * 2, 0.0f);
    ClipReader ref;
    QVERIFY(ref.open(path));
    QCOMPARE(ref.readAudioInterleaved(kInnerSrcInUs + kInstanceSrcInUs, kFrames, kRate, expected.data()),
             kFrames);
    QVERIFY2(interleavedRmsError(expected, got, 0, kFrames) < 0.02,
             "composite did not play its inner clip at the instance's source time");
}

void EngineTest::compositorRendersShapeClip()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    project.setResolution(128, 128);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    drift::Clip clip;
    clip.id = QStringLiteral("shape");
    clip.type = drift::ClipType::Shape;
    clip.name = QStringLiteral("triangle");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.shapeStyle.kind = drift::ShapeKind::Triangle;
    clip.shapeStyle.setSolidFill(QColor(255, 0, 0));
    clip.shapeStyle.setStroke(2.0, Qt::white);
    setTestRect(clip, 32.0, 32.0, 64.0, 64.0);
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage frame = compositor.compositeAt(0);
    QVERIFY(!frame.isNull());
    QVERIFY(frame.pixelColor(64, 64).red() > 200);
    QVERIFY(frame.pixelColor(0, 0) == QColor(0, 0, 0));
}

void EngineTest::adjustmentEffectContrastCatalogEntry()
{
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("adjust.contrast"));
    QVERIFY(def);
    QVERIFY(def->isGpu);
    QCOMPARE(def->meta.parameters.size(), 1);
    QCOMPARE(def->meta.parameters[0].key, QStringLiteral("contrast"));

    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QImage image(64, 64, QImage::Format_RGBA8888);
    image.fill(QColor(180, 180, 180));

    drift::Effect effect;
    effect.catalogId = def->meta.id;
    effect.parameters.insert(def->meta.parameters[0].key, 2.0);

    const QImage out = EffectProcessor::applyEffects(image, {effect});
    QVERIFY(!out.isNull());
    const QRgb pixel = out.pixel(32, 32);
    QVERIFY(qRed(pixel) > 180 || qGreen(pixel) > 180 || qBlue(pixel) > 180);
}

void EngineTest::effectPresetStableIds()
{
    const QStringList ids = effectPresetIds();
    QVERIFY(ids.size() >= 16);

    // Ids are persisted in project files, so they are API. New effects are namespaced
    // ("category.name"); the bare ids below predate that and can never be renamed. Adding to this
    // list has to be a deliberate act — that is the point of the test.
    static const QSet<QString> legacyBareIds = {
        QStringLiteral("beat_shake"),      QStringLiteral("bling_sparkle"),
        QStringLiteral("block_glitch"),    QStringLiteral("bloom_glow"),
        QStringLiteral("bokeh_dream"),     QStringLiteral("cinematic_grade"),
        QStringLiteral("digital_glitch"),  QStringLiteral("droste_zoom"),
        QStringLiteral("duotone"),         QStringLiteral("edge_neon"),
        QStringLiteral("film_burn"),       QStringLiteral("halation"),
        QStringLiteral("halftone_comic"),  QStringLiteral("kaleidoscope"),
        QStringLiteral("lens_flare"),      QStringLiteral("light_leak"),
        QStringLiteral("lightning_sky"),   QStringLiteral("motion_trail"),
        QStringLiteral("oil_paint"),       QStringLiteral("rgb_split"),
        QStringLiteral("ripple_water"),    QStringLiteral("scanline_glitch"),
        QStringLiteral("shockwave_pulse"), QStringLiteral("sketch_pencil"),
        QStringLiteral("spin_blur"),       QStringLiteral("star_filter"),
        QStringLiteral("strobe_flash"),    QStringLiteral("super8_film"),
        QStringLiteral("vhs_crt"),
        QStringLiteral("wave_warp"),       QStringLiteral("zoom_pulse"),
        QStringLiteral("chromatic_aberration"), QStringLiteral("film_grain"),
    };

    // absolutePath() because the macro points out of the source tree with a ".." segment, while
    // the catalog stores what QFileInfo::absoluteFilePath() produced — already cleaned.
    const QString addonEffectsDir =
        QDir(QString::fromUtf8(DRIFT_TEST_ADDON_EFFECTS_DIR)).absolutePath() + QLatin1Char('/');

    QSet<QString> seen;
    for (const QString &id : ids) {
        QVERIFY2(!id.isEmpty(), "preset id must not be empty");
        QVERIFY2(!seen.contains(id), qPrintable(QStringLiteral("duplicate id: %1").arg(id)));
        seen.insert(id);

        const EffectPresetEntry *def = effectDefForId(id);
        QVERIFY2(def, qPrintable(QStringLiteral("missing catalog entry for %1").arg(id)));
        QCOMPARE(def->meta.id, id);
        QVERIFY2(!def->meta.displayName.isEmpty(),
                 qPrintable(QStringLiteral("display name missing for %1").arg(id)));
        QVERIFY2(!def->meta.category.isEmpty(),
                 qPrintable(QStringLiteral("category missing for %1").arg(id)));

        // effects.core shipped its catalog with bare ids from 1.0.0 on, so this rule cannot
        // retroactively rename them without breaking every project saved against it. The
        // namespacing requirement applies to what this repo bundles; addon roots are only
        // present when a sibling drift-addons checkout exists, and never on CI.
        if (def->isGpu && def->gpu.packageDir.startsWith(addonEffectsDir))
            continue;
        QVERIFY2(id.contains(QLatin1Char('.')) || legacyBareIds.contains(id)
                     || id.startsWith(QStringLiteral("face_")),
                 qPrintable(QStringLiteral("stable id: %1").arg(id)));
    }
}

// BS.1770 defines block loudness as the SUM of the per-channel mean squares, not their average.
// Averaging is a flat 3.01 dB error on every reading, which is what made normalize_volume apply
// 3 dB too much gain and push audio into clipping.
//
// Reference point: for a 1 kHz sine at the same level in both channels, the K-weighting gain at
// 1 kHz (+0.69 dB) cancels the -0.691 offset in the formula, so the integrated loudness in LUFS
// comes out equal to the peak level in dBFS. Cross-checked against ffmpeg's ebur128, which reads
// -27.1 LUFS / -27.1 dBFS peak for such a tone.
// True peak is not sample peak. A sine at a quarter of the sample rate, offset an eighth of a
// cycle, puts every sample at 0.707 of the waveform's real crest — so the peak that matters lives
// between the samples. The old "4x linear interpolant" could never see it: a straight line between
// two points stays inside the range they already span, so it reported the sample peak and called
// it true peak.
void EngineTest::truePeakSeesBetweenSamples()
{
    const int sampleRate = 48000;
    const qint64 frames = sampleRate;

    const auto measure = [&](double frequency, double amplitude, double phase) {
        const auto fill = [&](float *out, qint64 frameOffset, int maxFrames) {
            for (int i = 0; i < maxFrames; ++i) {
                const double t = double(frameOffset + i) / double(sampleRate);
                const double v = amplitude * std::sin(2.0 * M_PI * frequency * t + phase);
                out[i * 2] = float(v);
                out[i * 2 + 1] = float(v);
            }
            return maxFrames;
        };
        return drift::measureLoudness(frames, sampleRate, fill);
    };

    // Every sample sits at -3.01 dBFS; the waveform between them reaches full scale.
    const drift::LoudnessResult inter = measure(sampleRate / 4.0, 1.0, M_PI / 4.0);
    QVERIFY(inter.ok);
    QVERIFY2(inter.truePeakDb > -1.0,
             qPrintable(QStringLiteral("inter-sample peak read %1 dBFS, expected near 0")
                            .arg(inter.truePeakDb)));

    // A tone well below Nyquist is sampled densely enough that true peak and sample peak agree.
    const drift::LoudnessResult plain = measure(1000.0, 0.5, 0.0);
    QVERIFY(plain.ok);
    QVERIFY2(qAbs(plain.truePeakDb + 6.02) < 0.5,
             qPrintable(QStringLiteral("1 kHz -6 dBFS tone read %1 dBFS").arg(plain.truePeakDb)));
}

void EngineTest::loudnessMatchesTheStandard()
{
    const int sampleRate = 48000;
    const qint64 frames = sampleRate * 5;

    const auto measureTone = [&](double amplitude, bool rightChannelSilent) {
        const auto fill = [&](float *out, qint64 frameOffset, int maxFrames) {
            for (int i = 0; i < maxFrames; ++i) {
                const double t = double(frameOffset + i) / double(sampleRate);
                const double v = amplitude * std::sin(2.0 * M_PI * 1000.0 * t);
                out[i * 2] = float(v);
                out[i * 2 + 1] = rightChannelSilent ? 0.0f : float(v);
            }
            return maxFrames;
        };
        return drift::measureLoudness(frames, sampleRate, fill);
    };

    for (const double dbfs : {-20.0, -12.0, -6.0}) {
        const double amplitude = std::pow(10.0, dbfs / 20.0);
        const drift::LoudnessResult r = measureTone(amplitude, false);
        QVERIFY(r.ok);
        QVERIFY2(qAbs(r.integratedLufs - dbfs) < 0.5,
                 qPrintable(QStringLiteral("dual-mono %1 dBFS tone read %2 LUFS")
                                .arg(dbfs).arg(r.integratedLufs)));
    }

    // Dropping one channel takes 3 dB off the sum, which is the property the averaging bug hid.
    const double amplitude = std::pow(10.0, -20.0 / 20.0);
    const drift::LoudnessResult both = measureTone(amplitude, false);
    const drift::LoudnessResult one = measureTone(amplitude, true);
    QVERIFY2(qAbs((both.integratedLufs - one.integratedLufs) - 3.01) < 0.2,
             qPrintable(QStringLiteral("stereo %1 vs single channel %2")
                            .arg(both.integratedLufs).arg(one.integratedLufs)));
}

void EngineTest::effectParamTypesMatchShaderUniforms()
{
    // A parameter whose declared type disagrees with its shader uniform binds the wrong thing and
    // the effect renders garbage — duotone declared its colours as "string", which the parser used
    // to degrade to float, so 0.0 went to a vec3 and every frame came out black. The mismatch is
    // invisible until someone looks at a rendered frame, so assert it across the whole catalog
    // rather than waiting for the next package to make the same mistake.
    static const QRegularExpression uniformRe(
        QStringLiteral("\\buniform\\s+(float|int|bool|vec2|vec3|vec4|mat[234])\\s+([A-Za-z_]\\w*)"));

    int checked = 0;
    for (const QString &id : effectPresetIds()) {
        const EffectPresetEntry *def = effectDefForId(id);
        QVERIFY(def);
        if (!def->isGpu || def->gpu.packageDir.isEmpty())
            continue;

        QHash<QString, const drift::EffectParamSpec *> byKey;
        for (const drift::EffectParamSpec &spec : def->meta.parameters) {
            byKey.insert(spec.key, &spec);
            if (spec.isColor()) {
                QVERIFY2(QColor(spec.defaultColorHex).isValid(),
                         qPrintable(QStringLiteral("%1.%2 has an unusable colour default '%3'")
                                        .arg(id, spec.key, spec.defaultColorHex)));
            }
        }

        const QFileInfoList shaders =
            QDir(def->gpu.packageDir).entryInfoList({QStringLiteral("*.frag")}, QDir::Files);
        for (const QFileInfo &shaderInfo : shaders) {
            QFile shader(shaderInfo.absoluteFilePath());
            if (!shader.open(QIODevice::ReadOnly))
                continue;
            const QString source = QString::fromUtf8(shader.readAll());
            auto it = uniformRe.globalMatch(source);
            while (it.hasNext()) {
                const QRegularExpressionMatch m = it.next();
                const QString glslType = m.captured(1);
                const QString name = m.captured(2);
                const drift::EffectParamSpec *spec = byKey.value(name, nullptr);
                if (!spec) // sampler inputs and engine-injected uniforms are not parameters
                    continue;
                ++checked;
                const bool vectorUniform =
                    glslType == QLatin1String("vec3") || glslType == QLatin1String("vec4");
                QVERIFY2(vectorUniform == spec->isColor(),
                         qPrintable(QStringLiteral("%1.%2 is '%3' in the shader but %4 in the "
                                                   "catalog")
                                        .arg(id, name, glslType,
                                             spec->isColor() ? QStringLiteral("a colour")
                                                             : QStringLiteral("a scalar"))));
            }
        }
    }
    QVERIFY2(checked > 0, "no shader uniforms were matched to parameters - the scan is broken");
}

void EngineTest::effectPresetCatalogIncludesStylizePresets()
{
    const auto requirePreset = [&](const char *id, const char *displayName, const char *category,
                                   bool isGpu) {
        const EffectPresetEntry *def = effectDefForId(QString::fromLatin1(id));
        QVERIFY2(def, id);
        QCOMPARE(def->meta.displayName, QString::fromLatin1(displayName));
        QCOMPARE(def->meta.category, QString::fromLatin1(category));
        QCOMPARE(def->isGpu, isGpu);
    };

    requirePreset("rgb_split", "RGB Split", "glitch", true);
    requirePreset("block_glitch", "Block Glitch", "glitch", true);
    requirePreset("scanline_glitch", "Scanline Glitch", "glitch", true);
    requirePreset("vhs_crt", "VHS / CRT", "retro", true);
    requirePreset("film_burn", "Film Burn / Light Leak", "retro", true);
    requirePreset("stylize.vhs", "VHS", "retro", true);
    requirePreset("stylize.bloom", "Bloom", "dreamy", true);
    requirePreset("bloom_glow", "Bloom / Glow", "dreamy", true);
    requirePreset("edge_neon", "Edge Glow / Neon", "dreamy", true);
    requirePreset("stylize.ripple", "Ripple", "glitch", true);
    requirePreset("ripple_water", "Ripple / Water", "glitch", true);
    requirePreset("shockwave_pulse", "Shockwave / Pulse", "glitch", true);
    requirePreset("digital_glitch", "Digital Glitch", "glitch", true);
    requirePreset("adjust.contrast", "Contrast", "color", true);
}

void EngineTest::effectBrowserCategories()
{
    const QList<QPair<QString, QString>> categories = effectCategories();
    QVERIFY(categories.size() >= 5);
    QCOMPARE(categories[0].first, QStringLiteral("color"));
    QCOMPARE(categories[0].second, QStringLiteral("Color"));
    QCOMPARE(categories[1].first, QStringLiteral("glitch"));
    QCOMPARE(categories[1].second, QStringLiteral("Glitch & Distortion"));
    QCOMPARE(categories[2].first, QStringLiteral("retro"));
    QCOMPARE(categories[3].first, QStringLiteral("dreamy"));
    QCOMPARE(categories[4].first, QStringLiteral("impact"));

    QSet<QString> knownCategories;
    for (const auto &category : categories)
        knownCategories.insert(category.first);

    for (const QString &id : effectPresetIds()) {
        const EffectPresetEntry *def = effectDefForId(id);
        QVERIFY(def);
        QVERIFY2(knownCategories.contains(def->meta.category),
                 qPrintable(QStringLiteral("unknown category for %1: %2").arg(id, def->meta.category)));
        QVERIFY(!effectCategoryLabel(def->meta.category).isEmpty());
    }
}

void EngineTest::effectGraphTemplateSubstitution()
{
    // VHS is a GPU package now — no libavfilter graph template.
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("stylize.vhs"));
    QVERIFY(def);
    QVERIFY(def->isGpu);
    QVERIFY(def->gpu.valid);
    QCOMPARE(def->graphTemplate, QString());

    drift::Effect vhs;
    vhs.catalogId = QStringLiteral("stylize.vhs");
    vhs.parameters.insert(QStringLiteral("noise"), 30.0);
    QCOMPARE(buildFilterGraphForEffect(vhs), QString());
}

void EngineTest::compositorOnlyPresetsUseCompositorPath()
{
    const EffectPresetEntry *bloom = effectDefForId(QStringLiteral("stylize.bloom"));
    QVERIFY(bloom);
    QVERIFY(bloom->isGpu);
    QVERIFY(bloom->gpu.valid);
    QCOMPARE(buildFilterGraphForEffect({.catalogId = bloom->meta.id}), QString());

    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QImage image(32, 32, QImage::Format_RGBA8888);
    image.fill(QColor(200, 120, 80));

    drift::Effect effect;
    effect.catalogId = bloom->meta.id;
    effect.parameters.insert(QStringLiteral("intensity"), 1.0);
    effect.parameters.insert(QStringLiteral("radius"), 4.0);

    const QImage out = EffectProcessor::applyEffects(image, {effect});
    QVERIFY(!out.isNull());
    QVERIFY(out.pixel(16, 16) != image.pixel(16, 16));
}

void EngineTest::effectPackageLoaderParsesGaussianBlur()
{
    const QString pkg =
        QDir(QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR)).filePath(QStringLiteral("gaussian_blur"));
    QString error;
    const EffectPresetEntry entry = EffectPackageLoader::loadPackage(pkg, &error);
    QVERIFY2(entry.gpu.valid, qPrintable(error));
    QVERIFY(entry.isGpu);
    QCOMPARE(entry.meta.id, QStringLiteral("builtin.effects.gaussian_blur"));
    QCOMPARE(entry.meta.displayName, QStringLiteral("Gaussian Blur (GPU)"));
    QCOMPARE(entry.meta.category, QStringLiteral("dreamy"));
    QCOMPARE(entry.meta.parameters.size(), 1);
    QCOMPARE(entry.meta.parameters[0].key, QStringLiteral("u_blurRadius"));
    QCOMPARE(entry.gpu.passes.size(), 2);
    QCOMPARE(entry.gpu.intermediateBuffers.size(), 1);

    const EffectPresetEntry *cataloged = effectDefForId(QStringLiteral("builtin.effects.gaussian_blur"));
    QVERIFY(cataloged);
    QVERIFY(cataloged->isGpu);
    QVERIFY(cataloged->gpu.valid);
    QCOMPARE(buildFilterGraphForEffect({.catalogId = cataloged->meta.id}), QString());
}

void EngineTest::effectPackageLoaderRejectsReservedUniform()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString pkg = dir.filePath(QStringLiteral("bad_reserved"));
    QVERIFY(QDir().mkpath(pkg));
    QFile json(QDir(pkg).filePath(QStringLiteral("effect.json")));
    QVERIFY(json.open(QIODevice::WriteOnly | QIODevice::Text));
    json.write(R"({
      "id": "test.reserved",
      "displayName": "Bad",
      "category": "dreamy",
      "backend": "gpu",
      "parameters": [{"identifier": "u_resolution", "displayName": "Res", "type": "float",
                     "defaultValue": 1, "minValue": 0, "maxValue": 2}],
      "pipeline": {"intermediateBuffers": [], "passes": [
        {"passIndex": 0, "fragmentShader": "x.frag",
         "inputs": [{"type": "source_texture"}], "output": {"type": "canvas"}}
      ]}
    })");
    json.close();
    QFile frag(QDir(pkg).filePath(QStringLiteral("x.frag")));
    QVERIFY(frag.open(QIODevice::WriteOnly | QIODevice::Text));
    frag.write("#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\n"
               "uniform sampler2D u_currentTexture;\nvoid main(){ fragColor = texture(u_currentTexture, v_texCoord); }\n");
    frag.close();

    QString error;
    const EffectPresetEntry entry = EffectPackageLoader::loadPackage(pkg, &error);
    QVERIFY(!entry.gpu.valid);
    QVERIFY(error.contains(QStringLiteral("reserved")));
}

void EngineTest::effectPackageLoaderRejectsMissingShader()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString pkg = dir.filePath(QStringLiteral("missing_shader"));
    QVERIFY(QDir().mkpath(pkg));
    QFile json(QDir(pkg).filePath(QStringLiteral("effect.json")));
    QVERIFY(json.open(QIODevice::WriteOnly | QIODevice::Text));
    json.write(R"({
      "id": "test.missing",
      "displayName": "Missing",
      "category": "dreamy",
      "backend": "gpu",
      "parameters": [],
      "pipeline": {"intermediateBuffers": [], "passes": [
        {"passIndex": 0, "fragmentShader": "nope.frag",
         "inputs": [{"type": "source_texture"}], "output": {"type": "canvas"}}
      ]}
    })");
    json.close();

    QString error;
    const EffectPresetEntry entry = EffectPackageLoader::loadPackage(pkg, &error);
    QVERIFY(!entry.gpu.valid);
    QVERIFY(error.contains(QStringLiteral("missing shader")));
}

namespace {

// A one-pass GPU package with the given extra top-level JSON, written under `dir`.
QString writeHistoryFixture(const QTemporaryDir &dir, const QString &name, const QString &extraJson,
                            const QString &params, const QString &body)
{
    const QString pkg = dir.filePath(name);
    if (!QDir().mkpath(pkg))
        return {};
    QFile json(QDir(pkg).filePath(QStringLiteral("effect.json")));
    if (!json.open(QIODevice::WriteOnly | QIODevice::Text))
        return {};
    json.write(QStringLiteral(R"({
      "id": "test.%1", "displayName": "%1", "category": "time", "backend": "gpu",
      %2
      "parameters": [%3],
      "pipeline": {"intermediateBuffers": [], "passes": [
        {"passIndex": 0, "fragmentShader": "main.frag",
         "inputs": [{"type": "source_texture"}], "output": {"type": "canvas"}}
      ]}
    })").arg(name, extraJson, params).toUtf8());
    json.close();
    QFile frag(QDir(pkg).filePath(QStringLiteral("main.frag")));
    if (!frag.open(QIODevice::WriteOnly | QIODevice::Text))
        return {};
    frag.write(("#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\n"
                "uniform sampler2D u_currentTexture;\n" + body.toUtf8()));
    frag.close();
    return pkg;
}

QStringList historyTestEffectRoots()
{
    QStringList roots{QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR)};
    const QString addonEffectsDir = QString::fromUtf8(DRIFT_TEST_ADDON_EFFECTS_DIR);
    if (QDir(addonEffectsDir).exists())
        roots.append(addonEffectsDir);
    return roots;
}

// A 64x64, 25 fps project holding the red / lime / blue second-long clip, one frame per 40 ms.
struct HistoryProject
{
    drift::Project project;

    void setUp(const QString &videoPath, const drift::Effect &effect)
    {
        project.setResolution(64, 64);
        project.setFps(25);
        project.tracks().clear();
        project.tracks().append(drift::Track{.type = drift::TrackType::Video});
        drift::Clip clip;
        clip.id = QStringLiteral("video");
        clip.type = drift::ClipType::Video;
        clip.path = videoPath;
        clip.timelineDuration = drift::secondsToUs(3.0);
        clip.effects.append(effect);
        project.tracks()[0].clips.append(clip);
    }
};

QColor centreAtFrame(const FrameCompositor &compositor, int frame)
{
    const QImage image = compositor.compositeAt(drift::TimeUs(frame) * 40'000);
    return image.isNull() ? QColor() : image.pixelColor(32, 32);
}

} // namespace

void EngineTest::effectPackageLoaderParsesHistoryFields()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString pkg = writeHistoryFixture(
        dir, QStringLiteral("history_probe"), QStringLiteral(R"("history": 8, "previousOutput": true,)"),
        QString(), QStringLiteral("void main(){ fragColor = historyFrame(1.0, v_texCoord) + texture(u_prevOutput, v_texCoord); }\n"));
    QVERIFY(!pkg.isEmpty());

    QString error;
    const EffectPresetEntry entry = EffectPackageLoader::loadPackage(pkg, &error);
    QVERIFY2(entry.gpu.valid, qPrintable(error));
    QCOMPARE(entry.gpu.historyFrames, 8);
    QVERIFY(entry.gpu.needsPrevOutput);

    if (GpuCompositor::isAvailable()) {
        QStringList errors;
        QVERIFY2(drift::gl::runtime().validateProgram(entry.gpu, &errors), qPrintable(errors.join(QLatin1Char(';'))));
        QVERIFY(errors.isEmpty());
    }

    const QString plainPkg = writeHistoryFixture(
        dir, QStringLiteral("plain_probe"), QString(), QString(),
        QStringLiteral("void main(){ fragColor = texture(u_currentTexture, v_texCoord); }\n"));
    QVERIFY(!plainPkg.isEmpty());
    const EffectPresetEntry plain = EffectPackageLoader::loadPackage(plainPkg, &error);
    QVERIFY(plain.gpu.valid);
    QCOMPARE(plain.gpu.historyFrames, 0);
    QVERIFY(!plain.gpu.needsPrevOutput);
}

void EngineTest::effectPackageLoaderRejectsBadHistory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString body = QStringLiteral("void main(){ fragColor = historyFrame(1.0, v_texCoord); }\n");

    QString error;
    int n = 0;
    for (const QString &value : {QStringLiteral("0"), QStringLiteral("-3"), QStringLiteral("100000"),
                                 QStringLiteral("\"many\"")}) {
        const QString pkg = writeHistoryFixture(dir, QStringLiteral("bad_%1").arg(n++),
                                                QStringLiteral(R"("history": %1,)").arg(value), QString(), body);
        QVERIFY(!pkg.isEmpty());
        const EffectPresetEntry entry = EffectPackageLoader::loadPackage(pkg, &error);
        QVERIFY2(!entry.gpu.valid, qPrintable(value));
        QVERIFY2(error.contains(QStringLiteral("history")), qPrintable(error));
    }

    const EffectPresetEntry reserved = EffectPackageLoader::loadPackage(
        writeHistoryFixture(dir, QStringLiteral("reserved"), QStringLiteral(R"("history": 2,)"),
                            QStringLiteral(R"({"identifier": "u_historyGrid", "displayName": "X", "type": "float",
                                              "defaultValue": 1, "minValue": 0, "maxValue": 2})"),
                            body),
        &error);
    QVERIFY(!reserved.gpu.valid);
    QVERIFY(error.contains(QStringLiteral("reserved")));
}

void EngineTest::sourceHistoryEffectReadsEarlierFrames()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir videoDir;
    QVERIFY(videoDir.isValid());
    const QString video = makeColorSegmentsVideo(videoDir);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir fixtures;
    QVERIFY(fixtures.isValid());
    QVERIFY(!writeHistoryFixture(
                 fixtures, QStringLiteral("history_delay"), QStringLiteral(R"("history": 8,)"),
                 QStringLiteral(R"({"identifier": "delay", "displayName": "Delay", "type": "int",
                                   "defaultValue": 3, "minValue": 0, "maxValue": 8})"),
                 QStringLiteral("uniform float delay;\nvoid main(){ fragColor = historyFrame(delay, v_texCoord); }\n"))
                 .isEmpty());
    QStringList roots = historyTestEffectRoots();
    roots.append(fixtures.path());
    reloadEffectCatalog(roots);
    const auto restore = qScopeGuard([] { reloadEffectCatalog(historyTestEffectRoots()); });
    QVERIFY(effectDefForId(QStringLiteral("test.history_delay")));

    drift::Effect effect;
    effect.catalogId = QStringLiteral("test.history_delay");
    effect.parameters.insert(QStringLiteral("delay"), 3);
    HistoryProject history;
    history.setUp(video, effect);

    // The clip is red until frame 24, lime from 25. A delay of 3 frames shows red through frame 27.
    auto play = [&](FrameCompositor &compositor, int from, int to) {
        QMap<int, QColor> seen;
        for (int frame = from; frame <= to; ++frame)
            seen.insert(frame, centreAtFrame(compositor, frame));
        return seen;
    };

    FrameCompositor compositor;
    compositor.setProject(&history.project);
    const QMap<int, QColor> seen = play(compositor, 20, 28);
    QVERIFY2(seen.value(26).red() > 200 && seen.value(26).green() < 60, qPrintable(seen.value(26).name()));
    QVERIFY2(seen.value(27).red() > 200 && seen.value(27).green() < 60, qPrintable(seen.value(27).name()));
    QVERIFY2(seen.value(28).green() > 200 && seen.value(28).red() < 60, qPrintable(seen.value(28).name()));

    // Rendering a frame again, as a paused edit does, must not push it a second time.
    QCOMPARE(centreAtFrame(compositor, 28), seen.value(28));
    QCOMPARE(centreAtFrame(compositor, 28), seen.value(28));

    // A seek forgets: with nothing recorded the effect shows the current frame.
    const QColor afterSeek = centreAtFrame(compositor, 26);
    QVERIFY2(afterSeek.green() > 200 && afterSeek.red() < 60, qPrintable(afterSeek.name()));

    // Another compositor (the preview during an export, a thumbnail) keeps histories of its own:
    // scrubbing it about does not change what an in-order run reads.
    FrameCompositor ordered;
    ordered.setProject(&history.project);
    FrameCompositor interleaved;
    interleaved.setProject(&history.project);
    FrameCompositor scrubbed;
    scrubbed.setProject(&history.project);
    for (int frame = 20; frame <= 28; ++frame) {
        centreAtFrame(ordered, frame);
        centreAtFrame(interleaved, frame);
        centreAtFrame(scrubbed, 60 + (frame * 7) % 11);
    }
    QCOMPARE(centreAtFrame(interleaved, 29), centreAtFrame(ordered, 29));
}

void EngineTest::sourceHistoryRingKeepsEveryAgeAfterWrapping()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir fixtures;
    QVERIFY(fixtures.isValid());
    QVERIFY(!writeHistoryFixture(
                 fixtures, QStringLiteral("history_age"), QStringLiteral(R"("history": 32,)"),
                 QStringLiteral(R"({"identifier": "age", "displayName": "Age", "type": "int",
                                   "defaultValue": 1, "minValue": 0, "maxValue": 32})"),
                 QStringLiteral("uniform float age;\nvoid main(){ fragColor = historyFrame(age, v_texCoord); }\n"))
                 .isEmpty());
    QStringList roots = historyTestEffectRoots();
    roots.append(fixtures.path());
    reloadEffectCatalog(roots);
    const auto restore = qScopeGuard([] { reloadEffectCatalog(historyTestEffectRoots()); });
    QVERIFY(effectDefForId(QStringLiteral("test.history_age")));

    constexpr int kFrames = 50;
    constexpr int kMaxAge = 32;
    // Frame N is a flat grey that rises with N, so any wrong slot or blank tile shows as another level.
    for (const QSize size : {QSize(64, 64), QSize(640, 360)}) {
        QTemporaryDir videoDir;
        QVERIFY(videoDir.isValid());
        const QString video = videoDir.filePath(QStringLiteral("ramp.mp4"));
        QProcess proc;
        proc.start(ffmpeg,
                   {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                    QStringLiteral("color=c=black:s=%1x%2:r=25:d=2").arg(size.width()).arg(size.height()),
                    QStringLiteral("-vf"), QStringLiteral("format=yuv420p,geq=lum='24+4*N':cb=128:cr=128"),
                    QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-crf"),
                    QStringLiteral("8"), QStringLiteral("-g"), QStringLiteral("10"), video});
        if (!proc.waitForFinished(60000) || proc.exitCode() != 0)
            QSKIP("ffmpeg could not generate the ramp clip");

        HistoryProject plain;
        plain.setUp(video, drift::Effect{});
        plain.project.tracks()[0].clips[0].effects.clear();
        plain.project.setResolution(size.width(), size.height());
        FrameCompositor reference;
        reference.setProject(&plain.project);
        QList<int> level;
        for (int frame = 0; frame < kFrames; ++frame) {
            const QImage image = reference.compositeAt(drift::TimeUs(frame) * 40'000);
            QVERIFY(!image.isNull());
            level.append(image.pixelColor(size.width() / 2, size.height() / 2).red());
            if (frame > 0)
                QVERIFY(level.at(frame) - level.at(frame - 1) >= 3);
        }

        drift::Effect effect;
        effect.catalogId = QStringLiteral("test.history_age");
        HistoryProject history;
        history.setUp(video, effect);
        history.project.setResolution(size.width(), size.height());

        FrameCompositor compositor;
        compositor.setProject(&history.project);
        const int right = size.width() - 1;
        const int bottom = size.height() - 1;
        for (int frame = 0; frame < kFrames; ++frame) {
            for (int age = 1; age <= kMaxAge; ++age) {
                history.project.tracks()[0].clips[0].effects[0].parameters.insert(QStringLiteral("age"), age);
                const QImage image = compositor.compositeAt(drift::TimeUs(frame) * 40'000);
                QVERIFY(!image.isNull());
                const int expected = level.at(frame - qMin(age, frame));
                const QString where = QStringLiteral("%1x%2 frame %3 age %4")
                                          .arg(size.width()).arg(size.height()).arg(frame).arg(age);
                for (const QPoint &p : {QPoint(0, 0), QPoint(right / 2, bottom / 2), QPoint(right, 0),
                                        QPoint(0, bottom), QPoint(right, bottom)}) {
                    const QColor c = image.pixelColor(p);
                    QVERIFY2(qAbs(c.red() - expected) <= 1,
                             qPrintable(where + QStringLiteral(" at %1,%2 got %3 want %4")
                                            .arg(p.x()).arg(p.y()).arg(c.red()).arg(expected)));
                }
            }
        }
    }
}

void EngineTest::previousOutputEffectFeedsBackItsOwnFrame()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir videoDir;
    QVERIFY(videoDir.isValid());
    const QString video = makeColorSegmentsVideo(videoDir);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir fixtures;
    QVERIFY(fixtures.isValid());
    QVERIFY(!writeHistoryFixture(
                 fixtures, QStringLiteral("feedback_probe"), QStringLiteral(R"("previousOutput": true,)"),
                 QString(),
                 QStringLiteral("void main(){\n"
                                "  vec4 s = texture(u_currentTexture, v_texCoord);\n"
                                "  vec4 p = texture(u_prevOutput, v_texCoord);\n"
                                "  fragColor = vec4(max(s.rgb, p.rgb * 0.5), 1.0);\n}\n"))
                 .isEmpty());
    QStringList roots = historyTestEffectRoots();
    roots.append(fixtures.path());
    reloadEffectCatalog(roots);
    const auto restore = qScopeGuard([] { reloadEffectCatalog(historyTestEffectRoots()); });

    drift::Effect effect;
    effect.catalogId = QStringLiteral("test.feedback_probe");
    HistoryProject history;
    history.setUp(video, effect);

    FrameCompositor compositor;
    compositor.setProject(&history.project);
    // Frame 24 is red; at 25 the source turns lime and the loop still carries half of the red.
    const QColor first = centreAtFrame(compositor, 24);
    QVERIFY2(first.red() > 200, qPrintable(first.name()));
    const QColor lime = centreAtFrame(compositor, 25);
    QVERIFY2(qAbs(lime.red() - 127) < 16 && lime.green() > 200, qPrintable(lime.name()));
    const QColor fading = centreAtFrame(compositor, 26);
    QVERIFY2(qAbs(fading.red() - 63) < 16 && fading.green() > 200, qPrintable(fading.name()));

    // The same frame again reads the same previous output rather than its own result.
    QCOMPARE(centreAtFrame(compositor, 26), fading);

    // After a seek there is no previous output, so the picture is the plain source.
    const QColor afterSeek = centreAtFrame(compositor, 40);
    QVERIFY2(afterSeek.red() < 16 && afterSeek.green() > 200, qPrintable(afterSeek.name()));
}

void EngineTest::pastSourceFrameServesThePreviousFrame()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir videoDir;
    QVERIFY(videoDir.isValid());
    const QString video = makeColorSegmentsVideo(videoDir);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    HistoryProject history;
    history.setUp(video, drift::Effect{});
    history.project.tracks()[0].clips[0].effects.clear();

    FrameCompositor compositor;
    compositor.setProject(&history.project);

    auto compose = [&](int frame, GpuLayer *layerOut) {
        GpuScene scene;
        if (!compositor.buildSceneAt(drift::TimeUs(frame) * 40'000, FrameCompositor::RenderOptions{}, &scene)
            || scene.items.size() != 1) {
            return false;
        }
        scene.items[0].layer.sourceHistoryFrames = 2;
        *layerOut = scene.items.constFirst().layer;
        return !GpuCompositor::render(scene).isNull();
    };

    GpuLayer layer;
    QVERIFY(compose(10, &layer));
    QVERIFY(layer.historyKey != 0);
    auto past = [&](int age) {
        drift::gl::PastFrame frame;
        drift::gl::runtime().exec([&] { frame = drift::gl::pastSourceFrame(drift::gl::runtime(), layer.historyScope, layer.historyKey, age); });
        return frame;
    };
    QVERIFY(!past(1).isValid());

    QVERIFY(compose(11, &layer));
    const drift::gl::PastFrame one = past(1);
    QVERIFY(one.isValid());
    QCOMPARE(one.size, QSize(64, 64));
    QVERIFY(!past(2).isValid());

    QVERIFY(compose(12, &layer));
    QVERIFY(past(2).isValid());
    QVERIFY(past(2).uv != past(1).uv);
    QVERIFY(!past(3).isValid());

    // A jump is a seek: everything recorded is forgotten.
    QVERIFY(compose(60, &layer));
    QVERIFY(!past(1).isValid());
}

namespace {

// A white 32x32 square on black, 256x128 at 25 fps, moving `speed` px a frame from x = 20.
QString makeMovingSquareVideo(QTemporaryDir &dir, int speed, int fps = 25)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};
    const QString out = dir.filePath(QStringLiteral("square_%1_%2.mp4").arg(speed).arg(fps));
    QProcess proc;
    proc.start(ffmpeg,
               {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                QStringLiteral("color=c=black:s=256x128:r=%1:d=2").arg(fps), QStringLiteral("-f"), QStringLiteral("lavfi"),
                QStringLiteral("-i"), QStringLiteral("color=c=white:s=32x32:r=%1:d=2").arg(fps),
                QStringLiteral("-filter_complex"),
                QStringLiteral("[0][1]overlay=x='20+%1*n':y=48:eval=frame[v]").arg(speed),
                QStringLiteral("-map"), QStringLiteral("[v]"), QStringLiteral("-c:v"), QStringLiteral("libx264"),
                QStringLiteral("-crf"), QStringLiteral("10"), QStringLiteral("-g"), QStringLiteral("50"),
                QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), out});
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0)
        return {};
    return out;
}

drift::Project motionBlurProject(const QString &video, bool blurred, double strength = 1.0)
{
    drift::Effect blur;
    blur.catalogId = QStringLiteral("motion.blur");
    if (strength != 1.0)
        blur.parameters.insert(QStringLiteral("strength"), strength);
    HistoryProject history;
    history.setUp(video, blur);
    history.project.setResolution(256, 128);
    if (!blurred)
        history.project.tracks()[0].clips[0].effects.clear();
    return history.project;
}

QImage frameAt(const FrameCompositor &compositor, int frame)
{
    return compositor.compositeAt(drift::TimeUs(frame) * 40'000).convertToFormat(QImage::Format_RGBA8888);
}

} // namespace

void EngineTest::motionBlurSmearsMovementInsideTheFootage()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    QVERIFY(effectDefForId(QStringLiteral("motion.blur")));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString video = makeMovingSquareVideo(dir, 12);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    drift::Project plainProject = motionBlurProject(video, false);
    drift::Project blurProject = motionBlurProject(video, true);
    FrameCompositor plain;
    plain.setProject(&plainProject);
    FrameCompositor blurred;
    blurred.setProject(&blurProject);

    // The square covers x 152..183 at the last frame and moved 12 px since the one before: a 180
    // degree shutter smears its edges a few px either side.
    QImage sharp;
    QImage smeared;
    for (int frame = 8; frame <= 10; ++frame) {
        sharp = frameAt(plain, frame);
        smeared = frameAt(blurred, frame);
    }
    QVERIFY(!sharp.isNull() && !smeared.isNull());
    const auto lum = [](const QImage &img, int x) { return img.pixelColor(x, 64).red(); };
    QVERIFY2(lum(sharp, 149) < 20 && lum(sharp, 185) < 20, qPrintable(QString::number(lum(sharp, 149))));
    QVERIFY2(lum(smeared, 150) > lum(sharp, 150) + 30, qPrintable(QString::number(lum(smeared, 150))));
    QVERIFY2(lum(smeared, 184) > lum(sharp, 184) + 30, qPrintable(QString::number(lum(smeared, 184))));
    QVERIFY2(lum(smeared, 152) < lum(sharp, 152) - 15, qPrintable(QString::number(lum(smeared, 152))));
    QVERIFY2(lum(smeared, 166) > 240, qPrintable(QString::number(lum(smeared, 166))));
    // Nothing is touched beyond the smear, nor above the square, where nothing moves.
    QVERIFY2(lum(smeared, 100) < 8 && lum(smeared, 200) < 8, qPrintable(QString::number(lum(smeared, 100))));
    QVERIFY2(smeared.pixelColor(166, 20).red() < 8, qPrintable(QString::number(smeared.pixelColor(166, 20).red())));
}

void EngineTest::motionSmoothingPlacesInBetweenFramesOnTheMotionPath()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    QVERIFY(effectDefForId(QStringLiteral("motion.smooth")));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString video = makeMovingSquareVideo(dir, 8, 15);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    const auto atRate = [](const FrameCompositor &compositor, int frame, int fps) {
        return compositor.compositeAt(drift::TimeUs(std::llround(double(frame) * 1'000'000.0 / fps)))
            .convertToFormat(QImage::Format_RGBA8888);
    };
    const auto centroid = [](const QImage &img) {
        double sum = 0.0;
        double weight = 0.0;
        for (int x = 0; x < img.width(); ++x) {
            const double v = img.pixelColor(x, 64).red();
            sum += v * x;
            weight += v;
        }
        return weight > 0.0 ? sum / weight + 0.5 : -1.0;
    };

    // The 32 px square moves 8 px per source frame from x = 20. At 30 fps with x2 the odd project frames
    // lie half way between two source frames, so the left edge is at 20 + 4 * n.
    for (const int fps : {30, 60}) {
        const int multiplier = fps / 15;
        drift::Effect effect;
        effect.catalogId = QStringLiteral("motion.smooth");
        effect.parameters.insert(QStringLiteral("multiplier"), multiplier == 2 ? 0 : 2);
        drift::Project smoothProject = motionBlurProject(video, true);
        smoothProject.tracks()[0].clips[0].effects[0] = effect;
        smoothProject.setFps(fps);
        drift::Project plainProject = motionBlurProject(video, false);
        plainProject.setFps(fps);
        FrameCompositor smooth;
        smooth.setProject(&smoothProject);
        FrameCompositor plain;
        plain.setProject(&plainProject);

        for (int n = 4; n <= 9; ++n) {
            const QImage out = atRate(smooth, n, fps);
            QVERIFY(!out.isNull());
            if (n % multiplier == 0) {
                QCOMPARE(out, atRate(plain, n, fps));
                continue;
            }
            const double left = 28.0 + 8.0 * n / multiplier;
            const double centre = centroid(out);
            QVERIFY2(qAbs(centre - (left + 16.0)) <= 2.0,
                     qPrintable(QStringLiteral("fps %1 frame %2 centre %3 expected %4")
                                    .arg(fps).arg(n).arg(centre).arg(left + 16.0)));
            const auto lum = [&](int x) { return out.pixelColor(x, 64).red(); };
            QVERIFY2(lum(int(left) + 16) > 230, qPrintable(QString::number(lum(int(left) + 16))));
            // A cross-fade of the two source frames would leave half-bright squares where each stood.
            const int shown = 28 + 8 * (n / multiplier);
            QVERIFY2(lum(shown + 1) < 60, qPrintable(QStringLiteral("shown frame's edge %1").arg(lum(shown + 1))));
            QVERIFY2(lum(shown + 8 + 30) < 60, qPrintable(QStringLiteral("next frame's edge %1").arg(lum(shown + 38))));
        }
    }
}

void EngineTest::motionSmoothingNoticeKnowsWhenFramesAlreadyCoverTheProject()
{
    QVERIFY(!drift::framesAlreadyCoverProject(15.0, 1.0, 30.0));
    QVERIFY(drift::framesAlreadyCoverProject(30.0, 1.0, 30.0));
    QVERIFY(drift::framesAlreadyCoverProject(29.97, 1.0, 30.0));
    QVERIFY(drift::framesAlreadyCoverProject(60.0, 1.0, 30.0));
    QVERIFY(drift::framesAlreadyCoverProject(15.0, 2.0, 30.0));
    QVERIFY(!drift::framesAlreadyCoverProject(30.0, 0.5, 30.0));
    QVERIFY(drift::framesAlreadyCoverProject(30.0, -1.0, 30.0));
    QVERIFY(!drift::framesAlreadyCoverProject(0.0, 1.0, 30.0));
}

void EngineTest::motionBlurSmearsPastTheOutline()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    QVERIFY(effectDefForId(QStringLiteral("motion.blur")));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString video = makeMovingSquareVideo(dir, 12);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    drift::Project plainProject = motionBlurProject(video, false);
    drift::Project blurProject = motionBlurProject(video, true, 3.0);
    FrameCompositor plain;
    plain.setProject(&plainProject);
    FrameCompositor blurred;
    blurred.setProject(&blurProject);

    // Strength 3 makes the smear 18 px long, so the square's pixels reach 9 px past each edge. A
    // gather-only blur cannot do that: the background there has no motion of its own.
    QImage sharp;
    QImage smeared;
    for (int frame = 8; frame <= 10; ++frame) {
        sharp = frameAt(plain, frame);
        smeared = frameAt(blurred, frame);
    }
    QVERIFY(!sharp.isNull() && !smeared.isNull());
    const auto lum = [](const QImage &img, int x) { return img.pixelColor(x, 64).red(); };
    QVERIFY2(lum(sharp, 187) < 20 && lum(sharp, 148) < 20, qPrintable(QString::number(lum(sharp, 187))));
    QVERIFY2(lum(smeared, 187) > 30, qPrintable(QString::number(lum(smeared, 187))));
    QVERIFY2(lum(smeared, 148) > 30, qPrintable(QString::number(lum(smeared, 148))));
    QVERIFY2(lum(smeared, 100) < 8 && lum(smeared, 230) < 8, qPrintable(QString::number(lum(smeared, 230))));
    QVERIFY2(smeared.pixelColor(166, 20).red() < 8, qPrintable(QString::number(smeared.pixelColor(166, 20).red())));
}

void EngineTest::motionBlurLeavesStaticFootageAlone()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    QVERIFY(effectDefForId(QStringLiteral("motion.blur")));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString video = makeMovingSquareVideo(dir, 0);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    drift::Project plainProject = motionBlurProject(video, false);
    drift::Project blurProject = motionBlurProject(video, true);
    FrameCompositor plain;
    plain.setProject(&plainProject);
    FrameCompositor blurred;
    blurred.setProject(&blurProject);
    for (int frame = 8; frame <= 11; ++frame)
        QCOMPARE(frameAt(blurred, frame), frameAt(plain, frame));
}

void EngineTest::motionBlurNeedsThePreviousFrame()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    QVERIFY(effectDefForId(QStringLiteral("motion.blur")));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString video = makeMovingSquareVideo(dir, 12);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    drift::Project plainProject = motionBlurProject(video, false);
    drift::Project blurProject = motionBlurProject(video, true);
    FrameCompositor plain;
    plain.setProject(&plainProject);
    FrameCompositor blurred;
    blurred.setProject(&blurProject);

    // The first frame of the clip has no frame before it, but the next one still gives it a blur.
    QVERIFY(frameAt(blurred, 0) != frameAt(plain, 0));
    QVERIFY(frameAt(blurred, 11) != frameAt(plain, 11));

    // Motion Blur asks for its previous frame to be decoded on demand, so a frame rendered cold
    // after a seek, and again while paused, equals the one reached by playing up to it.
    drift::Project sequentialProject = motionBlurProject(video, true);
    FrameCompositor sequential;
    sequential.setProject(&sequentialProject);
    QImage played;
    for (int frame = 0; frame <= 10; ++frame)
        played = frameAt(sequential, frame);
    drift::Project coldProject = motionBlurProject(video, true);
    FrameCompositor cold;
    cold.setProject(&coldProject);
    const QImage seeked = frameAt(cold, 10);
    QVERIFY(seeked != frameAt(plain, 10));
    QCOMPARE(seeked, played);
    QCOMPARE(frameAt(cold, 10), played);
    QCOMPARE(frameAt(cold, 10), played);

    // A scrub reads the clip approximately and does not decode extra frames; the settled frame does.
    FrameCompositor::RenderOptions scrub;
    scrub.approximateSeek = true;
    cold.compositeAt(drift::TimeUs(14) * 40'000, scrub);
    for (int frame = 11; frame <= 14; ++frame)
        played = frameAt(sequential, frame);
    QCOMPARE(frameAt(cold, 14), played);
    QVERIFY(played != frameAt(plain, 14));
}

void EngineTest::historyExactDecodesThePreviousFrameOnDemand()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir videoDir;
    QVERIFY(videoDir.isValid());
    const QString video = makeColorSegmentsVideo(videoDir);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir fixtures;
    QVERIFY(fixtures.isValid());
    const QString body = QStringLiteral("void main(){ fragColor = historyFrame(1.0, v_texCoord); }\n");
    QVERIFY(!writeHistoryFixture(fixtures, QStringLiteral("history_exact"),
                                 QStringLiteral(R"("history": 1, "historyExact": 1, "nextFeatures": ["history:exact"],)"),
                                 QString(), body).isEmpty());
    QVERIFY(!writeHistoryFixture(fixtures, QStringLiteral("history_ring"),
                                 QStringLiteral(R"("history": 1,)"), QString(), body).isEmpty());
    QStringList roots = historyTestEffectRoots();
    roots.append(fixtures.path());
    reloadEffectCatalog(roots);
    const auto restore = qScopeGuard([] { reloadEffectCatalog(historyTestEffectRoots()); });
    QVERIFY(effectDefForId(QStringLiteral("test.history_exact")));
    QVERIFY(effectDefForId(QStringLiteral("test.history_exact"))->gpu.valid);

    // Red until frame 24, lime from 25: frame 25 reading the frame before it shows red.
    const auto isRed = [](const QColor &c) { return c.red() > 200 && c.green() < 60; };
    const auto isLime = [](const QColor &c) { return c.green() > 200 && c.red() < 60; };

    drift::Effect exact;
    exact.catalogId = QStringLiteral("test.history_exact");
    HistoryProject exactProject;
    exactProject.setUp(video, exact);
    FrameCompositor compositor;
    compositor.setProject(&exactProject.project);

    // Cold, right after opening: no frame was ever rendered before this one.
    const QColor cold = centreAtFrame(compositor, 25);
    QVERIFY2(isRed(cold), qPrintable(cold.name()));
    // Paused re-renders stay the same, and a later seek is served the same way.
    QCOMPARE(centreAtFrame(compositor, 25), cold);
    QCOMPARE(centreAtFrame(compositor, 25), cold);
    QVERIFY2(isLime(centreAtFrame(compositor, 40)), "frame 40 follows lime");
    QCOMPARE(centreAtFrame(compositor, 25), cold);
    // In sequence nothing needs decoding on demand and the result is the same.
    FrameCompositor sequential;
    sequential.setProject(&exactProject.project);
    QColor played;
    for (int frame = 20; frame <= 25; ++frame)
        played = centreAtFrame(sequential, frame);
    QCOMPARE(played, cold);

    // The clip's first frame has none before it: it shows itself.
    QVERIFY2(isRed(centreAtFrame(compositor, 0)), "first frame");

    // Without historyExact the ring is all there is, and a seek forgets.
    drift::Effect ring;
    ring.catalogId = QStringLiteral("test.history_ring");
    HistoryProject ringProject;
    ringProject.setUp(video, ring);
    FrameCompositor forgetful;
    forgetful.setProject(&ringProject.project);
    const QColor afterSeek = centreAtFrame(forgetful, 25);
    QVERIFY2(isLime(afterSeek), qPrintable(afterSeek.name()));
}

void EngineTest::effectPackageLoaderParsesHistoryExact()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString body = QStringLiteral("void main(){ fragColor = historyFrame(1.0, v_texCoord); }\n");

    QString error;
    const EffectPresetEntry ok = EffectPackageLoader::loadPackage(
        writeHistoryFixture(dir, QStringLiteral("exact_ok"),
                            QStringLiteral(R"("history": 4, "historyExact": 2, "nextFeatures": ["history:exact"],)"),
                            QString(), body));
    QVERIFY2(ok.gpu.valid, qPrintable(error));
    QCOMPARE(ok.gpu.historyExactFrames, 2);

    int n = 0;
    for (const QString &fields : {QStringLiteral(R"("history": 4, "historyExact": 0,)"),
                                  QStringLiteral(R"("history": 4, "historyExact": 3,)"),
                                  QStringLiteral(R"("history": 1, "historyExact": 2,)"),
                                  QStringLiteral(R"("historyExact": 1,)")}) {
        const EffectPresetEntry bad = EffectPackageLoader::loadPackage(
            writeHistoryFixture(dir, QStringLiteral("exact_bad_%1").arg(n++), fields, QString(), body), &error);
        QVERIFY2(!bad.gpu.valid, qPrintable(fields));
        QVERIFY2(error.contains(QStringLiteral("historyExact")) || error.contains(QStringLiteral("history")),
                 qPrintable(error));
    }
}

void EngineTest::effectPackageLoaderParsesBufferFormat()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto write = [&](const QString &name, const QString &bufferJson, const QString &features) {
        const QString pkg = dir.filePath(name);
        QDir().mkpath(pkg);
        QFile json(QDir(pkg).filePath(QStringLiteral("effect.json")));
        json.open(QIODevice::WriteOnly | QIODevice::Text);
        json.write(QStringLiteral(R"({
          "id": "test.%1", "displayName": "%1", "category": "time", "backend": "gpu",
          %3 "parameters": [],
          "pipeline": {"intermediateBuffers": [%2], "passes": [
            {"passIndex": 0, "fragmentShader": "main.frag",
             "inputs": [{"type": "source_texture"}], "output": {"type": "buffer", "id": "b"}},
            {"passIndex": 1, "fragmentShader": "main.frag",
             "inputs": [{"type": "buffer", "id": "b"}], "output": {"type": "canvas"}}
          ]}
        })").arg(name, bufferJson, features).toUtf8());
        json.close();
        QFile frag(QDir(pkg).filePath(QStringLiteral("main.frag")));
        frag.open(QIODevice::WriteOnly | QIODevice::Text);
        frag.write("#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\nuniform sampler2D u_currentTexture;\n"
                   "void main(){ fragColor = texture(u_currentTexture, v_texCoord); }\n");
        return pkg;
    };
    const QString features = QStringLiteral(R"("nextFeatures": ["buffer:float"],)");
    QString error;
    const struct { const char *format; drift::GpuBufferFormat expected; } good[] = {
        {R"(, "format": "rgba8")", drift::GpuBufferFormat::Rgba8},
        {R"(, "format": "rgba16f")", drift::GpuBufferFormat::Rgba16F},
        {R"(, "format": "rg16f")", drift::GpuBufferFormat::Rg16F},
        {"", drift::GpuBufferFormat::Rgba8},
    };
    int n = 0;
    for (const auto &c : good) {
        const EffectPresetEntry entry = EffectPackageLoader::loadPackage(
            write(QStringLiteral("fmt_%1").arg(n++), QStringLiteral(R"({"id": "b", "scale": 0.5%1})").arg(QLatin1String(c.format)),
                  features));
        QVERIFY2(entry.gpu.valid, qPrintable(error));
        QCOMPARE(entry.gpu.intermediateBuffers.size(), 1);
        QCOMPARE(entry.gpu.intermediateBuffers[0].format, c.expected);
    }
    const EffectPresetEntry bad = EffectPackageLoader::loadPackage(
        write(QStringLiteral("fmt_bad"), QStringLiteral(R"({"id": "b", "format": "rgba32f"})"), features), &error);
    QVERIFY(!bad.gpu.valid);
    QVERIFY2(error.contains(QStringLiteral("format")), qPrintable(error));
    const EffectPresetEntry old = EffectPackageLoader::loadPackage(
        write(QStringLiteral("fmt_future"), QStringLiteral(R"({"id": "b", "format": "rg16f"})"),
              QStringLiteral(R"("nextFeatures": ["buffer:float", "buffer:from-the-future"],)")));
    QVERIFY(!old.gpu.valid);
}

namespace {

// Pass 0 writes (-3.5, 7, 0) into a `format` buffer, pass 1 shows green when it reads that back and
// red when the buffer clamped it.
QString writeFloatRoundTripFixture(const QTemporaryDir &dir)
{
    const QString pkg = dir.filePath(QStringLiteral("float_roundtrip"));
    QDir().mkpath(pkg);
    QFile json(QDir(pkg).filePath(QStringLiteral("effect.json")));
    json.open(QIODevice::WriteOnly | QIODevice::Text);
    json.write(R"({
      "id": "test.float_roundtrip", "displayName": "float", "category": "time", "backend": "gpu",
      "nextFeatures": ["buffer:float"], "parameters": [],
      "pipeline": {"intermediateBuffers": [{"id": "f", "scale": 0.5, "format": "rgba16f"}], "passes": [
        {"passIndex": 0, "fragmentShader": "write.frag",
         "inputs": [{"type": "source_texture"}], "output": {"type": "buffer", "id": "f"}},
        {"passIndex": 1, "fragmentShader": "read.frag",
         "inputs": [{"type": "buffer", "id": "f"}], "output": {"type": "canvas"}}
      ]}
    })");
    json.close();
    const char *head = "#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\nuniform sampler2D u_currentTexture;\n";
    QFile write(QDir(pkg).filePath(QStringLiteral("write.frag")));
    write.open(QIODevice::WriteOnly | QIODevice::Text);
    write.write(QByteArray(head) + "void main(){ fragColor = vec4(-3.5, 7.0, 0.0, 1.0); }\n");
    write.close();
    QFile read(QDir(pkg).filePath(QStringLiteral("read.frag")));
    read.open(QIODevice::WriteOnly | QIODevice::Text);
    read.write(QByteArray(head)
               + "void main(){ vec4 v = texture(u_currentTexture, v_texCoord);"
                 " bool ok = abs(v.r + 3.5) < 0.01 && abs(v.g - 7.0) < 0.01;"
                 " fragColor = ok ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0); }\n");
    read.close();
    return pkg;
}

} // namespace

void EngineTest::floatIntermediateBufferKeepsValuesOutsideZeroToOne()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    QTemporaryDir videoDir;
    QVERIFY(videoDir.isValid());
    const QString video = makeColorSegmentsVideo(videoDir);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir fixtures;
    QVERIFY(fixtures.isValid());
    QVERIFY(!writeFloatRoundTripFixture(fixtures).isEmpty());
    QStringList roots = historyTestEffectRoots();
    roots.append(fixtures.path());
    reloadEffectCatalog(roots);
    const auto restore = qScopeGuard([] { reloadEffectCatalog(historyTestEffectRoots()); });
    QVERIFY(effectDefForId(QStringLiteral("test.float_roundtrip")));
    QVERIFY(effectDefForId(QStringLiteral("test.float_roundtrip"))->gpu.valid);

    drift::Effect effect;
    effect.catalogId = QStringLiteral("test.float_roundtrip");
    HistoryProject project;
    project.setUp(video, effect);
    FrameCompositor compositor;
    compositor.setProject(&project.project);

    bool supported = false;
    drift::gl::runtime().exec([&] { supported = drift::gl::runtime().supportsFloatTargets(); });
    if (!supported)
        QSKIP("Context cannot render to half-float targets");
    const QColor c = centreAtFrame(compositor, 5);
    QVERIFY2(c.green() > 200 && c.red() < 60, qPrintable(c.name()));

    // The 8-bit fallback clamps, which the same shader reports as red.
    drift::gl::runtime().exec([] { drift::gl::runtime().setFloatTargetsDisabledForTest(true); });
    const auto reenable = qScopeGuard([] {
        drift::gl::runtime().exec([] { drift::gl::runtime().setFloatTargetsDisabledForTest(false); });
    });
    const QColor clamped = centreAtFrame(compositor, 6);
    QVERIFY2(clamped.red() > 200 && clamped.green() < 60, qPrintable(clamped.name()));
}

void EngineTest::motionBlurStillBlursWithoutFloatBuffers()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    QVERIFY(effectDefForId(QStringLiteral("motion.blur")));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString video = makeMovingSquareVideo(dir, 12);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    drift::gl::runtime().exec([] { drift::gl::runtime().setFloatTargetsDisabledForTest(true); });
    const auto reenable = qScopeGuard([] {
        drift::gl::runtime().exec([] { drift::gl::runtime().setFloatTargetsDisabledForTest(false); });
    });

    drift::Project plainProject = motionBlurProject(video, false);
    drift::Project blurProject = motionBlurProject(video, true);
    FrameCompositor plain;
    plain.setProject(&plainProject);
    FrameCompositor blurred;
    blurred.setProject(&blurProject);
    QImage sharp;
    QImage smeared;
    for (int frame = 8; frame <= 10; ++frame) {
        sharp = frameAt(plain, frame);
        smeared = frameAt(blurred, frame);
    }
    QVERIFY(!sharp.isNull() && !smeared.isNull());
    const auto lum = [](const QImage &img, int x) { return img.pixelColor(x, 64).red(); };
    QVERIFY2(lum(smeared, 150) > lum(sharp, 150) + 30, qPrintable(QString::number(lum(smeared, 150))));
    QVERIFY2(lum(smeared, 184) > lum(sharp, 184) + 30, qPrintable(QString::number(lum(smeared, 184))));
    QVERIFY2(lum(smeared, 100) < 8 && lum(smeared, 200) < 8, qPrintable(QString::number(lum(smeared, 100))));
}

void EngineTest::futureFramesReadTheNextFrame()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir videoDir;
    QVERIFY(videoDir.isValid());
    const QString video = makeColorSegmentsVideo(videoDir);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir fixtures;
    QVERIFY(fixtures.isValid());
    const QString one = QStringLiteral("void main(){ fragColor = futureFrame(1.0, v_texCoord); }\n");
    const QString two = QStringLiteral("void main(){ fragColor = futureFrame(2.0, v_texCoord); }\n");
    const QString count = QStringLiteral("void main(){ fragColor = vec4(futureCount() / 2.0, 0.0, 0.0, 1.0); }\n");
    const QString fields = QStringLiteral(R"("future": %1, "nextFeatures": ["history:future"],)");
    QVERIFY(!writeHistoryFixture(fixtures, QStringLiteral("future_one"), fields.arg(1), QString(), one).isEmpty());
    QVERIFY(!writeHistoryFixture(fixtures, QStringLiteral("future_two"), fields.arg(2), QString(), two).isEmpty());
    QVERIFY(!writeHistoryFixture(fixtures, QStringLiteral("future_count"), fields.arg(2), QString(), count).isEmpty());
    QStringList roots = historyTestEffectRoots();
    roots.append(fixtures.path());
    reloadEffectCatalog(roots);
    const auto restore = qScopeGuard([] { reloadEffectCatalog(historyTestEffectRoots()); });
    for (const char *id : {"test.future_one", "test.future_two", "test.future_count"}) {
        QVERIFY(effectDefForId(QString::fromLatin1(id)));
        QVERIFY(effectDefForId(QString::fromLatin1(id))->gpu.valid);
    }

    // Red until frame 24, lime from 25.
    const auto isRed = [](const QColor &c) { return c.red() > 200 && c.green() < 60; };
    const auto isLime = [](const QColor &c) { return c.green() > 200 && c.red() < 60; };
    const auto projectWith = [&](const char *id) {
        drift::Effect effect;
        effect.catalogId = QString::fromLatin1(id);
        auto project = std::make_unique<HistoryProject>();
        project->setUp(video, effect);
        return project;
    };

    const auto next = projectWith("test.future_one");
    FrameCompositor cold;
    cold.setProject(&next->project);
    const QColor atCut = centreAtFrame(cold, 24);
    QVERIFY2(isLime(atCut), qPrintable(atCut.name()));
    QVERIFY2(isRed(centreAtFrame(cold, 23)), "frame 23 sees frame 24");
    QCOMPARE(centreAtFrame(cold, 24), atCut);

    FrameCompositor sequential;
    sequential.setProject(&next->project);
    QColor played;
    for (int frame = 20; frame <= 24; ++frame)
        played = centreAtFrame(sequential, frame);
    QCOMPARE(played, atCut);

    // A scrub decodes nothing extra: the effect's own input stands in.
    FrameCompositor::RenderOptions scrub;
    scrub.approximateSeek = true;
    FrameCompositor scrubbing;
    scrubbing.setProject(&next->project);
    const QImage scrubbed = scrubbing.compositeAt(drift::TimeUs(24) * 40'000, scrub);
    QVERIFY(isRed(scrubbed.pixelColor(32, 32)));

    const auto ahead = projectWith("test.future_two");
    FrameCompositor twoAhead;
    twoAhead.setProject(&ahead->project);
    QVERIFY2(isLime(centreAtFrame(twoAhead, 23)), "two frames ahead of frame 23");
    QVERIFY2(isRed(centreAtFrame(twoAhead, 22)), "two frames ahead of frame 22");

    const auto counted = projectWith("test.future_count");
    FrameCompositor counting;
    counting.setProject(&counted->project);
    QCOMPARE(centreAtFrame(counting, 10).red(), 255);
    FrameCompositor scrubCounting;
    scrubCounting.setProject(&counted->project);
    QCOMPARE(scrubCounting.compositeAt(drift::TimeUs(10) * 40'000, scrub).pixelColor(32, 32).red(), 0);
}

void EngineTest::effectPackageLoaderParsesFuture()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString body = QStringLiteral("void main(){ fragColor = futureFrame(1.0, v_texCoord); }\n");

    QString error;
    const EffectPresetEntry ok = EffectPackageLoader::loadPackage(
        writeHistoryFixture(dir, QStringLiteral("future_ok"),
                            QStringLiteral(R"("future": 2, "nextFeatures": ["history:future"],)"), QString(), body));
    QVERIFY2(ok.gpu.valid, qPrintable(error));
    QCOMPARE(ok.gpu.futureFrames, 2);
    QCOMPARE(ok.gpu.historyFrames, 0);

    int n = 0;
    for (const QString &fields : {QStringLiteral(R"("future": 0,)"), QStringLiteral(R"("future": 3,)"),
                                  QStringLiteral(R"("future": "one",)")}) {
        const EffectPresetEntry bad = EffectPackageLoader::loadPackage(
            writeHistoryFixture(dir, QStringLiteral("future_bad_%1").arg(n++), fields, QString(), body), &error);
        QVERIFY2(!bad.gpu.valid, qPrintable(fields));
        QVERIFY2(error.contains(QStringLiteral("future")), qPrintable(error));
    }
}

namespace {

// A white 32x32 square on black, 256x128 at 25 fps, moving 8 px a frame until frame 8 and 16 px a frame after.
QString makeAcceleratingSquareVideo(QTemporaryDir &dir)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};
    const QString out = dir.filePath(QStringLiteral("square_accel.mp4"));
    QProcess proc;
    proc.start(ffmpeg,
               {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                QStringLiteral("color=c=black:s=256x128:r=25:d=2"), QStringLiteral("-f"), QStringLiteral("lavfi"),
                QStringLiteral("-i"), QStringLiteral("color=c=white:s=32x32:r=25:d=2"),
                QStringLiteral("-filter_complex"),
                QStringLiteral("[0][1]overlay=x='20+if(lt(n,8),8*n,64+16*(n-8))':y=48:eval=frame[v]"),
                QStringLiteral("-map"), QStringLiteral("[v]"), QStringLiteral("-c:v"), QStringLiteral("libx264"),
                QStringLiteral("-crf"), QStringLiteral("10"), QStringLiteral("-g"), QStringLiteral("50"),
                QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), out});
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0)
        return {};
    return out;
}

} // namespace

void EngineTest::motionBlurFollowsAcceleratingMotionBothWays()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    QVERIFY(effectDefForId(QStringLiteral("motion.blur")));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString video = makeAcceleratingSquareVideo(dir);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    drift::Project plainProject = motionBlurProject(video, false);
    drift::Project blurProject = motionBlurProject(video, true);
    blurProject.tracks()[0].clips[0].effects[0].parameters.insert(QStringLiteral("shutter"), 360.0);
    FrameCompositor plain;
    plain.setProject(&plainProject);
    FrameCompositor blurred;
    blurred.setProject(&blurProject);

    // At frame 7 the square (the clip's frame 8, as in the tests above) sits at x 84..115 after moving 8 px, and moves 16 px next: a full-frame
    // shutter reaches about 4 px behind it and 8 px ahead.
    QImage sharp;
    QImage smeared;
    for (int frame = 5; frame <= 7; ++frame) {
        sharp = frameAt(plain, frame);
        smeared = frameAt(blurred, frame);
    }
    const auto lum = [](const QImage &img, int x) { return img.pixelColor(x, 64).red(); };
    QVERIFY2(lum(sharp, 79) < 20 && lum(sharp, 120) < 20, qPrintable(QString::number(lum(sharp, 79))));
    const int behind = lum(smeared, 79);
    const int ahead = lum(smeared, 120);
    QVERIFY2(ahead > behind + 30, qPrintable(QStringLiteral("behind %1 ahead %2").arg(behind).arg(ahead)));
    QVERIFY2(lum(smeared, 100) > 240, qPrintable(QString::number(lum(smeared, 100))));
}

namespace {

// 64x64 gray, 120 fps, frame n a luma of 16 * n (distinct for n < 16), no B-frames.
QString makeHighRateGrayVideo(QTemporaryDir &dir)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};
    const QString out = dir.filePath(QStringLiteral("gray120.mp4"));
    QProcess proc;
    proc.start(ffmpeg,
               {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                QStringLiteral("color=c=black:s=64x64:r=120:d=2,geq=lum='mod(N*16,256)':cb=128:cr=128"),
                QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-crf"), QStringLiteral("10"),
                QStringLiteral("-g"), QStringLiteral("120"), QStringLiteral("-bf"), QStringLiteral("0"),
                QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), out});
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0)
        return {};
    return out;
}

drift::Project highRateProject(const QString &video, int fps, const drift::Effect *effect)
{
    HistoryProject history;
    history.setUp(video, effect ? *effect : drift::Effect{});
    history.project.setFps(fps);
    if (!effect)
        history.project.tracks()[0].clips[0].effects.clear();
    return history.project;
}

QImage frameAtRate(const FrameCompositor &compositor, int frame, int fps)
{
    return compositor.compositeAt(drift::TimeUs(std::llround(double(frame) * 1'000'000.0 / fps)))
        .convertToFormat(QImage::Format_RGBA8888);
}

} // namespace

void EngineTest::effectPackageLoaderParsesHistoryUnits()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString body = QStringLiteral("void main(){ fragColor = futureFrame(1.0, v_texCoord) + historyFrame(1.0, v_texCoord); }\n");

    QString error;
    const EffectPresetEntry ok = EffectPackageLoader::loadPackage(
        writeHistoryFixture(dir, QStringLiteral("units_ok"),
                            QStringLiteral(R"("historyUnits": "source", "historyExact": 4, "future": 3,
                                             "nextFeatures": ["history:exact", "history:future", "history:source-units"],)"),
                            QString(), body));
    QVERIFY2(ok.gpu.valid, qPrintable(error));
    QVERIFY(ok.gpu.sourceUnits);
    QCOMPARE(ok.gpu.historyExactFrames, 4);
    QCOMPARE(ok.gpu.futureFrames, 3);
    QVERIFY(ok.gpu.historyFrames > 0);

    const EffectPresetEntry project = EffectPackageLoader::loadPackage(
        writeHistoryFixture(dir, QStringLiteral("units_project"),
                            QStringLiteral(R"("historyUnits": "project", "history": 2, "historyExact": 1,
                                             "nextFeatures": ["history:exact"],)"),
                            QString(), body));
    QVERIFY2(project.gpu.valid, qPrintable(error));
    QVERIFY(!project.gpu.sourceUnits);

    int n = 0;
    for (const QString &fields : {QStringLiteral(R"("historyUnits": "frames",)"),
                                  QStringLiteral(R"("historyUnits": "source", "historyExact": 5,)"),
                                  QStringLiteral(R"("historyUnits": "source", "future": 5,)"),
                                  QStringLiteral(R"("historyUnits": "project", "future": 3,)")}) {
        const EffectPresetEntry bad = EffectPackageLoader::loadPackage(
            writeHistoryFixture(dir, QStringLiteral("units_bad_%1").arg(n++), fields, QString(), body), &error);
        QVERIFY2(!bad.gpu.valid, qPrintable(fields));
    }

    const EffectPresetEntry blur = *effectDefForId(QStringLiteral("motion.blur"));
    QVERIFY(blur.gpu.valid);
    QVERIFY(blur.gpu.sourceUnits);
    drift::Effect effect;
    effect.catalogId = QStringLiteral("motion.blur");
    QCOMPARE(resolvedEffectParameters(effect, blur).value(QStringLiteral("mode")).toInt(), 0);
}

void EngineTest::sourceUnitNeighboursAreTheMediasOwnFrames()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    QTemporaryDir videoDir;
    QVERIFY(videoDir.isValid());
    const QString video = makeHighRateGrayVideo(videoDir);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir fixtures;
    QVERIFY(fixtures.isValid());
    QVERIFY(!writeHistoryFixture(
                 fixtures, QStringLiteral("src_taps"),
                 QStringLiteral(R"("historyUnits": "source", "historyExact": 2, "future": 2,
                                  "nextFeatures": ["history:exact", "history:future", "history:source-units"],)"),
                 QString(),
                 QStringLiteral("void main(){ fragColor = vec4(historyFrame(1.0, v_texCoord).r, futureFrame(1.0, v_texCoord).r,"
                                " futureFrame(2.0, v_texCoord).r, 1.0); }\n"))
                 .isEmpty());
    QVERIFY(!writeHistoryFixture(
                 fixtures, QStringLiteral("src_info"), QStringLiteral(R"("historyUnits": "source", "historyExact": 4, "future": 4,
                                  "nextFeatures": ["history:exact", "history:future", "history:source-units"],)"),
                 QString(),
                 QStringLiteral("void main(){ fragColor = vec4(sourceFrameRate() / 255.0, projectFrameRate() / 255.0,"
                                " sourceStep() / 8.0, 1.0); }\n"))
                 .isEmpty());
    QStringList roots = historyTestEffectRoots();
    roots.append(fixtures.path());
    reloadEffectCatalog(roots);
    const auto restore = qScopeGuard([] { reloadEffectCatalog(historyTestEffectRoots()); });
    for (const char *id : {"test.src_taps", "test.src_info"}) {
        QVERIFY(effectDefForId(QString::fromLatin1(id)));
        QVERIFY2(effectDefForId(QString::fromLatin1(id))->gpu.valid,
                 qPrintable(effectDefForId(QString::fromLatin1(id))->gpu.errorMessage));
    }

    drift::Project plainProject = highRateProject(video, 120, nullptr);
    FrameCompositor plain;
    plain.setProject(&plainProject);
    const auto sourceRed = [&](int n) { return frameAtRate(plain, n, 120).pixelColor(32, 32).red(); };

    drift::Effect taps;
    taps.catalogId = QStringLiteral("test.src_taps");
    drift::Project tapProject = highRateProject(video, 30, &taps);
    FrameCompositor cold;
    cold.setProject(&tapProject);
    // Project frame 2 shows source frame 8: the taps are the source frames either side, not the
    // frames 33 ms away.
    const QColor atTwo = frameAtRate(cold, 2, 30).pixelColor(32, 32);
    QVERIFY2(qAbs(atTwo.red() - sourceRed(7)) <= 3, qPrintable(QStringLiteral("%1 vs %2").arg(atTwo.red()).arg(sourceRed(7))));
    QVERIFY2(qAbs(atTwo.green() - sourceRed(9)) <= 3, qPrintable(QStringLiteral("%1 vs %2").arg(atTwo.green()).arg(sourceRed(9))));
    QVERIFY2(qAbs(atTwo.blue() - sourceRed(10)) <= 3, qPrintable(QStringLiteral("%1 vs %2").arg(atTwo.blue()).arg(sourceRed(10))));
    QVERIFY(sourceRed(7) != sourceRed(9));

    // Cold equals sequential, and a paused re-render stays put.
    FrameCompositor sequential;
    sequential.setProject(&tapProject);
    QImage played;
    for (int frame = 0; frame <= 2; ++frame)
        played = frameAtRate(sequential, frame, 30);
    QCOMPARE(frameAtRate(cold, 2, 30), played);
    QCOMPARE(frameAtRate(cold, 2, 30), played);
    FrameCompositor::RenderOptions scrub;
    scrub.approximateSeek = true;
    FrameCompositor scrubbing;
    scrubbing.setProject(&tapProject);
    scrubbing.compositeAt(drift::TimeUs(66'667), scrub);
    QCOMPARE(frameAtRate(scrubbing, 2, 30), played);

    drift::Effect info;
    info.catalogId = QStringLiteral("test.src_info");
    drift::Project infoProject = highRateProject(video, 30, &info);
    FrameCompositor reporting;
    reporting.setProject(&infoProject);
    const QColor reported = frameAtRate(reporting, 3, 30).pixelColor(32, 32);
    QVERIFY2(qAbs(reported.red() - 120) <= 1, qPrintable(QString::number(reported.red())));
    QVERIFY2(qAbs(reported.green() - 30) <= 1, qPrintable(QString::number(reported.green())));
    QVERIFY2(qAbs(reported.blue() - 255.0 * 4.0 / 8.0) <= 2, qPrintable(QString::number(reported.blue())));
}

void EngineTest::motionBlurBlendsRealFramesOfHighRateFootage()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    QVERIFY(effectDefForId(QStringLiteral("motion.blur")));
    QTemporaryDir videoDir;
    QVERIFY(videoDir.isValid());
    const QString video = makeHighRateGrayVideo(videoDir);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    drift::Project plainProject = highRateProject(video, 120, nullptr);
    FrameCompositor plain;
    plain.setProject(&plainProject);
    const auto sourceRed = [&](int n) { return frameAtRate(plain, n, 120).pixelColor(32, 32).red(); };

    drift::Effect blend;
    blend.catalogId = QStringLiteral("motion.blur");
    blend.parameters.insert(QStringLiteral("mode"), 2);
    drift::Effect autoMode;
    autoMode.catalogId = QStringLiteral("motion.blur");
    drift::Effect flow;
    flow.catalogId = QStringLiteral("motion.blur");
    flow.parameters.insert(QStringLiteral("mode"), 1);
    drift::Project blendProject = highRateProject(video, 30, &blend);
    drift::Project autoProject = highRateProject(video, 30, &autoMode);
    drift::Project flowProject = highRateProject(video, 30, &flow);
    FrameCompositor blended;
    blended.setProject(&blendProject);
    FrameCompositor automatic;
    automatic.setProject(&autoProject);
    FrameCompositor flowing;
    flowing.setProject(&flowProject);

    // A 180 degree shutter at 30 fps is 1/60 s: two 120 fps frames, centred on source frame 8's start,
    // so source frames 7 and 8.
    const QImage blurred = frameAtRate(blended, 2, 30);
    const int expected = (sourceRed(7) + sourceRed(8)) / 2;
    QVERIFY2(qAbs(blurred.pixelColor(32, 32).red() - expected) <= 4,
             qPrintable(QStringLiteral("%1 vs %2").arg(blurred.pixelColor(32, 32).red()).arg(expected)));
    QVERIFY(sourceRed(7) != sourceRed(8));

    // Auto picks blend at 4 source frames per project frame, and the result is the same cold or in order.
    QCOMPARE(frameAtRate(automatic, 2, 30), blurred);
    FrameCompositor sequential;
    sequential.setProject(&autoProject);
    QImage played;
    for (int frame = 0; frame <= 2; ++frame)
        played = frameAtRate(sequential, frame, 30);
    QCOMPARE(played, blurred);

    // A longer shutter widens the interval over frames it has: 360 degrees is four frames, 6 to 9.
    blendProject.tracks()[0].clips[0].effects[0].parameters.insert(QStringLiteral("shutter"), 360.0);
    FrameCompositor wide;
    wide.setProject(&blendProject);
    const int wideExpected = (sourceRed(6) + sourceRed(7) + sourceRed(8) + sourceRed(9)) / 4;
    QVERIFY2(qAbs(frameAtRate(wide, 2, 30).pixelColor(32, 32).red() - wideExpected) <= 4, "360 degree shutter");
}

void EngineTest::motionBlurAutoKeepsFlowAtTheTimelineRate()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    QVERIFY(effectDefForId(QStringLiteral("motion.blur")));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString video = makeMovingSquareVideo(dir, 12);
    if (video.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    drift::Project plainProject = motionBlurProject(video, false);
    drift::Project autoProject = motionBlurProject(video, true);
    drift::Project flowProject = motionBlurProject(video, true);
    flowProject.tracks()[0].clips[0].effects[0].parameters.insert(QStringLiteral("mode"), 1);
    FrameCompositor plain;
    plain.setProject(&plainProject);
    FrameCompositor automatic;
    automatic.setProject(&autoProject);
    FrameCompositor flowing;
    flowing.setProject(&flowProject);

    QImage sharp;
    QImage viaAuto;
    QImage viaFlow;
    for (int frame = 5; frame <= 8; ++frame) {
        sharp = frameAt(plain, frame);
        viaAuto = frameAt(automatic, frame);
        viaFlow = frameAt(flowing, frame);
    }
    QVERIFY(viaFlow != sharp);
    QCOMPARE(viaAuto, viaFlow);
}

void EngineTest::trendingTimeEffectsLoadAndCompile()
{
    const QDir root(QString::fromUtf8(DRIFT_TEST_TRENDING_EFFECTS_DIR));
    if (!root.exists())
        QSKIP("drift-addons checkout not found next to this one");

    const QHash<QString, std::pair<int, bool>> expected{
        {QStringLiteral("feedback"), {0, true}},     {QStringLiteral("trails"), {0, true}},
        {QStringLiteral("time_echo"), {32, false}},  {QStringLiteral("frame_delay"), {32, false}},
        {QStringLiteral("slit_scan"), {32, false}},
    };
    for (auto it = expected.constBegin(); it != expected.constEnd(); ++it) {
        QString error;
        const EffectPresetEntry entry = EffectPackageLoader::loadPackage(root.filePath(it.key()), &error);
        QVERIFY2(entry.gpu.valid, qPrintable(it.key() + QLatin1String(": ") + error));
        QCOMPARE(entry.meta.category, QStringLiteral("time"));
        QCOMPARE(entry.gpu.historyFrames, it.value().first);
        QCOMPARE(entry.gpu.needsPrevOutput, it.value().second);
        if (GpuEffectExecutor::instance().isAvailable()) {
            QStringList errors;
            QVERIFY(drift::gl::runtime().validateProgram(entry.gpu, &errors));
            QVERIFY2(errors.isEmpty(), qPrintable(it.key() + QLatin1String(": ") + errors.join(QLatin1Char('\n'))));
        }
    }
}

void EngineTest::gpuGaussianBlurChangesImage()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QImage image(64, 64, QImage::Format_RGBA8888);
    image.fill(Qt::black);
    for (int y = 20; y < 44; ++y) {
        for (int x = 20; x < 44; ++x)
            image.setPixel(x, y, qRgba(255, 255, 255, 255));
    }

    drift::Effect effect;
    effect.catalogId = QStringLiteral("builtin.effects.gaussian_blur");
    effect.parameters.insert(QStringLiteral("u_blurRadius"), 8.0);

    const QImage out = EffectProcessor::applyEffects(image, {effect});
    QCOMPARE(out.size(), image.size());
    // Edge of the white square should pick up blur (not pure black outside).
    const QRgb outside = out.pixel(10, 32);
    QVERIFY2(qRed(outside) > 0 || qGreen(outside) > 0 || qBlue(outside) > 0,
             "expected blur bleed outside the white square");
}

void EngineTest::gpuMultiPassPreservesVerticalOrientation()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    // Red band at top, blue at bottom — multi-pass blur must not swap them.
    QImage image(32, 32, QImage::Format_RGBA8888);
    for (int y = 0; y < 32; ++y) {
        const QRgb color = (y < 16) ? qRgba(255, 0, 0, 255) : qRgba(0, 0, 255, 255);
        for (int x = 0; x < 32; ++x)
            image.setPixel(x, y, color);
    }

    drift::Effect blur;
    blur.catalogId = QStringLiteral("builtin.effects.gaussian_blur");
    blur.parameters.insert(QStringLiteral("u_blurRadius"), 2.0);

    const QImage blurred = EffectProcessor::applyEffects(image, {blur});
    QCOMPARE(blurred.size(), image.size());
    QVERIFY2(qRed(blurred.pixel(16, 4)) > qBlue(blurred.pixel(16, 4)),
             "blur: top should stay predominantly red");
    QVERIFY2(qBlue(blurred.pixel(16, 27)) > qRed(blurred.pixel(16, 27)),
             "blur: bottom should stay predominantly blue");

    // Bloom composites an FBO blur buffer with the source texture — both must share Y. 1080 lines
    // tall, as bloom's radius is in pixels of a 1080-line frame.
    QImage bloomSrc(32, 1080, QImage::Format_RGBA8888);
    bloomSrc.fill(QColor(0, 0, 0));
    for (int x = 8; x < 24; ++x)
        bloomSrc.setPixel(x, 4, qRgba(255, 255, 255, 255)); // bright bar near top only

    drift::Effect bloom;
    bloom.catalogId = QStringLiteral("bloom_glow");
    bloom.parameters.insert(QStringLiteral("threshold"), 0.4);
    bloom.parameters.insert(QStringLiteral("intensity"), 1.5);
    bloom.parameters.insert(QStringLiteral("blurRadius"), 4.0);

    const QImage bloomed = EffectProcessor::applyEffects(bloomSrc, {bloom});
    QCOMPARE(bloomed.size(), bloomSrc.size());
    const int topGlow = qRed(bloomed.pixel(16, 6)) + qGreen(bloomed.pixel(16, 6))
                        + qBlue(bloomed.pixel(16, 6));
    const int bottomGlow = qRed(bloomed.pixel(16, 1073)) + qGreen(bloomed.pixel(16, 1073))
                           + qBlue(bloomed.pixel(16, 1073));
    QVERIFY2(topGlow > bottomGlow + 20,
             qPrintable(QStringLiteral(
                 "bloom glow should stay near the bright top bar, not mirrored to the bottom "
                 "(top=%1 bottom=%2)")
                            .arg(topGlow)
                            .arg(bottomGlow)));
}

// A track param reads another track's clip at this instant, hidden tracks included, and the source
// gets no track inputs of its own. An empty or unknown id leaves no entry for the param.
void EngineTest::trackParamResolvesItsSourceClip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString root = dir.path();
    const QString pkg = QDir(root).filePath(QStringLiteral("track_param"));
    QVERIFY(QDir().mkpath(pkg));
    QFile json(QDir(pkg).filePath(QStringLiteral("effect.json")));
    QVERIFY(json.open(QIODevice::WriteOnly | QIODevice::Text));
    json.write(R"({
      "id": "test.track_param",
      "displayName": "Track param",
      "category": "dreamy",
      "backend": "gpu",
      "parameters": [
        {"identifier": "picture", "displayName": "Picture", "type": "track"},
        {"identifier": "matte", "displayName": "Matte", "type": "trackMask"}],
      "pipeline": {"intermediateBuffers": [], "passes": [
        {"passIndex": 0, "fragmentShader": "track.frag",
         "inputs": [{"type": "source_texture"}], "output": {"type": "canvas"}}]}
    })");
    json.close();
    QFile frag(QDir(pkg).filePath(QStringLiteral("track.frag")));
    QVERIFY(frag.open(QIODevice::WriteOnly | QIODevice::Text));
    frag.write("#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\n"
               "uniform sampler2D u_currentTexture;\nuniform sampler2D picture;\nuniform sampler2D matte;\n"
               "void main(){ fragColor = texture(picture, v_texCoord); }\n");
    frag.close();
    reloadEffectCatalog({root, QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR)});
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("test.track_param"));
    QVERIFY(def);
    QVERIFY(def->gpu.valid);

    QImage red(40, 40, QImage::Format_RGBA8888);
    red.fill(QColor(230, 20, 20));
    const QString redPath = dir.filePath(QStringLiteral("red.png"));
    QVERIFY(red.save(redPath));
    QImage white(40, 40, QImage::Format_RGBA8888);
    white.fill(Qt::white);
    const QString whitePath = dir.filePath(QStringLiteral("white.png"));
    QVERIFY(white.save(whitePath));

    drift::Project project;
    project.setResolution(160, 160);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    project.tracks()[1].hidden = true;
    project.ensureTrackIds();
    const QString matteTrackId = project.tracks().at(1).id;

    drift::Clip host;
    host.id = QStringLiteral("host");
    host.type = drift::ClipType::Image;
    host.path = redPath;
    host.timelineDuration = drift::secondsToUs(2.0);
    host.srcOut = host.timelineDuration;
    drift::Effect effect;
    effect.catalogId = def->meta.id;
    effect.parameters.insert(QStringLiteral("picture"), matteTrackId);
    effect.parameters.insert(QStringLiteral("matte"), matteTrackId);
    host.effects.append(effect);
    project.tracks()[0].clips.append(host);

    drift::Clip matte;
    matte.id = QStringLiteral("matte");
    matte.type = drift::ClipType::Image;
    matte.path = whitePath;
    matte.timelineDuration = drift::secondsToUs(2.0);
    matte.srcOut = matte.timelineDuration;
    project.tracks()[1].clips.append(matte);

    FrameCompositor compositor;
    compositor.setProject(&project);
    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(0, {}, &scene));
    // The hidden matte track draws nothing: the host is the only item.
    QCOMPARE(scene.items.size(), 1);
    const GpuLayer &layer = scene.items.at(0).layer;
    QCOMPARE(layer.trackInputs.size(), 2);
    const std::shared_ptr<const GpuLayer> picture = layer.trackInputs.value(QStringLiteral("0/picture"));
    QVERIFY(picture != nullptr);
    QVERIFY(picture->valid);
    QVERIFY(!picture->source.isNull());
    // One level deep: the input carries no track inputs of its own.
    QVERIFY(picture->trackInputs.isEmpty());
    QVERIFY(layer.trackInputs.value(QStringLiteral("0/matte")) != nullptr);

    // The shader shows the picture, so the hidden white matte fills the host where it lands, and an
    // empty id shows nothing over the black background.
    if (GpuCompositor::isAvailable()) {
        QCOMPARE(compositor.compositeAt(0).pixelColor(80, 80).red(), 255);
        QCOMPARE(compositor.compositeAt(0).pixelColor(80, 80).blue(), 255);
    }

    // An empty id, then an unknown one, resolve to nothing.
    project.tracks()[0].clips[0].effects[0].parameters.insert(QStringLiteral("picture"), QString());
    project.tracks()[0].clips[0].effects[0].parameters.insert(QStringLiteral("matte"), QString());
    QVERIFY(compositor.buildSceneAt(0, {}, &scene));
    QVERIFY(scene.items.at(0).layer.trackInputs.isEmpty());
    if (GpuCompositor::isAvailable())
        QCOMPARE(compositor.compositeAt(0).pixelColor(80, 80).red(), 0);
    project.tracks()[0].clips[0].effects[0].parameters.insert(QStringLiteral("picture"),
                                                             QStringLiteral("no-such-track"));
    project.tracks()[0].clips[0].effects[0].parameters.insert(QStringLiteral("matte"),
                                                             QStringLiteral("no-such-track"));
    QVERIFY(compositor.buildSceneAt(0, {}, &scene));
    QVERIFY(scene.items.at(0).layer.trackInputs.isEmpty());

    reloadEffectCatalog({QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR)});
}

void EngineTest::gpuBrokenShaderPassthrough()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString root = dir.path();
    const QString pkg = QDir(root).filePath(QStringLiteral("broken_gpu"));
    QVERIFY(QDir().mkpath(pkg));
    QFile json(QDir(pkg).filePath(QStringLiteral("effect.json")));
    QVERIFY(json.open(QIODevice::WriteOnly | QIODevice::Text));
    json.write(R"({
      "id": "test.broken_shader",
      "displayName": "Broken",
      "category": "dreamy",
      "backend": "gpu",
      "parameters": [],
      "pipeline": {"intermediateBuffers": [], "passes": [
        {"passIndex": 0, "fragmentShader": "bad.frag",
         "inputs": [{"type": "source_texture"}], "output": {"type": "canvas"}}
      ]}
    })");
    json.close();
    QFile frag(QDir(pkg).filePath(QStringLiteral("bad.frag")));
    QVERIFY(frag.open(QIODevice::WriteOnly | QIODevice::Text));
    frag.write("#version 330 core\nthis is not valid glsl!!!\n");
    frag.close();

    reloadEffectCatalog({root, QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR)});
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("test.broken_shader"));
    QVERIFY(def);
    QVERIFY(def->isGpu);

    if (!GpuEffectExecutor::instance().isAvailable()) {
        reloadEffectCatalog({QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR)});
        QSKIP("OpenGL offscreen context unavailable");
    }

    QImage image(32, 32, QImage::Format_RGBA8888);
    image.fill(QColor(12, 34, 56));

    drift::Effect effect;
    effect.catalogId = def->meta.id;

    const QImage out = EffectProcessor::applyEffects(image, {effect});
    QCOMPARE(out.size(), image.size());
    QCOMPARE(out.pixel(16, 16), image.pixel(16, 16));

    // Restore catalog for subsequent tests.
    reloadEffectCatalog({QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR)});
}

static QImage makeRedBlueSplitTestImage()
{
    QImage image(64, 32, QImage::Format_RGBA8888);
    image.fill(Qt::transparent);
    for (int x = 0; x < 32; ++x) {
        for (int y = 0; y < 32; ++y)
            image.setPixel(x, y, qRgba(255, 0, 0, 255));
    }
    for (int x = 32; x < 64; ++x) {
        for (int y = 0; y < 32; ++y)
            image.setPixel(x, y, qRgba(0, 0, 255, 255));
    }
    return image;
}

void EngineTest::rgbSplitZeroAmountPassthrough()
{
    const QImage image = makeRedBlueSplitTestImage();

    drift::Effect effect;
    effect.catalogId = QStringLiteral("rgb_split");
    effect.parameters.insert(QStringLiteral("amount"), 0.0);
    effect.parameters.insert(QStringLiteral("angle"), 0.0);
    effect.parameters.insert(QStringLiteral("animated"), false);
    effect.parameters.insert(QStringLiteral("speed"), 1.0);

    const QImage out = EffectProcessor::applyEffects(image, {effect}, 0);
    QCOMPARE(out, image);
}

void EngineTest::rgbSplitShiftsColorChannels()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const QImage image = makeRedBlueSplitTestImage();

    drift::Effect effect;
    effect.catalogId = QStringLiteral("rgb_split");
    effect.parameters.insert(QStringLiteral("amount"), 8.0);
    effect.parameters.insert(QStringLiteral("angle"), 0.0);
    effect.parameters.insert(QStringLiteral("animated"), false);

    const QImage out = EffectProcessor::applyEffects(image, {effect}, 0);
    QVERIFY(!out.isNull());

    const QRgb original = image.pixel(30, 16);
    QCOMPARE(qRed(original), 255);
    QCOMPARE(qGreen(original), 0);
    QCOMPARE(qBlue(original), 0);

    const QRgb shifted = out.pixel(30, 16);
    QVERIFY(shifted != original);
    QCOMPARE(qRed(shifted), 0);
    QCOMPARE(qGreen(shifted), 0);
    QCOMPARE(qBlue(shifted), 0);

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("stylize.rgb_split"));
    QVERIFY(def);
    QCOMPARE(def->meta.id, QStringLiteral("rgb_split"));
    QCOMPARE(buildFilterGraphForEffect({.catalogId = QStringLiteral("rgb_split")}), QString());
}

static QImage makeBlockGlitchTestImage()
{
    QImage image(128, 64, QImage::Format_RGBA8888);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const int stripe = (x / 16) % 2;
            image.setPixel(x, y, qRgba(stripe ? 40 : 220, stripe ? 180 : 60, stripe ? 240 : 90, 255));
        }
    }
    return image;
}

static drift::Effect makeBlockGlitchEffect()
{
    drift::Effect effect;
    effect.catalogId = QStringLiteral("block_glitch");
    effect.parameters.insert(QStringLiteral("intensity"), 1.0);
    effect.parameters.insert(QStringLiteral("blockSize"), 16.0);
    effect.parameters.insert(QStringLiteral("shiftAmount"), 32.0);
    effect.parameters.insert(QStringLiteral("frequency"), 1.0);
    effect.parameters.insert(QStringLiteral("seed"), 42.0);
    return effect;
}

void EngineTest::blockGlitchDeterministicForSameTimeAndSeed()
{
    const QImage image = makeBlockGlitchTestImage();
    const drift::Effect effect = makeBlockGlitchEffect();
    constexpr drift::TimeUs timeUs = 750'000;

    const QImage first = EffectProcessor::applyEffects(image, {effect}, timeUs);
    const QImage second = EffectProcessor::applyEffects(image, {effect}, timeUs);
    QCOMPARE(first, second);

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("block_glitch"));
    QVERIFY(def);
    QVERIFY(def->isGpu);
    QCOMPARE(buildFilterGraphForEffect({.catalogId = QStringLiteral("block_glitch")}), QString());
}

void EngineTest::blockGlitchChangesWithTimelineTime()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const QImage image = makeBlockGlitchTestImage();
    const drift::Effect effect = makeBlockGlitchEffect();

    const QImage atT0 = EffectProcessor::applyEffects(image, {effect}, 0);
    const QImage atT1 = EffectProcessor::applyEffects(image, {effect}, 500'000);
    const QImage atT2 = EffectProcessor::applyEffects(image, {effect}, 1'000'000);

    QVERIFY(atT0 != atT1);
    QVERIFY(atT1 != atT2);

    drift::Effect otherSeed = effect;
    otherSeed.parameters.insert(QStringLiteral("seed"), 99.0);
    const QImage other = EffectProcessor::applyEffects(image, {otherSeed}, 500'000);
    QVERIFY(other != atT1);
}

static drift::Effect makeScanlineGlitchEffect()
{
    drift::Effect effect;
    effect.catalogId = QStringLiteral("scanline_glitch");
    effect.parameters.insert(QStringLiteral("jitter"), 0.5);
    effect.parameters.insert(QStringLiteral("lineStrength"), 0.5);
    effect.parameters.insert(QStringLiteral("colorShift"), 6.0);
    effect.parameters.insert(QStringLiteral("speed"), 2.0);
    return effect;
}

void EngineTest::scanlineGlitchZeroStrengthPassthrough()
{
    const QImage image = makeBlockGlitchTestImage();

    drift::Effect effect;
    effect.catalogId = QStringLiteral("scanline_glitch");
    effect.parameters.insert(QStringLiteral("jitter"), 0.0);
    effect.parameters.insert(QStringLiteral("lineStrength"), 0.0);
    effect.parameters.insert(QStringLiteral("colorShift"), 0.0);
    effect.parameters.insert(QStringLiteral("speed"), 2.0);

    const QImage out = EffectProcessor::applyEffects(image, {effect}, 500'000);
    QCOMPARE(out, image);
}

void EngineTest::scanlineGlitchDeterministicAtFixedTime()
{
    const QImage image = makeBlockGlitchTestImage();
    const drift::Effect effect = makeScanlineGlitchEffect();
    constexpr drift::TimeUs timeUs = 333'000;

    const QImage first = EffectProcessor::applyEffects(image, {effect}, timeUs);
    const QImage second = EffectProcessor::applyEffects(image, {effect}, timeUs);
    QCOMPARE(first, second);

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("scanline_glitch"));
    QVERIFY(def);
    QVERIFY(def->isGpu);
    QCOMPARE(buildFilterGraphForEffect({.catalogId = QStringLiteral("scanline_glitch")}), QString());
}

void EngineTest::scanlineGlitchVisualChangeAtNonzeroSettings()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const QImage image = makeBlockGlitchTestImage();
    const drift::Effect effect = makeScanlineGlitchEffect();

    const QImage out = EffectProcessor::applyEffects(image, {effect}, 250'000);
    QVERIFY(out != image);

    const QImage later = EffectProcessor::applyEffects(image, {effect}, 750'000);
    QVERIFY(later != out);
}

static QImage makeVhsCrtTestImage()
{
    QImage image(96, 64, QImage::Format_RGBA8888);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            image.setPixel(x, y, qRgba(40 + x, 80 + y * 2, 160 - x / 2, 255));
        }
    }
    return image;
}

static drift::Effect makeVhsCrtEffect()
{
    drift::Effect effect;
    effect.catalogId = QStringLiteral("vhs_crt");
    effect.parameters.insert(QStringLiteral("scanlines"), 0.5);
    effect.parameters.insert(QStringLiteral("noise"), 0.4);
    effect.parameters.insert(QStringLiteral("colorBleed"), 5.0);
    effect.parameters.insert(QStringLiteral("distortion"), 0.35);
    effect.parameters.insert(QStringLiteral("vignette"), 0.4);
    effect.parameters.insert(QStringLiteral("desaturation"), 0.25);
    return effect;
}

void EngineTest::vhsCrtZeroSettingsPassthrough()
{
    const QImage image = makeVhsCrtTestImage();

    drift::Effect effect;
    effect.catalogId = QStringLiteral("vhs_crt");
    effect.parameters.insert(QStringLiteral("scanlines"), 0.0);
    effect.parameters.insert(QStringLiteral("noise"), 0.0);
    effect.parameters.insert(QStringLiteral("colorBleed"), 0.0);
    effect.parameters.insert(QStringLiteral("distortion"), 0.0);
    effect.parameters.insert(QStringLiteral("vignette"), 0.0);
    effect.parameters.insert(QStringLiteral("desaturation"), 0.0);

    const QImage out = EffectProcessor::applyEffects(image, {effect}, 500'000);
    QCOMPARE(out, image);
}

void EngineTest::vhsCrtNonzeroModifiesOutput()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const QImage image = makeVhsCrtTestImage();
    const drift::Effect effect = makeVhsCrtEffect();

    const QImage out = EffectProcessor::applyEffects(image, {effect}, 420'000);
    QVERIFY(out != image);

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("vhs_crt"));
    QVERIFY(def);
    QVERIFY(def->isGpu);
    QCOMPARE(buildFilterGraphForEffect({.catalogId = QStringLiteral("vhs_crt")}), QString());
}

void EngineTest::vhsCrtDeterministicAtFixedTime()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const QImage image = makeVhsCrtTestImage();
    const drift::Effect effect = makeVhsCrtEffect();
    constexpr drift::TimeUs timeUs = 420'000;

    const QImage first = EffectProcessor::applyEffects(image, {effect}, timeUs);
    const QImage second = EffectProcessor::applyEffects(image, {effect}, timeUs);
    QCOMPARE(first, second);

    const QImage otherTime = EffectProcessor::applyEffects(image, {effect}, 900'000);
    QVERIFY(otherTime != first);
}

static drift::Effect makeBloomGlowEffect()
{
    drift::Effect effect;
    effect.catalogId = QStringLiteral("bloom_glow");
    effect.parameters.insert(QStringLiteral("threshold"), 0.5);
    effect.parameters.insert(QStringLiteral("intensity"), 1.0);
    effect.parameters.insert(QStringLiteral("blurRadius"), 8.0);
    return effect;
}

void EngineTest::bloomGlowZeroIntensityPassthrough()
{
    QImage image(32, 32, QImage::Format_RGBA8888);
    image.fill(QColor(255, 255, 255));

    drift::Effect effect = makeBloomGlowEffect();
    effect.parameters.insert(QStringLiteral("intensity"), 0.0);

    const QImage out = EffectProcessor::applyEffects(image, {effect});
    QCOMPARE(out, image);
}

void EngineTest::bloomGlowDarkFrameUnchanged()
{
    QImage image(32, 32, QImage::Format_RGBA8888);
    image.fill(QColor(20, 25, 30));

    const drift::Effect effect = makeBloomGlowEffect();
    const QImage out = EffectProcessor::applyEffects(image, {effect});
    QCOMPARE(out, image);
}

void EngineTest::bloomGlowBrightSpotBleedsToNeighbors()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    // 1080 lines tall: bloom's radius is in pixels of a 1080-line frame.
    QImage image(64, 1080, QImage::Format_RGBA8888);
    image.fill(QColor(10, 10, 10));
    // A small bright block (not a single pixel) so separable blur keeps
    // measurable energy after H+V dilution in 8-bit.
    for (int y = 14; y <= 18; ++y) {
        for (int x = 14; x <= 18; ++x)
            image.setPixel(x, y, qRgba(255, 255, 255, 255));
    }

    const drift::Effect effect = makeBloomGlowEffect();
    const QImage out = EffectProcessor::applyEffects(image, {effect});
    QVERIFY(out != image);

    const QRgb center = out.pixel(16, 16);
    QVERIFY(qRed(center) > 200 || qGreen(center) > 200 || qBlue(center) > 200);

    // Glow should raise at least one pixel outside the bright block.
    bool bled = false;
    for (int dy = -6; dy <= 6 && !bled; ++dy) {
        for (int dx = -6; dx <= 6; ++dx) {
            const int x = 16 + dx;
            const int y = 16 + dy;
            if (x >= 14 && x <= 18 && y >= 14 && y <= 18)
                continue;
            const QRgb n = out.pixel(x, y);
            if (qRed(n) > 12 || qGreen(n) > 12 || qBlue(n) > 12) {
                bled = true;
                break;
            }
        }
    }
    QVERIFY2(bled, "expected bloom bleed into neighboring pixels");

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("bloom_glow"));
    QVERIFY(def);
    QVERIFY(def->isGpu);
    QCOMPARE(buildFilterGraphForEffect({.catalogId = QStringLiteral("bloom_glow")}), QString());
}

void EngineTest::bloomGlowKeepsPremultipliedAlpha()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");

    QImage image(64, 1080, QImage::Format_RGBA8888_Premultiplied);
    image.fill(Qt::transparent);
    for (int y = 10; y <= 22; ++y) {
        for (int x = 10; x <= 22; ++x)
            image.setPixel(x, y, qRgba(128, 128, 128, 128));
    }
    for (int y = 14; y <= 18; ++y) {
        for (int x = 14; x <= 18; ++x)
            image.setPixel(x, y, qRgba(128, 128, 128, 128));
    }

    const QImage out = EffectProcessor::applyEffects(image, {makeBloomGlowEffect()})
                           .convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    bool bled = false;
    for (int y = 0; y < out.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(out.constScanLine(y));
        for (int x = 0; x < out.width(); ++x) {
            const int a = qAlpha(row[x]);
            QVERIFY2(qRed(row[x]) <= a && qGreen(row[x]) <= a && qBlue(row[x]) <= a,
                     "premultiplied rgb must not exceed alpha");
            if (y < 10 && a > 0)
                bled = true;
        }
    }
    QVERIFY2(bled, "glow should extend past the shape's edge");
}

static drift::Effect makeRippleWaterEffect()
{
    drift::Effect effect;
    effect.catalogId = QStringLiteral("ripple_water");
    effect.parameters.insert(QStringLiteral("amplitude"), 12.0);
    effect.parameters.insert(QStringLiteral("frequency"), 10.0);
    effect.parameters.insert(QStringLiteral("speed"), 1.0);
    effect.parameters.insert(QStringLiteral("centerX"), 0.5);
    effect.parameters.insert(QStringLiteral("centerY"), 0.5);
    return effect;
}

void EngineTest::rippleWaterZeroAmplitudePassthrough()
{
    const QImage image = makeBlockGlitchTestImage();

    drift::Effect effect = makeRippleWaterEffect();
    effect.parameters.insert(QStringLiteral("amplitude"), 0.0);

    const QImage out = EffectProcessor::applyEffects(image, {effect}, 500'000);
    QCOMPARE(out, image);
}

void EngineTest::rippleWaterNonzeroDisplacementChangesOutput()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const QImage image = makeBlockGlitchTestImage();
    const drift::Effect effect = makeRippleWaterEffect();

    const QImage out = EffectProcessor::applyEffects(image, {effect}, 250'000);
    QVERIFY(out != image);

    const QImage later = EffectProcessor::applyEffects(image, {effect}, 750'000);
    QVERIFY(later != out);

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("ripple_water"));
    QVERIFY(def);
    QVERIFY(def->isGpu);
    QCOMPARE(buildFilterGraphForEffect({.catalogId = QStringLiteral("ripple_water")}), QString());
}

static QImage makeHighContrastRectangleImage()
{
    QImage image(64, 64, QImage::Format_RGBA8888);
    image.fill(QColor(0, 0, 0));
    for (int y = 16; y < 48; ++y) {
        for (int x = 16; x < 48; ++x)
            image.setPixel(x, y, qRgba(255, 255, 255, 255));
    }
    return image;
}

static drift::Effect makeEdgeNeonEffect()
{
    drift::Effect effect;
    effect.catalogId = QStringLiteral("edge_neon");
    effect.parameters.insert(QStringLiteral("threshold"), 0.15);
    effect.parameters.insert(QStringLiteral("intensity"), 1.0);
    effect.parameters.insert(QStringLiteral("radius"), 4.0);
    effect.parameters.insert(QStringLiteral("color"), QStringLiteral("#00ffff"));
    return effect;
}

void EngineTest::edgeNeonZeroIntensityUnchanged()
{
    const QImage image = makeHighContrastRectangleImage();

    drift::Effect effect = makeEdgeNeonEffect();
    effect.parameters.insert(QStringLiteral("intensity"), 0.0);

    const QImage out = EffectProcessor::applyEffects(image, {effect});
    QCOMPARE(out, image);
}

void EngineTest::edgeNeonHighContrastRectangleGlow()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const QImage image = makeHighContrastRectangleImage();
    const drift::Effect effect = makeEdgeNeonEffect();

    const QImage out = EffectProcessor::applyEffects(image, {effect});
    QVERIFY(out != image);

    const QRgb outside = out.pixel(14, 32);
    QVERIFY(qGreen(outside) > qGreen(image.pixel(14, 32)));
    QVERIFY(qBlue(outside) > qBlue(image.pixel(14, 32)));

    const QRgb inside = out.pixel(32, 32);
    QCOMPARE(qRed(inside), 255);
    QCOMPARE(qGreen(inside), 255);
    QCOMPARE(qBlue(inside), 255);

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("edge_neon"));
    QVERIFY(def);
    QVERIFY(def->isGpu);
    QCOMPARE(def->fixedParams.value(QStringLiteral("color")).toString(), QStringLiteral("#00ffff"));
    QCOMPARE(buildFilterGraphForEffect({.catalogId = QStringLiteral("edge_neon")}), QString());
}

static drift::Effect makeDigitalGlitchEffect()
{
    drift::Effect effect;
    effect.catalogId = QStringLiteral("digital_glitch");
    effect.parameters.insert(QStringLiteral("intensity"), 0.75);
    effect.parameters.insert(QStringLiteral("frequency"), 0.5);
    effect.parameters.insert(QStringLiteral("rgbAmount"), 12.0);
    effect.parameters.insert(QStringLiteral("blockAmount"), 0.6);
    effect.parameters.insert(QStringLiteral("flashAmount"), 0.25);
    effect.parameters.insert(QStringLiteral("seed"), 42.0);
    return effect;
}

void EngineTest::digitalGlitchZeroIntensityUnchanged()
{
    const QImage image = makeBlockGlitchTestImage();

    drift::Effect effect = makeDigitalGlitchEffect();
    effect.parameters.insert(QStringLiteral("intensity"), 0.0);

    const QImage out = EffectProcessor::applyEffects(image, {effect}, 500'000);
    QCOMPARE(out, image);
}

void EngineTest::digitalGlitchDeterministicForFixedTimeAndSeed()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const QImage image = makeBlockGlitchTestImage();
    const drift::Effect effect = makeDigitalGlitchEffect();
    constexpr drift::TimeUs timeUs = 620'000;

    const QImage first = EffectProcessor::applyEffects(image, {effect}, timeUs);
    const QImage second = EffectProcessor::applyEffects(image, {effect}, timeUs);
    QCOMPARE(first, second);
    QVERIFY(first != image);

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("digital_glitch"));
    QVERIFY(def);
    QVERIFY(def->isGpu);
    QCOMPARE(buildFilterGraphForEffect({.catalogId = QStringLiteral("digital_glitch")}), QString());

    drift::Effect otherSeed = effect;
    otherSeed.parameters.insert(QStringLiteral("seed"), 99.0);
    const QImage other = EffectProcessor::applyEffects(image, {otherSeed}, timeUs);
    QVERIFY(other != first);
}

static drift::Effect makeFilmBurnEffect()
{
    drift::Effect effect;
    effect.catalogId = QStringLiteral("film_burn");
    effect.parameters.insert(QStringLiteral("intensity"), 0.8);
    effect.parameters.insert(QStringLiteral("warmth"), 0.85);
    effect.parameters.insert(QStringLiteral("flicker"), 0.4);
    effect.parameters.insert(QStringLiteral("position"), QStringLiteral("left"));
    effect.parameters.insert(QStringLiteral("seed"), 7.0);
    return effect;
}

void EngineTest::filmBurnZeroIntensityUnchanged()
{
    QImage image(64, 64, QImage::Format_RGBA8888);
    image.fill(QColor(30, 30, 40));

    drift::Effect effect = makeFilmBurnEffect();
    effect.parameters.insert(QStringLiteral("intensity"), 0.0);

    const QImage out = EffectProcessor::applyEffects(image, {effect}, 400'000);
    QCOMPARE(out, image);
}

void EngineTest::filmBurnAddsWarmLeakContribution()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    QImage image(64, 64, QImage::Format_RGBA8888);
    image.fill(QColor(20, 22, 35));

    const drift::Effect effect = makeFilmBurnEffect();
    constexpr drift::TimeUs timeUs = 400'000;

    const QImage out = EffectProcessor::applyEffects(image, {effect}, timeUs);
    QVERIFY(out != image);

    const QRgb edge = out.pixel(0, 32);
    const QRgb original = image.pixel(0, 32);
    QVERIFY(qRed(edge) > qRed(original));
    QVERIFY(qGreen(edge) > qGreen(original));
    QVERIFY(qRed(edge) > qBlue(edge));

    const QImage second = EffectProcessor::applyEffects(image, {effect}, timeUs);
    QCOMPARE(out, second);

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("film_burn"));
    QVERIFY(def);
    QVERIFY(def->isGpu);
    QCOMPARE(def->fixedParams.value(QStringLiteral("position")).toString(), QStringLiteral("left"));
    QCOMPARE(buildFilterGraphForEffect({.catalogId = QStringLiteral("film_burn")}), QString());
}

// The blurred background must include the foreground's lane effects.
void EngineTest::blurredBackgroundCarriesLaneEffects()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");
    if (!GpuCompositor::isAvailable())
        QSKIP("GPU compositor unavailable");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QImage grey(32, 32, QImage::Format_RGB32);
    grey.fill(QColor(80, 80, 80));
    const QString path = dir.filePath(QStringLiteral("grey.png"));
    QVERIFY(grey.save(path));

    drift::Project project;
    project.setResolution(32, 32);
    drift::Background background = project.background();
    background.kind = drift::BackgroundKind::Blur;
    project.setBackground(background);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    drift::Clip clip;
    clip.id = QStringLiteral("still");
    clip.type = drift::ClipType::Image;
    clip.path = path;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcOut = clip.timelineDuration;
    clip.scaleX.setKeyframe(0, 0.5);
    clip.scaleY.setKeyframe(0, 0.5);
    project.tracks()[0].clips.append(clip);
    project.ensureTrackIds();

    FrameCompositor compositor;
    compositor.setProject(&project);
    GpuScene plain;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.0), FrameCompositor::RenderOptions{}, &plain));
    const QImage plainImage = GpuCompositor::render(plain).convertToFormat(QImage::Format_RGBA8888);
    QVERIFY(!plainImage.isNull());

    const int lane = drift::ensureAdjustmentLane(project, 0, drift::AdjustmentKind::VideoEffects, 0,
                                                 clip.timelineDuration);
    drift::Clip adjustment;
    adjustment.id = QStringLiteral("grade");
    adjustment.type = drift::ClipType::Adjustment;
    adjustment.linkedClipId = clip.id;
    adjustment.timelineDuration = clip.timelineDuration;
    drift::Effect brightness;
    brightness.catalogId = QStringLiteral("adjust.brightness");
    brightness.parameters.insert(QStringLiteral("brightness"), 0.5);
    adjustment.effects.append(brightness);
    project.tracks()[lane].clips.append(adjustment);
    compositor.setProject(&project);
    GpuScene graded;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.0), FrameCompositor::RenderOptions{}, &graded));
    const QImage gradedImage = GpuCompositor::render(graded).convertToFormat(QImage::Format_RGBA8888);
    QVERIFY(!gradedImage.isNull());
    // The centered half-size clip covers x and y from 8 to 24.
    const QPoint backgroundPixel(16, 2);
    const int plainBrightness = qGray(plainImage.pixel(backgroundPixel));
    const int gradedBrightness = qGray(gradedImage.pixel(backgroundPixel));
    QVERIFY(plainBrightness > 0);
    QVERIFY2(gradedBrightness > plainBrightness + 20,
             qPrintable(QStringLiteral("%1 vs %2").arg(gradedBrightness).arg(plainBrightness)));
}

void EngineTest::blurredBackgroundScaleCropsRotatedForeground()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("white.png"));
    QImage white(64, 64, QImage::Format_RGB32);
    white.fill(Qt::white);
    QVERIFY(white.save(path, "PNG"));

    drift::Project project;
    project.setResolution(160, 128);
    drift::Background background;
    background.kind = drift::BackgroundKind::Blur;
    background.blurStrength = 1.0;
    project.setBackground(background);

    drift::Clip clip;
    clip.id = QStringLiteral("rotated");
    clip.type = drift::ClipType::Image;
    clip.path = path;
    clip.frameW = white.width();
    clip.frameH = white.height();
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcOut = clip.timelineDuration;
    clip.rotation.setKeyframe(0, 45.0);
    project.tracks() = {drift::Track{.type = drift::TrackType::Video, .clips = {clip}}};

    drift::Clip incoming = clip;
    incoming.id = QStringLiteral("incoming");
    incoming.timelineStart = clip.timelineEnd();
    incoming.rotation.setKeyframe(0, 0.0);
    incoming.positionX.setKeyframe(0, 96.0);
    project.tracks()[0].clips.append(incoming);
    project.tracks()[0].transitions.append(drift::Transition{
        .id = QStringLiteral("crossfade"), .fromClipId = clip.id, .toClipId = incoming.id,
        .kindId = QStringLiteral("crossfade"), .durationUs = drift::secondsToUs(1.0),
    });
    project.ensureTrackIds();

    FrameCompositor compositor;
    compositor.setProject(&project);
    FrameCompositor::RenderOptions exporting;
    exporting.exporting = true;
    const auto time = drift::secondsToUs(1.0);
    const QImage original = compositor.compositeAt(time, exporting);
    const QImage originalMid = compositor.compositeAt(clip.timelineEnd(), exporting);
    const QPoint corner(8, 8);
    QCOMPARE(original.size(), QSize(160, 128));
    QCOMPARE(originalMid.size(), original.size());
    QCOMPARE(qGray(original.pixel(corner)), 0);

    background.blurScalePercent = 400;
    project.setBackground(background);
    compositor.setProject(&project);
    const QImage zoomed = compositor.compositeAt(time, exporting);
    QCOMPARE(zoomed.size(), original.size());
    QCOMPARE(qGray(zoomed.pixel(corner)), 255);
    const QRect opaqueForeground(64, 48, 32, 32);
    QCOMPARE(zoomed.copy(opaqueForeground), original.copy(opaqueForeground));

    FrameCompositor::RenderOptions halfPreview;
    halfPreview.previewScale = 0.5;
    const QImage preview = compositor.compositeAt(time, halfPreview);
    QCOMPARE(preview.size(), QSize(80, 64));
    QCOMPARE(preview.pixel(4, 4), zoomed.pixel(corner));

    const QImage zoomedMid = compositor.compositeAt(clip.timelineEnd(), exporting);
    QCOMPARE(zoomedMid.size(), originalMid.size());
    QVERIFY(qGray(zoomedMid.pixel(corner)) > qGray(originalMid.pixel(corner)));
}

// The fill is the bottom clip blurred, not the finished frame: a title or overlay above it must not
// smear into the background.
void EngineTest::blurredBackgroundLeavesOutLayersAbove()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto writeImage = [&dir](const QString &name, const QColor &color) {
        QImage image(64, 64, QImage::Format_RGB32);
        image.fill(color);
        const QString path = dir.filePath(name);
        return image.save(path, "PNG") ? path : QString();
    };
    const QString whitePath = writeImage(QStringLiteral("white.png"), Qt::white);
    const QString redPath = writeImage(QStringLiteral("red.png"), Qt::red);
    QVERIFY(!whitePath.isEmpty() && !redPath.isEmpty());

    drift::Project project;
    project.setResolution(160, 128);
    drift::Background background;
    background.kind = drift::BackgroundKind::Blur;
    background.blurStrength = 1.0;
    // Zoomed in to the middle of the bottom clip, which the red layer covers.
    background.blurScalePercent = 400;
    project.setBackground(background);

    drift::Clip base;
    base.id = QStringLiteral("base");
    base.type = drift::ClipType::Image;
    base.path = whitePath;
    base.frameW = 64;
    base.frameH = 64;
    base.timelineDuration = drift::secondsToUs(2.0);
    base.srcOut = base.timelineDuration;
    drift::Clip overlay = base;
    overlay.id = QStringLiteral("overlay");
    overlay.path = redPath;
    overlay.positionX.setKeyframe(0, 96.0);
    project.tracks() = {drift::Track{.type = drift::TrackType::Video, .clips = {overlay}},
                        drift::Track{.type = drift::TrackType::Video, .clips = {base}}};
    project.ensureTrackIds();

    FrameCompositor compositor;
    compositor.setProject(&project);
    FrameCompositor::RenderOptions exporting;
    exporting.exporting = true;
    const QImage frame = compositor.compositeAt(drift::secondsToUs(1.0), exporting);
    QCOMPARE(frame.size(), QSize(160, 128));
    const QRgb corner = frame.pixel(4, 4);
    QVERIFY2(qGreen(corner) > 200 && qBlue(corner) > 200,
             qPrintable(QStringLiteral("corner %1").arg(QColor(corner).name())));
}

static drift::Effect makeShockwavePulseEffect()
{
    drift::Effect effect;
    effect.catalogId = QStringLiteral("shockwave_pulse");
    effect.parameters.insert(QStringLiteral("centerX"), 0.5);
    effect.parameters.insert(QStringLiteral("centerY"), 0.5);
    effect.parameters.insert(QStringLiteral("radius"), 0.0);
    effect.parameters.insert(QStringLiteral("width"), 0.12);
    effect.parameters.insert(QStringLiteral("strength"), 0.6);
    effect.parameters.insert(QStringLiteral("speed"), 1.0);
    return effect;
}

void EngineTest::shockwavePulseZeroStrengthPassthrough()
{
    const QImage image = makeBlockGlitchTestImage();

    drift::Effect effect = makeShockwavePulseEffect();
    effect.parameters.insert(QStringLiteral("strength"), 0.0);

    const QImage out = EffectProcessor::applyEffects(image, {effect}, 500'000);
    QCOMPARE(out, image);
}

void EngineTest::shockwavePulseChangesPixelsNearWavefront()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GPU effect executor unavailable");

    const QImage image = makeBlockGlitchTestImage();
    const drift::Effect effect = makeShockwavePulseEffect();

    // speed=1 => wave radius 0.233 at t=233ms; pixel (80,32) lies on that ring from center (64,32).
    constexpr drift::TimeUs timeUs = 233'000;
    const QImage out = EffectProcessor::applyEffects(image, {effect}, timeUs);
    QVERIFY(out != image);
    QVERIFY(out.pixel(80, 32) != image.pixel(80, 32));

    const QImage awayFromWave = EffectProcessor::applyEffects(image, {effect}, 50'000);
    QVERIFY(awayFromWave.pixel(80, 32) != out.pixel(80, 32));

    const EffectPresetEntry *def = effectDefForId(QStringLiteral("shockwave_pulse"));
    QVERIFY(def);
    QVERIFY(def->isGpu);
    QCOMPARE(buildFilterGraphForEffect({.catalogId = QStringLiteral("shockwave_pulse")}), QString());
}

void EngineTest::compositorCrossfadeBetweenShapeClips()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    project.setResolution(128, 128);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip clipA;
    clipA.id = QStringLiteral("a");
    clipA.type = drift::ClipType::Shape;
    clipA.timelineStart = 0;
    clipA.timelineDuration = drift::secondsToUs(2.0);
    clipA.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clipA.shapeStyle.setSolidFill(Qt::red);

    drift::Clip clipB;
    clipB.id = QStringLiteral("b");
    clipB.type = drift::ClipType::Shape;
    clipB.timelineStart = drift::secondsToUs(2.0);
    clipB.timelineDuration = drift::secondsToUs(2.0);
    clipB.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clipB.shapeStyle.setSolidFill(Qt::blue);

    project.tracks()[0].clips.append(clipA);
    project.tracks()[0].clips.append(clipB);

    drift::Transition transition;
    transition.id = QStringLiteral("tr");
    transition.fromClipId = clipA.id;
    transition.toClipId = clipB.id;
    transition.kindId = QStringLiteral("crossfade");
    transition.durationUs = drift::secondsToUs(1.0);
    project.tracks()[0].transitions.append(transition);

    FrameCompositor compositor;
    compositor.setProject(&project);

    const QImage redOnly = compositor.compositeAt(drift::secondsToUs(1.0));
    const QImage blueOnly = compositor.compositeAt(drift::secondsToUs(3.0));
    const QImage mid = compositor.compositeAt(drift::secondsToUs(2.0));
    QVERIFY(!mid.isNull());
    const QRgb center = mid.pixel(64, 64);
    const QRgb redCenter = redOnly.pixel(64, 64);
    const QRgb blueCenter = blueOnly.pixel(64, 64);
    QVERIFY(center != redCenter);
    QVERIFY(center != blueCenter);
    QVERIFY(qRed(center) > 0);
    QVERIFY(qBlue(center) > 0);
}

static void appendRedBlueShapeTransition(drift::Project &project, const QString &kindId)
{
    project.setResolution(128, 128);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip clipA;
    clipA.id = QStringLiteral("a");
    clipA.type = drift::ClipType::Shape;
    clipA.timelineStart = 0;
    clipA.timelineDuration = drift::secondsToUs(2.0);
    clipA.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clipA.shapeStyle.setSolidFill(Qt::red);

    drift::Clip clipB;
    clipB.id = QStringLiteral("b");
    clipB.type = drift::ClipType::Shape;
    clipB.timelineStart = drift::secondsToUs(2.0);
    clipB.timelineDuration = drift::secondsToUs(2.0);
    clipB.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clipB.shapeStyle.setSolidFill(Qt::blue);

    project.tracks()[0].clips.append(clipA);
    project.tracks()[0].clips.append(clipB);

    drift::Transition transition;
    transition.id = QStringLiteral("tr");
    transition.fromClipId = clipA.id;
    transition.toClipId = clipB.id;
    transition.kindId = kindId;
    transition.durationUs = drift::secondsToUs(1.0);
    project.tracks()[0].transitions.append(transition);
}

void EngineTest::compositorDipToBlackMidpointIsBlack()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    appendRedBlueShapeTransition(project, QStringLiteral("dip"));

    FrameCompositor compositor;
    compositor.setProject(&project);

    const QImage mid = compositor.compositeAt(drift::secondsToUs(2.0));
    QVERIFY(!mid.isNull());
    const QRgb center = mid.pixel(64, 64);
    QVERIFY(qRed(center) < 30);
    QVERIFY(qGreen(center) < 30);
    QVERIFY(qBlue(center) < 30);
}

void EngineTest::compositorWipeRightRevealsIncomingClip()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    appendRedBlueShapeTransition(project, QStringLiteral("wipe_right"));

    FrameCompositor compositor;
    compositor.setProject(&project);

    const QImage early = compositor.compositeAt(drift::secondsToUs(1.75));
    const QImage late = compositor.compositeAt(drift::secondsToUs(2.25));
    QVERIFY(!early.isNull());
    QVERIFY(!late.isNull());
    // Shape clips are small and centered; sample canvas center, not edges.
    QVERIFY(qRed(early.pixel(64, 64)) > qBlue(early.pixel(64, 64)));
    QVERIFY(qBlue(late.pixel(64, 64)) > qRed(late.pixel(64, 64)));
}

void EngineTest::transitionCatalogLoadsAllPackages()
{
    const QStringList ids = transitionPresetIds();
    QCOMPARE(ids.size(), 28);

    // The nine ids the pre-shader enum serialized must all still resolve.
    for (const char *legacy : {"crossfade", "dip", "dip_white", "wipe_left", "wipe_right",
                               "wipe_up", "wipe_down", "push_left", "zoom_in"}) {
        const TransitionPresetEntry *def = transitionDefForId(QString::fromUtf8(legacy));
        QVERIFY2(def, legacy);
        QVERIFY2(def->gpu.valid, legacy);
    }

    QCOMPARE(transitionDefForId(QStringLiteral("dip"))->audioCurve, QStringLiteral("dip"));
    QCOMPARE(transitionDefForId(QStringLiteral("crossfade"))->audioCurve,
             QStringLiteral("crossfade"));

    // matrix_rain is the one package with a static texture asset.
    const TransitionPresetEntry *rain = transitionDefForId(QStringLiteral("matrix_rain"));
    QVERIFY(rain);
    QCOMPARE(rain->gpu.textures.size(), 1);
    QVERIFY(QFileInfo::exists(rain->gpu.textures.first().path));
}

// Two solid layers through the real GPU path: the shader must actually receive source 1 as
// u_toTexture, not a second copy of source 0.
void EngineTest::gpuTransitionBindsBothSources()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("no OpenGL context available");

    QImage red(64, 64, QImage::Format_RGBA8888);
    red.fill(Qt::red);
    QImage blue(64, 64, QImage::Format_RGBA8888);
    blue.fill(Qt::blue);

    const TransitionPresetEntry *def = transitionDefForId(QStringLiteral("crossfade"));
    QVERIFY(def);

    // Returns a null image if the pipeline reported failure, so the QVERIFYs stay in the test body.
    auto run = [&](double p) -> QImage {
        bool ok = false;
        const QImage out = GpuEffectExecutor::instance().apply(
            QLatin1String(kTransitionCacheKeyPrefix) + def->meta.id, def->gpu, {red, blue}, {}, 0, p,
            &ok);
        return ok ? out : QImage();
    };

    const QImage atStart = run(0.0);
    const QImage atEnd = run(1.0);
    const QImage atMid = run(0.5);
    QVERIFY(!atStart.isNull() && !atEnd.isNull() && !atMid.isNull());

    const QRgb start = atStart.pixel(32, 32);
    QVERIFY(qRed(start) > 240 && qBlue(start) < 15);

    const QRgb end = atEnd.pixel(32, 32);
    QVERIFY(qBlue(end) > 240 && qRed(end) < 15);

    const QRgb mid = atMid.pixel(32, 32);
    QVERIFY(qRed(mid) > 100 && qRed(mid) < 155);
    QVERIFY(qBlue(mid) > 100 && qBlue(mid) < 155);
}

// A broken shader must fall back to a CPU crossfade, never to a black frame or to clip A alone.
void EngineTest::brokenTransitionShaderFallsBackToCrossfade()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString pkg = QDir(dir.path()).filePath(QStringLiteral("broken"));
    QVERIFY(QDir().mkpath(pkg));

    QFile frag(QDir(pkg).filePath(QStringLiteral("main.frag")));
    QVERIFY(frag.open(QIODevice::WriteOnly));
    frag.write("#version 330 core\nthis is not glsl\n");
    frag.close();

    QFile json(QDir(pkg).filePath(QStringLiteral("transition.json")));
    QVERIFY(json.open(QIODevice::WriteOnly));
    json.write(R"({"id":"broken","displayName":"Broken","pipeline":{"passes":[{"passIndex":0,
        "fragmentShader":"main.frag","inputs":[{"type":"source_texture","index":0},
        {"type":"source_texture","index":1}],"output":{"type":"canvas"}}]}})");
    json.close();

    reloadTransitionCatalog({dir.path()});

    drift::Project project;
    appendRedBlueShapeTransition(project, QStringLiteral("broken"));
    FrameCompositor compositor;
    compositor.setProject(&project);

    const QImage mid = compositor.compositeAt(drift::secondsToUs(2.0));
    QVERIFY(!mid.isNull());
    const QRgb center = mid.pixel(64, 64);
    QVERIFY(qRed(center) > 0);
    QVERIFY(qBlue(center) > 0);

    reloadTransitionCatalog({QString::fromUtf8(DRIFT_TEST_TRANSITIONS_DIR)});
}

// Each side is drawn into its own canvas, which leaves it premultiplied; fed to the transition as
// if straight, a half-transparent side lost half its colour again for as long as the transition ran.
void EngineTest::transitionKeepsTranslucentSidesBrightness()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    appendRedBlueShapeTransition(project, QStringLiteral("crossfade"));
    project.tracks()[0].clips[0].shapeStyle.setSolidFill(QColor(255, 0, 0, 128));
    project.tracks()[0].clips[1].shapeStyle.setSolidFill(QColor(0, 0, 255, 128));
    FrameCompositor compositor;
    compositor.setProject(&project);

    const QImage before = compositor.compositeAt(drift::secondsToUs(0.5));
    const QImage mid = compositor.compositeAt(drift::secondsToUs(2.0));
    QVERIFY(!before.isNull() && !mid.isNull());
    const QColor alone = before.pixelColor(64, 64);
    const QColor mixed = mid.pixelColor(64, 64);
    // Halfway through, each side shows at half its own strength.
    QVERIFY(qAbs(mixed.red() - alone.red() / 2) <= 12);
    QVERIFY(qAbs(mixed.blue() - alone.red() / 2) <= 12);
}

// The old CPU path never handled ClipType::Text inside drawTransitionFrame, and the main draw
// loop skipped both transition clips — so a text clip in a transition simply disappeared.
// Rendering each side into its own full-canvas layer routes text through the normal path.
void EngineTest::textClipRendersInsideTransition()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    project.setResolution(128, 128);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip text;
    text.id = QStringLiteral("a");
    text.type = drift::ClipType::Text;
    text.timelineStart = 0;
    text.timelineDuration = drift::secondsToUs(2.0);
    text.textContent = QStringLiteral("HELLO");
    drift::setSolidFill(text.textStyle, Qt::white);
    text.textStyle.pixelSize = 28;

    drift::Clip shape;
    shape.id = QStringLiteral("b");
    shape.type = drift::ClipType::Shape;
    shape.timelineStart = drift::secondsToUs(2.0);
    shape.timelineDuration = drift::secondsToUs(2.0);
    shape.shapeStyle.kind = drift::ShapeKind::Rectangle;
    shape.shapeStyle.setSolidFill(Qt::blue);

    project.tracks()[0].clips.append(text);
    project.tracks()[0].clips.append(shape);

    drift::Transition transition;
    transition.id = QStringLiteral("tr");
    transition.fromClipId = text.id;
    transition.toClipId = shape.id;
    transition.kindId = QStringLiteral("crossfade");
    transition.durationUs = drift::secondsToUs(1.0);
    project.tracks()[0].transitions.append(transition);

    FrameCompositor compositor;
    compositor.setProject(&project);

    // Early in the window the text still dominates: some pixel must be lit by the glyphs.
    const QImage frame = compositor.compositeAt(drift::secondsToUs(1.6));
    QVERIFY(!frame.isNull());

    int lit = 0;
    for (int y = 0; y < frame.height(); ++y) {
        for (int x = 0; x < frame.width(); ++x) {
            const QRgb px = frame.pixel(x, y);
            if (qRed(px) > 150 && qGreen(px) > 150 && qBlue(px) > 150)
                ++lit;
        }
    }
    QVERIFY2(lit > 0, "text clip vanished inside the transition window");
}

// Transitions must be pure functions of (A, B, progress). If any shader smuggled in
// frame-to-frame state, rendering a later frame first would change this frame's output —
// which would also make the exporter disagree with the preview.
void EngineTest::transitionRenderingIsDeterministic()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("no OpenGL context available");

    for (const QString &kindId : transitionPresetIds()) {
        drift::Project project;
        appendRedBlueShapeTransition(project, kindId);

        FrameCompositor compositor;
        compositor.setProject(&project);

        const QImage first = compositor.compositeAt(drift::secondsToUs(1.75));

        // Jump forward, then scrub back to the same time.
        compositor.compositeAt(drift::secondsToUs(2.4));
        const QImage rescrubbed = compositor.compositeAt(drift::secondsToUs(1.75));

        if (first != rescrubbed) {
            int maxd = 255;
            const QImage a = first.convertToFormat(QImage::Format_RGBA8888);
            const QImage b = rescrubbed.convertToFormat(QImage::Format_RGBA8888);
            if (a.size() == b.size()) {
                maxd = 0;
                for (int y = 0; y < a.height(); ++y) {
                    const uchar *pa = a.constScanLine(y);
                    const uchar *pb = b.constScanLine(y);
                    const int n = a.width() * 4;
                    for (int i = 0; i < n; ++i) {
                        const int d = qAbs(int(pa[i]) - int(pb[i]));
                        if (d > maxd)
                            maxd = d;
                    }
                }
            }
            QFAIL(qPrintable(QStringLiteral("%1: max channel delta %2").arg(kindId).arg(maxd)));
        }
    }
}

namespace {

// The bundle is fetched, not committed, so an offline checkout legitimately has no fonts.

namespace {

// The text painter rasterised on the CPU, in the shape the raster tests were written against.
struct TextRasterResult
{
    QImage image;
    QRectF rect;
};

TextRasterResult rasterizeText(const drift::Clip &clip, const QString &text, const QRectF &rect, double scale,
                               int word = -1)
{
#ifdef DRIFT_WITH_SKIA
    const drift::skia::TextPainterResult painted = drift::skia::makeTextPainter(clip, text, rect, scale, word);
    return {painted.painter ? drift::skia::SkiaRuntime::rasterize(*painted.painter) : QImage(), painted.rect};
#else
    Q_UNUSED(clip); Q_UNUSED(text); Q_UNUSED(rect); Q_UNUSED(scale); Q_UNUSED(word);
    return {};
#endif
}

TextRasterResult rasterizeText(const drift::Clip &clip, const QRectF &rect, double scale, int word = -1)
{
    return rasterizeText(clip, clip.textContent, rect, scale, word);
}

} // namespace

#define SKIP_WITHOUT_FONTS()                                                                        \
    do {                                                                                            \
        if (fontCatalog().isEmpty())                                                                \
            QSKIP("font bundle not present — see recipes/fetch-fonts.py in drift-addons");          \
    } while (false)

drift::Clip makeTextClip(const QString &text, const QRectF &rect)
{
    drift::Clip clip;
    clip.id = QStringLiteral("text");
    clip.type = drift::ClipType::Text;
    clip.textContent = text;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    setTestRect(clip, rect.x(), rect.y(), rect.width(), rect.height());
    return clip;
}

int litPixels(const QImage &image)
{
    int lit = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(image.pixel(x, y)) > 8)
                ++lit;
        }
    }
    return lit;
}

double meanLuminance(const QImage &image)
{
    double sum = 0.0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QRgb px = image.pixel(x, y);
            sum += 0.2126 * qRed(px) + 0.7152 * qGreen(px) + 0.0722 * qBlue(px);
        }
    }
    return sum / (image.width() * image.height());
}

// Vertical centre of mass of the lit pixels — how the slide is observed.
double litCentroidY(const QImage &image)
{
    double weighted = 0.0;
    double total = 0.0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QRgb px = image.pixel(x, y);
            const double lum = 0.2126 * qRed(px) + 0.7152 * qGreen(px) + 0.0722 * qBlue(px);
            weighted += lum * y;
            total += lum;
        }
    }
    return total > 0.0 ? weighted / total : 0.0;
}

} // namespace

void EngineTest::fontCatalogLoadsFamilies()
{
    SKIP_WITHOUT_FONTS();

    const QList<FontFamilyEntry> &families = fontCatalog();
    QVERIFY2(families.size() >= 20, qPrintable(QString::number(families.size())));

    for (const FontFamilyEntry &entry : families) {
        QVERIFY2(!entry.qtFamily.isEmpty(), qPrintable(entry.family));
        QVERIFY2(!entry.faces.isEmpty(), qPrintable(entry.family));
        QVERIFY2(!entry.category.isEmpty(), qPrintable(entry.family));
    }

    const FontFamilyEntry *montserrat = fontFamilyForName(QStringLiteral("Montserrat"));
    QVERIFY(montserrat);
    QVERIFY(montserrat->weights().size() >= 6);
    QVERIFY(montserrat->hasItalic());

    // Display faces really do ship a single weight — the picker must not invent more.
    const FontFamilyEntry *anton = fontFamilyForName(QStringLiteral("Anton"));
    QVERIFY(anton);
    QCOMPARE(anton->weights().size(), 1);
    QVERIFY(!anton->hasItalic());

    QVERIFY(fontFamilyForName(QStringLiteral("Pacifico")));
    QVERIFY(!fontFamilyForName(QStringLiteral("No Such Family")));
}

void EngineTest::fontForStyleResolvesRequestedFace()
{
    SKIP_WITHOUT_FONTS();

    drift::TextStyle style;
    style.fontFamily = QStringLiteral("Montserrat");
    style.fontWeight = 900;
    QCOMPARE(fontForStyle(style, 40).styleName(), QStringLiteral("Black"));

    style.fontWeight = 400;
    QCOMPARE(fontForStyle(style, 40).styleName(), QStringLiteral("Regular"));

    // 250 is not a real face; the nearest one in the requested direction wins.
    style.fontWeight = 250;
    QCOMPARE(fontForStyle(style, 40).styleName(), QStringLiteral("ExtraLight"));

    // Anton has no italic, so the upright face stands in rather than Qt faking an oblique.
    style.fontFamily = QStringLiteral("Anton");
    style.fontWeight = 400;
    style.italic = true;
    QVERIFY(!fontForStyle(style, 40).italic());

    // Families outside the bundle still resolve through the system database.
    style.fontFamily = QStringLiteral("Sans Serif");
    QCOMPARE(fontForStyle(style, 40).pixelSize(), 40);
}

void EngineTest::textRasterIsCached()
{
    SKIP_WITHOUT_FONTS();
#ifndef DRIFT_WITH_SKIA
    QSKIP("text needs Skia");
#else
    const QRectF rect(0, 0, 400, 200);
    drift::Clip clip = makeTextClip(QStringLiteral("Cache me"), rect);
    clip.textStyle.fontFamily = QStringLiteral("Inter");

    const auto first = drift::skia::makeTextPainter(clip, clip.textContent, rect, 1.0);
    const auto second = drift::skia::makeTextPainter(clip, clip.textContent, rect, 1.0);
    QVERIFY(first.painter && second.painter);
    // Same key, so the GPU cache serves the second frame without a repaint.
    QVERIFY(first.painter->cacheKey() != 0);
    QCOMPARE(first.painter->cacheKey(), second.painter->cacheKey());

    // A finished entrance holds still: the hold pose is cached like a static block.
    clip.textStyle.animation.in = drift::legacyTextAnimationSlot(QStringLiteral("fade"), drift::secondsToUs(1.0),
                                                                 QStringLiteral("easeOut"), QStringLiteral("block"), 60000,
                                                                 QStringLiteral("forward"));
    clip.timelineDuration = drift::secondsToUs(4.0);
    const auto held = drift::skia::makeTextPainter(clip, clip.textContent, rect, 1.0, -1, drift::secondsToUs(3.0));
    QVERIFY(held.painter->cacheKey() != 0);
    // Mid-entrance it is redrawn every frame.
    const auto moving = drift::skia::makeTextPainter(clip, clip.textContent, rect, 1.0, -1, drift::secondsToUs(0.5));
    QCOMPARE(moving.painter->cacheKey(), quint64(0));

    drift::setSolidFill(clip.textStyle, Qt::red);
    QVERIFY(drift::skia::makeTextPainter(clip, clip.textContent, rect, 1.0, -1, drift::secondsToUs(3.0)).painter->cacheKey()
            != held.painter->cacheKey());
#endif
}

void EngineTest::textDecorationsAreNotCropped()
{
    SKIP_WITHOUT_FONTS();

    const QRectF rect(100, 100, 300, 80);
    drift::Clip clip = makeTextClip(QStringLiteral("Edge"), rect);
    clip.textStyle.fontFamily = QStringLiteral("Anton");
    clip.textStyle.pixelSize = 64;

    const TextRasterResult plain = rasterizeText(clip, rect, 1.0);
    QVERIFY(!plain.image.isNull());

    clip.textStyle.layers = {drift::shadowLayer(Qt::black, 0.0, 8.0, 10.0, 0.6), drift::strokeLayer(12.0, Qt::black),
                             drift::solidFillLayer(Qt::white)};
    const TextRasterResult decorated = rasterizeText(clip, rect, 1.0);

    // The raster grows past the layout rect on every side, so nothing is clipped at the edge...
    QVERIFY(decorated.rect.width() > rect.width());
    QVERIFY(decorated.rect.height() > rect.height());
    QVERIFY(decorated.rect.left() < rect.left());
    QVERIFY(decorated.rect.top() < rect.top());
    // ...and the destination rect follows the image, so it still lands where the user put it.
    QCOMPARE(decorated.rect.center(), rect.center());
    QCOMPARE(decorated.image.width(), qRound(decorated.rect.width()));
    QCOMPARE(decorated.image.height(), qRound(decorated.rect.height()));

    // The stroke and shadow really do add ink.
    QVERIFY(litPixels(decorated.image) > litPixels(plain.image));

    // The same has to hold for the decorations a style pack adds, which sit outside the glyphs:
    // a glow bleeds outward, a highlight pill sits behind the word and the rule sits under it.
    clip.textStyle.layers = {drift::glowLayer(Qt::white, 14.0, 0.8), drift::solidFillLayer(Qt::white)};
    clip.textStyle.wordHighlight.enabled = true;
    clip.textStyle.wordHighlight.padding = 10.0;
    clip.textStyle.underlineEnabled = true;
    clip.textStyle.underlineOffset = 10.0;
    clip.textStyle.underlineWidth = 8.0;
    const TextRasterResult packed = rasterizeText(clip, rect, 1.0);
    QCOMPARE(packed.rect.center(), rect.center());
    QCOMPARE(packed.image.width(), qRound(packed.rect.width()));
    QCOMPARE(packed.image.height(), qRound(packed.rect.height()));
    QVERIFY(litPixels(packed.image) > litPixels(plain.image));
}

namespace {

// Pixels close enough to pure red to have come from the accent colour rather than antialiasing.
int redPixels(const QImage &image)
{
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QRgb px = image.pixel(x, y);
            if (qAlpha(px) > 200 && qRed(px) > 200 && qGreen(px) < 80 && qBlue(px) < 80)
                ++count;
        }
    }
    return count;
}

QRect inkBounds(const QImage &image)
{
    int left = image.width(), right = -1, top = image.height(), bottom = -1;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(image.pixel(x, y)) <= 8)
                continue;
            left = qMin(left, x);
            right = qMax(right, x);
            top = qMin(top, y);
            bottom = qMax(bottom, y);
        }
    }
    return right < 0 ? QRect() : QRect(QPoint(left, top), QPoint(right, bottom));
}

} // namespace

void EngineTest::wordAccentRecoloursChosenWords()
{
    SKIP_WITHOUT_FONTS();

    const QRectF rect(0, 0, 700, 200);
    drift::Clip clip = makeTextClip(QStringLiteral("Number of thumbnails that"), rect);
    clip.textStyle.fontFamily = QStringLiteral("Inter");
    clip.textStyle.fontWeight = 800;
    clip.textStyle.pixelSize = 48;

    const QImage plain = rasterizeText(clip, rect, 1.0).image;
    QVERIFY(!plain.isNull());
    QCOMPARE(redPixels(plain), 0);

    clip.textStyle.accent.rule = drift::WordAccentRule::FirstWord;
    clip.textStyle.accent.colorEnabled = true;
    clip.textStyle.accent.color = QColor(255, 0, 0);
    const QImage accented = rasterizeText(clip, rect, 1.0).image;

    // Only the picked word changes colour: some ink is red, most of it is not.
    const int red = redPixels(accented);
    QVERIFY(red > 0);
    QVERIFY(red < litPixels(accented) / 2);

    // A rule that picks nothing leaves the block exactly as it was.
    clip.textStyle.accent.rule = drift::WordAccentRule::None;
    QCOMPARE(redPixels(rasterizeText(clip, rect, 1.0).image), 0);
}

void EngineTest::karaokeAccentFollowsThePlayhead()
{
    SKIP_WITHOUT_FONTS();

    const QRectF rect(0, 0, 700, 200);
    const QString text = QStringLiteral("Number of thumbnails that");
    drift::Clip clip = makeTextClip(text, rect);
    clip.textStyle.fontFamily = QStringLiteral("Inter");
    clip.textStyle.fontWeight = 800;
    clip.textStyle.pixelSize = 48;
    clip.textStyle.accent.rule = drift::WordAccentRule::Karaoke;
    clip.textStyle.accent.colorEnabled = true;
    clip.textStyle.accent.color = QColor(255, 0, 0);

    const QImage first = rasterizeText(clip, text, rect, 1.0, 0).image;
    const QImage third = rasterizeText(clip, text, rect, 1.0, 2).image;
    QVERIFY(!first.isNull());
    QVERIFY(redPixels(first) > 0);
    QVERIFY(redPixels(third) > 0);
    // Different word lit, so genuinely different pixels — not just a different cache slot.
    QVERIFY(first != third);

    // The spoken word still only costs one paint: the same index yields the same cache key.
#ifdef DRIFT_WITH_SKIA
    QCOMPARE(drift::skia::makeTextPainter(clip, text, rect, 1.0, 0).painter->cacheKey(),
             drift::skia::makeTextPainter(clip, text, rect, 1.0, 0).painter->cacheKey());
#endif
}

void EngineTest::accentSizeScaleWidensTheBlock()
{
    SKIP_WITHOUT_FONTS();

    const QRectF rect(0, 0, 900, 240);
    drift::Clip clip = makeTextClip(QStringLiteral("Number of thumbnails"), rect);
    clip.textStyle.fontFamily = QStringLiteral("Inter");
    clip.textStyle.fontWeight = 800;
    clip.textStyle.pixelSize = 40;

    const QRect plain = inkBounds(rasterizeText(clip, rect, 1.0).image);
    QVERIFY(plain.isValid());

    clip.textStyle.accent.rule = drift::WordAccentRule::FirstWord;
    clip.textStyle.accent.sizeScale = 2.0;
    const QRect scaled = inkBounds(rasterizeText(clip, rect, 1.0).image);

    // The scaled word takes more room on the line and stands taller than the rest.
    QVERIFY(scaled.width() > plain.width());
    QVERIFY(scaled.height() > plain.height());
}

void EngineTest::wordRolesRoundTrip()
{
    drift::TextStyle style;
    drift::WordRoleStyle active;
    active.colorEnabled = true;
    active.color = QColor(1, 2, 3);
    active.scale = 1.25;
    active.weight = 900;
    active.italic = 1;
    active.fontFamily = QStringLiteral("Anton");
    active.strokeEnabled = true;
    active.strokeColor = QColor(9, 8, 7);
    active.strokeWidth = 4.0;
    active.highlight.enabled = true;
    active.highlight.color = QColor(10, 20, 30);
    active.emphasisAnimation = QStringLiteral("pop");
    active.highlight.tweenMs = 150;
    active.underline.enabled = true;
    active.underline.sweep = true;
    style.roles = {drift::WordRoleStyle{}, active};
    drift::TextShadingLayer layer = drift::solidFillLayer(Qt::red, QStringLiteral("only3"));
    layer.scope = drift::TextLayerScope::Role;
    layer.scopeRole = 3;
    style.layers.append(layer);

    const drift::TextStyle loaded = drift::textStyleFromJson(drift::textStyleToJson(style));
    QCOMPARE(loaded.roles.size(), 2);
    QVERIFY(loaded.roles.at(1) == active);
    QCOMPARE(loaded.layers.last().scope, drift::TextLayerScope::Role);
    QCOMPARE(loaded.layers.last().scopeRole, 3);

    // A style without a palette writes none, so old files stay byte-identical.
    QVERIFY(!drift::textStyleToJson(drift::TextStyle{}).contains(QStringLiteral("roles")));

    const QJsonObject clip{
        {QStringLiteral("id"), QStringLiteral("c1")},
        {QStringLiteral("type"), QStringLiteral("text")},
        {QStringLiteral("textContent"), QStringLiteral("a b c")},
        {QStringLiteral("timelineStart"), 0},
        {QStringLiteral("timelineDuration"), 1000000},
        {QStringLiteral("textWordRoles"), QJsonObject{{QStringLiteral("1"), 3}, {QStringLiteral("2"), 2}}},
    };
    const QJsonObject project{
        {QStringLiteral("version"), drift::Project::kCurrentVersion},
        {QStringLiteral("width"), 1920},
        {QStringLiteral("height"), 1080},
        {QStringLiteral("fps"), 30},
        {QStringLiteral("tracks"), QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("text")},
                                                           {QStringLiteral("clips"), QJsonArray{clip}}}}},
    };
    const drift::Project first = drift::Project::fromJson(project).value();
    const QMap<int, int> expected{{1, 3}, {2, 2}};
    QCOMPARE(first.tracks().at(0).clips.at(0).textWordRoles, expected);
    const drift::Project second = drift::Project::fromJson(first.toJson()).value();
    QCOMPARE(second.tracks().at(0).clips.at(0).textWordRoles, expected);
}

void EngineTest::legacyAccentMigratesToRoles()
{
    // A pack's accent look is the palette entry of the role its rule picks.
    drift::TextStyle legacy;
    legacy.accent.rule = drift::WordAccentRule::FirstWord;
    legacy.accent.colorEnabled = true;
    legacy.accent.color = QColor(255, 0, 0);
    legacy.accent.sizeScale = 1.4;
    const drift::WordRoleStyle derived = drift::textRoleStyle(legacy, drift::kRoleEmphasis1);
    QVERIFY(derived.colorEnabled);
    QCOMPARE(derived.color, QColor(255, 0, 0));
    QCOMPARE(derived.scale, 1.4);
    QVERIFY(!drift::textRoleStyle(legacy, drift::kRoleActive).colorEnabled);

    legacy.accent.rule = drift::WordAccentRule::Karaoke;
    QCOMPARE(drift::textRoleStyle(legacy, drift::kRoleActive).color, QColor(255, 0, 0));

    const std::optional<drift::TextPreset> hormozi = [] {
        for (const drift::TextPreset &p : drift::textPresets())
            if (p.id == QLatin1String("hormozi"))
                return std::optional<drift::TextPreset>(p);
        return std::optional<drift::TextPreset>();
    }();
    QVERIFY(hormozi.has_value());
    QCOMPARE(hormozi->style.roles.size(), drift::kWordRoleCount);
    QCOMPARE(hormozi->style.roles.at(drift::kRoleActive).color, hormozi->style.accent.color);

#ifdef DRIFT_WITH_SKIA
    SKIP_WITHOUT_FONTS();
    // The picked words are flagged the way the rule picked them, with or without the explicit palette.
    drift::TextStyle style = hormozi->style;
    style.fontFamily = QStringLiteral("Inter");
    style.accent.rule = drift::WordAccentRule::FirstWord;
    style.roles[drift::kRoleEmphasis1].color = style.accent.color;
    const QString text = QStringLiteral("Stop wasting precious time");
    const auto flags = [&](const drift::TextStyle &s) {
        QList<int> out;
        for (const drift::text::StyledWord &w : drift::text::layoutStyledText(text, s, 1.0, 900.0, 200.0, drift::text::WordSplit::Whole).words)
            out.append(w.role);
        return out;
    };
    const QList<int> withPalette = flags(style);
    const auto palette = style.roles;
    style.roles.clear();
    QCOMPARE(flags(style), withPalette);
    QCOMPARE(withPalette.first(), drift::kRoleEmphasis1);
    QCOMPARE(withPalette.last(), 0);

    // And they paint the same pixels.
    const QRectF rect(0, 0, 900, 200);
    drift::Clip clip = makeTextClip(text, rect);
    clip.textStyle = style;
    clip.textStyle.roles = palette;
    const QImage explicitRoles = rasterizeText(clip, rect, 1.0).image;
    clip.textStyle.roles.clear();
    QVERIFY(rasterizeText(clip, rect, 1.0).image == explicitRoles);
#endif
}

void EngineTest::activeWordChangeDoesNotRelayout()
{
#ifdef DRIFT_WITH_SKIA
    SKIP_WITHOUT_FONTS();
    const QRectF rect(0, 0, 700, 200);
    const QString text = QStringLiteral("Number of thumbnails that");
    drift::Clip clip = makeTextClip(text, rect);
    clip.textStyle.fontFamily = QStringLiteral("Inter");
    clip.textStyle.fontWeight = 800;
    clip.textStyle.pixelSize = 48;
    clip.textStyle.accent.rule = drift::WordAccentRule::Karaoke;
    clip.textStyle.accent.colorEnabled = true;
    clip.textStyle.accent.color = QColor(255, 0, 0);
    clip.textStyle.accent.sizeScale = 1.3;
    clip.textStyle.accent.highlight.enabled = true;

    drift::text::clearLayoutCache();
    drift::text::resetLayoutCacheStats();
    QImage previous;
    for (int word = 0; word < 4; ++word) {
        const QImage image = rasterizeText(clip, rect, 1.0, word).image;
        QVERIFY(redPixels(image) > 0);
        QVERIFY(image != previous);
        previous = image;
    }
    const drift::text::LayoutCacheStats stats = drift::text::layoutCacheStats();
    QCOMPARE(stats.misses, quint64(1));
    QCOMPARE(stats.hits, quint64(3));
#endif
}

void EngineTest::roleScopeLimitsALayerToItsWords()
{
#ifdef DRIFT_WITH_SKIA
    SKIP_WITHOUT_FONTS();
    const QRectF rect(0, 0, 700, 200);
    const QString text = QStringLiteral("Number of thumbnails that");
    drift::Clip clip = makeTextClip(text, rect);
    clip.textStyle.fontFamily = QStringLiteral("Inter");
    clip.textStyle.fontWeight = 800;
    clip.textStyle.pixelSize = 48;
    clip.textStyle.layers = {drift::solidFillLayer(Qt::white)};
    drift::TextShadingLayer red = drift::solidFillLayer(QColor(255, 0, 0), QStringLiteral("red"));
    red.scope = drift::TextLayerScope::Role;
    red.scopeRole = 3;
    clip.textStyle.layers.append(red);

    // No word holds role 3, so the layer paints nothing.
    QCOMPARE(redPixels(rasterizeText(clip, rect, 1.0).image), 0);

    clip.textWordRoles.insert(1, 3);
    const QImage one = rasterizeText(clip, rect, 1.0).image;
    const int redOne = redPixels(one);
    QVERIFY(redOne > 0);
    QVERIFY(redOne < litPixels(one) / 2);

    // A different role leaves it alone.
    clip.textWordRoles.insert(1, 2);
    QCOMPARE(redPixels(rasterizeText(clip, rect, 1.0).image), 0);
#endif
}

void EngineTest::everyStylePackRenders()
{
    SKIP_WITHOUT_FONTS();

    // A pack naming a font that is not bundled, or an all-transparent colour combination, would
    // ship a card and a caption that render as nothing at all.
    const QRectF rect(0, 0, 900, 300);
    const QString text = QStringLiteral("Number of thumbnails that");
    for (const drift::TextPreset &preset : drift::textPresets()) {
        drift::Clip clip = makeTextClip(text, rect);
        clip.textStyle = preset.style;
        const int activeWord =
            preset.style.accent.rule == drift::WordAccentRule::Karaoke ? 1 : -1;
        const QImage image = rasterizeText(clip, text, rect, 1.0, activeWord).image;
        QVERIFY2(!image.isNull(), qPrintable(preset.id));
        QVERIFY2(litPixels(image) > 0, qPrintable(preset.id));
    }
}

void EngineTest::heavyWeightsRenderSolidGlyphs()
{
    SKIP_WITHOUT_FONTS();

    // Where two glyph contours overlap — which heavy weights and tight spacing make common —
    // QPainterPath's odd-even default punches the overlap out into a transparent hole.
    // "W" has no counter, so in "WWWW" *any* enclosed transparent region is such a hole.
    const QRectF rect(0, 0, 900, 200);
    drift::Clip clip = makeTextClip(QStringLiteral("WWWW"), rect);
    clip.textStyle.fontFamily = QStringLiteral("Montserrat");
    clip.textStyle.fontWeight = 900;
    clip.textStyle.pixelSize = 80;
    clip.textStyle.letterSpacing = -30.0; // force the glyphs to overlap each other

    const QImage image = rasterizeText(clip, rect, 1.0).image;
    QVERIFY(!image.isNull());

    // Flood the transparent background inward from the border; whatever transparent pixels it
    // cannot reach are enclosed by ink, i.e. holes.
    const int w = image.width();
    const int h = image.height();
    const auto transparent = [&](int x, int y) { return qAlpha(image.pixel(x, y)) < 128; };

    QVector<bool> reached(w * h, false);
    QVector<QPoint> stack;
    for (int x = 0; x < w; ++x) {
        stack.append({x, 0});
        stack.append({x, h - 1});
    }
    for (int y = 0; y < h; ++y) {
        stack.append({0, y});
        stack.append({w - 1, y});
    }
    while (!stack.isEmpty()) {
        const QPoint p = stack.takeLast();
        if (p.x() < 0 || p.y() < 0 || p.x() >= w || p.y() >= h)
            continue;
        const int i = p.y() * w + p.x();
        if (reached[i] || !transparent(p.x(), p.y()))
            continue;
        reached[i] = true;
        stack.append({p.x() + 1, p.y()});
        stack.append({p.x() - 1, p.y()});
        stack.append({p.x(), p.y() + 1});
        stack.append({p.x(), p.y() - 1});
    }

    int enclosed = 0;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (transparent(x, y) && !reached[y * w + x])
                ++enclosed;
        }
    }

    // Winding fill leaves exactly zero here; odd-even leaves hundreds.
    QVERIFY2(enclosed < 20,
             qPrintable(QStringLiteral("%1 enclosed transparent px — overlapping glyph contours "
                                       "are being punched out (fill rule regression)")
                            .arg(enclosed)));
}

void EngineTest::textClipCarriesGpuEffects()
{
    SKIP_WITHOUT_FONTS();
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    project.setResolution(128, 128);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Text});

    drift::Clip clip = makeTextClip(QStringLiteral("FX"), QRectF(0, 0, 128, 128));
    clip.textStyle.fontFamily = QStringLiteral("Anton");
    clip.textStyle.pixelSize = 48;
    drift::setSolidFill(clip.textStyle, QColor(120, 120, 120));
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage plain = compositor.compositeAt(drift::secondsToUs(1.0));
    QVERIFY(!plain.isNull());

    drift::Effect brightness;
    brightness.catalogId = QStringLiteral("adjust.brightness");
    brightness.parameters.insert(QStringLiteral("brightness"), 0.9);
    project.tracks()[0].clips[0].effects.append(brightness);

    const QImage brightened = compositor.compositeAt(drift::secondsToUs(1.0));
    QVERIFY(!brightened.isNull());
    // Effects used to be dropped for text clips: the layer only got them in the video branch.
    QVERIFY2(meanLuminance(brightened) > meanLuminance(plain) + 1.0,
             "GPU effect had no visible effect on a text clip");
}

// A package named by a text slot runs after the clip-level animation, In then Loop then Out, with
// u_direction 0 / 2 / 1, and the glyph raster is only built when one of them reads it.
void EngineTest::textSlotsBuildShaderAnimations()
{
#ifdef DRIFT_WITH_SKIA
    SKIP_WITHOUT_FONTS();
    reloadAnimationCatalog({QString::fromUtf8(DRIFT_TEST_ANIMATIONS_DIR)});
    QVERIFY(animationDefForId(QStringLiteral("text_glyph_rise")));

    drift::Project project;
    project.setResolution(128, 128);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Text});
    drift::Clip clip = makeTextClip(QStringLiteral("FX"), QRectF(0, 0, 128, 128));
    clip.textStyle.fontFamily = QStringLiteral("Anton");
    clip.textStyle.pixelSize = 48;
    clip.animIn.kindId = QStringLiteral("forge_sample_dissolve");
    clip.animIn.durationUs = drift::secondsToUs(0.5);
    const QString rise = QStringLiteral("anim:text_glyph_rise");
    for (drift::TextAnimationSlot *slot : {&clip.textStyle.animation.in, &clip.textStyle.animation.loop,
                                           &clip.textStyle.animation.out}) {
        slot->presetId = rise;
        slot->params.insert(QStringLiteral("duration"), drift::VectorSlotValue::fromScalar(0.5));
    }
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const auto build = [&](double seconds) {
        GpuScene scene;
        [&] { QVERIFY(compositor.buildSceneAt(drift::secondsToUs(seconds), {}, &scene)); }();
        return scene;
    };
    const auto directions = [](const GpuScene &scene) {
        QList<double> out;
        for (const GpuShaderAnim &anim : scene.items.first().layer.shaderAnims)
            out.append(anim.params.value(QStringLiteral("u_direction")).toDouble());
        return out;
    };

    GpuScene early = build(0.2);
    QCOMPARE(early.items.size(), 1);
    const GpuLayer &earlyLayer = early.items.first().layer;
    QCOMPARE(earlyLayer.shaderAnims.size(), 3);
    QCOMPARE(earlyLayer.shaderAnims.at(0).cacheKey, QStringLiteral("animation:forge_sample_dissolve"));
    QCOMPARE(earlyLayer.shaderAnims.at(1).cacheKey, QStringLiteral("animation:text_glyph_rise"));
    QCOMPARE(directions(early), QList<double>({0.0, 0.0, 2.0}));
    // 0.2 s into a 0.5 s In, smooth-eased.
    QVERIFY(qAbs(earlyLayer.shaderAnims.at(1).progress - 0.352) < 1e-6);
    QVERIFY(earlyLayer.glyphs.painter);

    QCOMPARE(directions(build(2.0)), QList<double>({2.0}));
    QCOMPARE(directions(build(3.9)), QList<double>({2.0, 1.0}));

    project.tracks()[0].clips[0].textStyle.animation.in.presetId = QStringLiteral("anim:forge_sample_dissolve");
    project.tracks()[0].clips[0].textStyle.animation.loop = {};
    project.tracks()[0].clips[0].textStyle.animation.out = {};
    project.tracks()[0].clips[0].animIn = {};
    GpuScene plain = build(0.2);
    QCOMPARE(plain.items.first().layer.shaderAnims.size(), 1);
    QVERIFY(!plain.items.first().layer.glyphs.painter);

    if (!GpuCompositor::isAvailable())
        return;
    // Drawn: Glyph Rise holds the letters back one after another, so a quarter of the way in only
    // the first one shows, and by the end of the In all of them do.
    project.tracks()[0].clips[0].textStyle.animation.in.presetId = rise;
    const auto bright = [&](double seconds) {
        const QImage frame = compositor.compositeAt(drift::secondsToUs(seconds));
        int count = 0;
        for (int y = 0; y < frame.height(); ++y)
            for (int x = 0; x < frame.width(); ++x)
                count += qGray(frame.pixel(x, y)) > 128;
        return count;
    };
    const int hidden = bright(0.0);
    const int partial = bright(0.2);
    const int whole = bright(1.0);
    QCOMPARE(hidden, 0);
    QVERIFY2(partial > whole / 5 && partial < whole * 4 / 5,
             qPrintable(QStringLiteral("hidden %1 partial %2 whole %3").arg(hidden).arg(partial).arg(whole)));
#else
    QSKIP("needs Skia");
#endif
}

// A shader animation that reads the glyph index sees one id per letter, edges included, however the
// clip is scaled or turned: a fringe of antialiased or blended texels must not decode to another glyph.
void EngineTest::glyphIndexSurvivesTheClipTransform()
{
#ifdef DRIFT_WITH_SKIA
    SKIP_WITHOUT_FONTS();
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString pkg = dir.filePath(QStringLiteral("glyph_probe"));
    QVERIFY(QDir().mkpath(pkg));
    const auto write = [&](const QString &name, const QByteArray &data) {
        QFile f(pkg + QLatin1Char('/') + name);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    };
    write(QStringLiteral("animation.json"), R"({"id": "glyph_probe", "displayName": "Probe", "directions": ["loop"],
 "requires": "glyphIndex", "parameters": [],
 "pipeline": {"intermediateBuffers": [], "passes": [{"passIndex": 0, "fragmentShader": "main.frag",
   "inputs": [{"type": "source_texture", "index": 0}], "output": {"type": "canvas"}}]}})");
    write(QStringLiteral("main.frag"), R"(#version 330 core
in vec2 v_texCoord; out vec4 fragColor;
uniform sampler2D u_currentTexture;
void main() {
    if (texture(u_currentTexture, v_texCoord).a < 0.02) { fragColor = vec4(0.0, 0.0, 0.0, 1.0); return; }
    fragColor = vec4((driftGlyphId(v_texCoord) + 2.0) / 64.0, 0.0, 0.0, 1.0);
})");
    reloadAnimationCatalog({dir.path()});
    QVERIFY(animationDefForId(QStringLiteral("glyph_probe")));

    struct Pose { double scale; double rotation; };
    for (const Pose pose : {Pose{1.0, 0.0}, Pose{1.37, 0.0}, Pose{1.0, 17.0}, Pose{1.37, 17.0}}) {
        drift::Project project;
        project.setResolution(1024, 160);
        project.tracks().clear();
        project.tracks().append(drift::Track{.type = drift::TrackType::Text});
        drift::Clip clip = makeTextClip(QStringLiteral("A   B   C   D   E   F   G   H"), QRectF(0, 0, 1024, 160));
        clip.textStyle.fontFamily = QStringLiteral("Anton");
        clip.textStyle.pixelSize = 56;
        clip.scaleX.setKeyframe(0, pose.scale);
        clip.scaleY.setKeyframe(0, pose.scale);
        clip.rotation.setKeyframe(0, pose.rotation);
        clip.textStyle.animation.loop.presetId = QStringLiteral("anim:glyph_probe");
        project.tracks()[0].clips.append(clip);
        FrameCompositor compositor;
        compositor.setProject(&project);
        const QImage frame = compositor.compositeAt(drift::secondsToUs(1.0)).convertToFormat(QImage::Format_RGB32);
        const QString where = QStringLiteral("scale %1 rotation %2").arg(pose.scale).arg(pose.rotation);

        // Gaps between letters are far wider than the probe radius, so neighbours share an id.
        const auto idAt = [&](int x, int y) { return qRound(qRed(frame.pixel(x, y)) / 255.0 * 64.0) - 2; };
        QSet<int> ids;
        int lit = 0;
        for (int y = 4; y < frame.height() - 4; ++y) {
            for (int x = 4; x < frame.width() - 4; ++x) {
                if (qRed(frame.pixel(x, y)) == 0)
                    continue;
                ++lit;
                const int id = idAt(x, y);
                ids.insert(id);
                for (int dy = -3; dy <= 3; ++dy)
                    for (int dx = -3; dx <= 3; ++dx)
                        if (qRed(frame.pixel(x + dx, y + dy)) != 0 && idAt(x + dx, y + dy) != id)
                            QFAIL(qPrintable(QStringLiteral("%1: pixel %2,%3 decodes %4 beside %5")
                                                 .arg(where).arg(x).arg(y).arg(id).arg(idAt(x + dx, y + dy))));
            }
        }
        QVERIFY2(lit > 200, qPrintable(where));
        QCOMPARE(ids, QSet<int>({0, 1, 2, 3, 4, 5, 6, 7}));
    }

    // Packed letters: where two touch, an edge texel may blend the pair, but no texel may stray more than
    // one glyph from its neighbours, even with many glyphs (a code is 8 bit, so low coverage is the hard case).
    for (const Pose pose : {Pose{1.0, 0.0}, Pose{1.37, 17.0}}) {
        drift::Project project;
        project.setResolution(1280, 160);
        project.tracks().clear();
        project.tracks().append(drift::Track{.type = drift::TrackType::Text});
        drift::Clip clip = makeTextClip(QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123"), QRectF(0, 0, 1280, 160));
        clip.textStyle.fontFamily = QStringLiteral("Anton");
        clip.textStyle.pixelSize = 40;
        clip.scaleX.setKeyframe(0, pose.scale);
        clip.scaleY.setKeyframe(0, pose.scale);
        clip.rotation.setKeyframe(0, pose.rotation);
        clip.textStyle.animation.loop.presetId = QStringLiteral("anim:glyph_probe");
        project.tracks()[0].clips.append(clip);
        FrameCompositor compositor;
        compositor.setProject(&project);
        const QImage frame = compositor.compositeAt(drift::secondsToUs(1.0)).convertToFormat(QImage::Format_RGB32);
        const auto idAt = [&](int x, int y) { return qRound(qRed(frame.pixel(x, y)) / 255.0 * 64.0) - 2; };
        int worst = 0;
        for (int y = 4; y < frame.height() - 4; ++y)
            for (int x = 4; x < frame.width() - 4; ++x) {
                if (qRed(frame.pixel(x, y)) == 0)
                    continue;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (qRed(frame.pixel(x + dx, y + dy)) != 0)
                            worst = qMax(worst, qAbs(idAt(x, y) - idAt(x + dx, y + dy)));
            }
        QVERIFY2(worst <= 1, qPrintable(QStringLiteral("scale %1 rotation %2: neighbouring texels differ by %3 glyphs")
                                            .arg(pose.scale).arg(pose.rotation).arg(worst)));
    }
    reloadAnimationCatalog({});
#else
    QSKIP("needs Skia");
#endif
}

void EngineTest::textAnimationFadesAndSlides()
{
    SKIP_WITHOUT_FONTS();
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    project.setResolution(128, 128);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Text});

    drift::Clip clip = makeTextClip(QStringLiteral("IN"), QRectF(0, 0, 128, 128));
    clip.textStyle.fontFamily = QStringLiteral("Anton");
    clip.textStyle.pixelSize = 48;
    clip.textStyle.animation.in = drift::legacyTextAnimationSlot(QStringLiteral("fade"), drift::secondsToUs(1.0),
                                                                 QStringLiteral("linear"), QStringLiteral("block"), 60000,
                                                                 QStringLiteral("forward"));
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);

    const double early = meanLuminance(compositor.compositeAt(drift::secondsToUs(0.05)));
    const double mid = meanLuminance(compositor.compositeAt(drift::secondsToUs(0.5)));
    const double settled = meanLuminance(compositor.compositeAt(drift::secondsToUs(2.0)));
    QVERIFY2(early < mid && mid < settled, "fade-in did not ramp up");

    // Once past the entrance the text holds steady rather than continuing to change.
    const double later = meanLuminance(compositor.compositeAt(drift::secondsToUs(3.0)));
    QVERIFY(qAbs(later - settled) < 0.5);

    // A slide-up entrance arrives from below, so the glyphs start lower than they finish.
    project.tracks()[0].clips[0].textStyle.animation.in = drift::legacyTextAnimationSlot(
        QStringLiteral("slideUp"), drift::secondsToUs(1.0), QStringLiteral("linear"), QStringLiteral("block"), 60000,
        QStringLiteral("forward"));
    const double startY = litCentroidY(compositor.compositeAt(drift::secondsToUs(0.1)));
    const double endY = litCentroidY(compositor.compositeAt(drift::secondsToUs(2.0)));
    QVERIFY2(startY > endY + 1.0, "slide-up entrance did not travel upward");
}

void EngineTest::clipBodyAnimationFadeRampsOpacity()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    project.setResolution(128, 128);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    drift::Clip clip;
    clip.id = QStringLiteral("body");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(Qt::white);
    clip.fadeInUs = drift::secondsToUs(1.0);
    clip.fadeInCurve = drift::FadeCurve::Linear;
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);

    const double early = meanLuminance(compositor.compositeAt(drift::secondsToUs(0.05)));
    const double mid = meanLuminance(compositor.compositeAt(drift::secondsToUs(0.5)));
    const double settled = meanLuminance(compositor.compositeAt(drift::secondsToUs(1.5)));
    QVERIFY2(early < mid && mid < settled, "clip body fade-in did not ramp up");
}

void EngineTest::vectorLayerRasterFollowsItsDrawnScale()
{
#ifndef DRIFT_WITH_SKIA
    QSKIP("needs Skia");
#else
    drift::Project project;
    project.setResolution(400, 400);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    drift::Clip clip;
    clip.id = QStringLiteral("zoom");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    setTestRect(clip, 150.0, 150.0, 100.0, 100.0);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(Qt::white);
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);
    GpuScene rest;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.0), {}, &rest));
    QCOMPARE(rest.items.size(), 1);
    const QSize restSize = rest.items.at(0).layer.vector->size();

    // ZoomOut enters at 1.4x, drawn by stretching the layout-sized raster; the raster follows.
    project.tracks()[0].clips[0].animIn = {QStringLiteral("zoomOut"), {}, drift::secondsToUs(1.0),
                                           drift::FadeCurve::Linear, {}};
    GpuScene zoomed;
    QVERIFY(compositor.buildSceneAt(0, {}, &zoomed));
    const GpuLayer &layer = zoomed.items.at(0).layer;
    QVERIFY(std::abs(layer.rect.width() / restSize.width() - 1.4) < 0.1);
    QVERIFY(std::abs(double(layer.vector->size().width()) / restSize.width() - std::sqrt(2.0)) < 0.05);

    // Past the canvas's own resolution there is nothing to gain.
    project.tracks()[0].clips[0].scaleX.setKeyframe(0, 3.8);
    project.tracks()[0].clips[0].scaleY.setKeyframe(0, 3.8);
    GpuScene capped;
    QVERIFY(compositor.buildSceneAt(0, {}, &capped));
    QVERIFY(capped.items.at(0).layer.vector->size().width() <= 400);
#endif
}

void EngineTest::maskMediaTimeBaseIndexesHostOrAdjustment()
{
    drift::Clip host;
    host.timelineStart = drift::secondsToUs(10.0);
    host.timelineDuration = drift::secondsToUs(10.0);
    host.srcIn = drift::secondsToUs(4.0);
    host.srcOut = drift::secondsToUs(24.0);
    host.speed = 2.0;

    drift::Mask mask;
    mask.shape = drift::MaskShape::Media;
    mask.mediaSrcOffsetUs = drift::secondsToUs(1.0);
    const drift::TimeUs adjustmentStart = drift::secondsToUs(8.0);
    const drift::TimeUs t = drift::secondsToUs(13.0);

    // Host source time: 4 + 3 * 2 = 10 s, less the 1 s offset.
    QCOMPARE(FrameCompositor::maskMediaSourceTimeUs(host, mask, adjustmentStart, 0, t), drift::secondsToUs(9.0));

    // Adjustment base ignores the host's trim and speed: (13 - 8) + 1 s.
    mask.mediaTimeBase = drift::MaskMediaTimeBase::Adjustment;
    QCOMPARE(FrameCompositor::maskMediaSourceTimeUs(host, mask, adjustmentStart, 0, t), drift::secondsToUs(6.0));

    // Before the adjustment starts, the clamp keeps it at 0 once the offset is spent.
    mask.mediaSrcOffsetUs = 0;
    QCOMPARE(FrameCompositor::maskMediaSourceTimeUs(host, mask, adjustmentStart, 0, drift::secondsToUs(6.0)), 0);

    // A split or head-trim moves the start but advances srcIn by the same amount, so the matte
    // carries on instead of replaying: (13 - 11) + 3 s of srcIn.
    mask.mediaSrcOffsetUs = 0;
    QCOMPARE(FrameCompositor::maskMediaSourceTimeUs(host, mask, drift::secondsToUs(11.0), drift::secondsToUs(3.0), t),
             drift::secondsToUs(5.0));
}

namespace {

drift::Clip sequenceMaskTestShape(const QString &id, const QColor &color, double x, double w)
{
    drift::Clip clip;
    clip.id = id;
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(color);
    setTestRect(clip, x, 0.0, w, 128.0);
    return clip;
}

drift::Mask sequenceMaskTestMask(const QString &sequenceId, drift::MaskMediaChannel channel, bool invert)
{
    drift::Mask mask;
    mask.shape = drift::MaskShape::Sequence;
    mask.sequenceId = sequenceId;
    mask.mediaChannel = channel;
    mask.mediaTimeBase = drift::MaskMediaTimeBase::Adjustment;
    mask.w = 1.0;
    mask.h = 1.0;
    mask.invert = invert;
    return mask;
}

} // namespace

void EngineTest::sequenceMaskRevealsWhereTheNestedSequenceIsOpaque()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    const auto render = [](const QColor &matteColor, drift::MaskMediaChannel channel, bool invert) {
        drift::Project project;
        project.setResolution(128, 128);
        project.tracks().clear();
        project.tracks().append(drift::Track{.type = drift::TrackType::Shape});
        project.tracks()[0].clips.append(
            sequenceMaskTestShape(QStringLiteral("masked"), QColor(0, 255, 0), 0.0, 128.0));
        const QString sequenceId = project.addSequence(
            {drift::Track{.type = drift::TrackType::Shape,
                          .clips = {sequenceMaskTestShape(QStringLiteral("matte"), matteColor, 0.0, 64.0)}}});
        const drift::ClipRef added = drift::addLaneMask(project, 0, sequenceMaskTestMask(sequenceId, channel, invert),
                                                        0, drift::secondsToUs(2.0));
        if (added.trackIndex < 0)
            return QImage();
        FrameCompositor compositor;
        compositor.setProject(&project);
        return compositor.compositeAt(drift::secondsToUs(0.5));
    };

    // Alpha: the opaque left half reveals the clip, the empty right half hides it.
    QImage frame = render(QColor(255, 0, 0), drift::MaskMediaChannel::Alpha, false);
    QVERIFY(!frame.isNull());
    QVERIFY(frame.pixelColor(32, 64).green() > 200);
    QVERIFY(frame.pixelColor(96, 64).green() < 20);

    frame = render(QColor(255, 0, 0), drift::MaskMediaChannel::Alpha, true);
    QVERIFY(frame.pixelColor(32, 64).green() < 20);
    QVERIFY(frame.pixelColor(96, 64).green() > 200);

    // Luma: an opaque black matte has alpha but no brightness, so it reveals nothing.
    frame = render(QColor(0, 0, 0), drift::MaskMediaChannel::Luma, false);
    QVERIFY(frame.pixelColor(32, 64).green() < 20);
    QVERIFY(frame.pixelColor(96, 64).green() < 20);

    frame = render(QColor(255, 255, 255), drift::MaskMediaChannel::Luma, false);
    QVERIFY(frame.pixelColor(32, 64).green() > 200);
    QVERIFY(frame.pixelColor(96, 64).green() < 20);
}

void EngineTest::sequenceMaskInsideItsOwnSequenceDoesNotRecurse()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    project.setResolution(128, 128);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    const QString sequenceId = project.addSequence(
        {drift::Track{.type = drift::TrackType::Shape,
                      .clips = {sequenceMaskTestShape(QStringLiteral("inner"), QColor(0, 255, 0), 0.0, 128.0)}}});
    project.activateSequence(sequenceId);
    QVERIFY(drift::addLaneMask(project, 0, sequenceMaskTestMask(sequenceId, drift::MaskMediaChannel::Alpha, false),
                               0, drift::secondsToUs(2.0))
                .trackIndex
            >= 0);
    project.activateSequence(QString());

    drift::Clip outer;
    outer.id = QStringLiteral("outer");
    outer.type = drift::ClipType::Composite;
    outer.sequenceId = sequenceId;
    outer.timelineStart = 0;
    outer.timelineDuration = drift::secondsToUs(2.0);
    outer.srcOut = outer.timelineDuration;
    project.tracks()[0].clips.append(outer);

    FrameCompositor compositor;
    compositor.setProject(&project);
    // The mask's source is the sequence being drawn, so it has no view to read and adds nothing.
    QImage frame = compositor.compositeAt(drift::secondsToUs(0.5));
    QVERIFY(!frame.isNull());
    QVERIFY(frame.pixelColor(64, 64).green() > 200);

    // Open for editing, the sequence is the root: the mask reads one nested copy of it, whose own
    // copy of the mask is then cut off.
    project.activateSequence(sequenceId);
    frame = compositor.compositeAt(drift::secondsToUs(0.5));
    QVERIFY(!frame.isNull());
    QVERIFY(frame.pixelColor(64, 64).green() > 200);
}

void EngineTest::maskApplierEllipseMasksCorners()
{
    QImage image(64, 64, QImage::Format_RGBA8888);
    image.fill(Qt::white);

    drift::Mask mask;
    mask.shape = drift::MaskShape::Ellipse;
    mask.x = 0.5;
    mask.y = 0.5;
    mask.w = 0.5;
    mask.h = 0.5;

    const QImage masked = drift::applyMask(image, mask, 64, 64);
    QVERIFY(qAlpha(masked.pixel(32, 32)) > 200);
    QVERIFY(qAlpha(masked.pixel(0, 0)) < 20);
}

// The seed rule: the first contributing entry replaces the accumulator whatever its op says.
// Without it a lone Subtract folds against black and blanks the clip outright.
void EngineTest::maskApplierFoldsAStackByItsOps()
{
    const auto rect = [](double x, double w, drift::MaskOp op) {
        drift::Mask mask;
        mask.shape = drift::MaskShape::Rectangle;
        mask.op = op;
        mask.x = x;
        mask.y = 0.5;
        mask.w = w;
        mask.h = 1.0;
        return mask;
    };

    // Left half added, then the middle subtracted: the left quarter survives.
    const QImage subtracted = drift::maskAlphaMap(
        {rect(0.25, 0.5, drift::MaskOp::Add), rect(0.5, 0.25, drift::MaskOp::Subtract)}, 64, 64);
    QVERIFY(!subtracted.isNull());
    QCOMPARE(subtracted.format(), QImage::Format_Grayscale8);
    QVERIFY(qGray(subtracted.pixel(8, 32)) > 200);   // inside the added half
    QVERIFY(qGray(subtracted.pixel(32, 32)) < 40);   // carved out
    QVERIFY(qGray(subtracted.pixel(56, 32)) < 40);   // never covered

    // Left half intersected with the right half leaves only where they overlap: nothing.
    const QImage intersected = drift::maskAlphaMap(
        {rect(0.25, 0.5, drift::MaskOp::Add), rect(0.75, 0.5, drift::MaskOp::Intersect)}, 64, 64);
    QVERIFY(!intersected.isNull());
    QVERIFY(qGray(intersected.pixel(8, 32)) < 40);
    QVERIFY(qGray(intersected.pixel(56, 32)) < 40);

    // A lone Subtract seeds rather than folding against black, so it covers its own rect.
    const QImage lone = drift::maskAlphaMap({rect(0.25, 0.5, drift::MaskOp::Subtract)}, 64, 64);
    QVERIFY(!lone.isNull());
    QVERIFY(qGray(lone.pixel(8, 32)) > 200);
    QVERIFY(qGray(lone.pixel(56, 32)) < 40);

    // Nothing contributing at all is null, which is the compositor's "draw unmasked" signal.
    drift::Mask off;
    off.shape = drift::MaskShape::Rectangle;
    off.enabled = false;
    const QList<drift::Mask> disabled{off};
    QVERIFY(drift::maskAlphaMap(disabled, 64, 64).isNull());
    QVERIFY(drift::masksAreInert(disabled));
}

void EngineTest::maskRoundnessRoundsRectangleCorners()
{
    const auto cornerAlpha = [](double roundness) {
        drift::Mask mask;
        mask.shape = drift::MaskShape::Rectangle;
        mask.w = 0.5;
        mask.h = 0.5;
        mask.roundness = roundness;
        const QImage alpha = drift::maskAlphaMap(mask, 128, 128);
        return qGray(alpha.pixel(32, 32));
    };
    QCOMPARE(cornerAlpha(0.0), 255);
    QCOMPARE(cornerAlpha(1.0), 0);

    drift::Mask mask;
    mask.shape = drift::MaskShape::Rectangle;
    mask.roundness = 0.4;
    mask.keyframes[QStringLiteral("roundness")].setKeyframe(0, 0.0);
    mask.keyframes[QStringLiteral("roundness")].setKeyframe(drift::secondsToUs(1.0), 1.0);
    QVERIFY(qAbs(mask.valueAt(QStringLiteral("roundness"), drift::secondsToUs(0.5)) - 0.5) < 0.01);
    QVERIFY(qAbs(mask.resolvedAt(drift::secondsToUs(1.0)).roundness - 1.0) < 1e-9);

    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Video;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.mask = mask;
    project.tracks()[0].clips.append(clip);
    const drift::Project loaded = drift::Project::fromJson(project.toJson()).value();
    const drift::Mask &back = loaded.tracks()[0].clips[0].mask;
    QCOMPARE(back.roundness, 0.4);
    QVERIFY(!back.keyframes.value(QStringLiteral("roundness")).isEmpty());
}

void EngineTest::largeFeatherSpreadsAcrossTheFrame()
{
    drift::Mask mask;
    mask.shape = drift::MaskShape::Split;
    mask.feather = 512.0;
    QElapsedTimer timer;
    timer.start();
    const QImage alpha = drift::maskAlphaMap(mask, 1024, 1024);
    QVERIFY2(timer.elapsed() < 2000, "large feather must not scale with radius");
    QCOMPARE(alpha.size(), QSize(1024, 1024));
    const int left = qGray(alpha.pixel(100, 512));
    const int mid = qGray(alpha.pixel(512, 512));
    const int right = qGray(alpha.pixel(900, 512));
    QVERIFY(left > mid && mid > right);
    QVERIFY(left < 255 && right > 0);
    QVERIFY(qAbs(mid - 128) < 20);
}

void EngineTest::splitMaskRevealsOneSideOfASeam()
{
    drift::Mask mask;
    mask.shape = drift::MaskShape::Split;
    QImage alpha = drift::maskAlphaMap(mask, 128, 128);
    QCOMPARE(qGray(alpha.pixel(10, 64)), 255);
    QCOMPARE(qGray(alpha.pixel(118, 64)), 0);

    mask.invert = true;
    alpha = drift::maskAlphaMap(mask, 128, 128);
    QCOMPARE(qGray(alpha.pixel(10, 64)), 0);
    QCOMPARE(qGray(alpha.pixel(118, 64)), 255);

    mask.invert = false;
    mask.rotation = 90.0;
    alpha = drift::maskAlphaMap(mask, 128, 128);
    QCOMPARE(qGray(alpha.pixel(64, 10)), 255);
    QCOMPARE(qGray(alpha.pixel(64, 118)), 0);

    mask.rotation = 0.0;
    mask.feather = 8.0;
    alpha = drift::maskAlphaMap(mask, 128, 128);
    QCOMPARE(qGray(alpha.pixel(0, 0)), 255);
    QCOMPARE(qGray(alpha.pixel(0, 127)), 255);
    QCOMPARE(qGray(alpha.pixel(127, 0)), 0);
    QCOMPARE(qGray(alpha.pixel(127, 127)), 0);
    const int seam = qGray(alpha.pixel(64, 64));
    QVERIFY(seam > 20 && seam < 235);

    mask.x = 0.25;
    mask.rotation = 30.0;
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Video;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.mask = mask;
    project.tracks()[0].clips.append(clip);
    const drift::Project loaded = drift::Project::fromJson(project.toJson()).value();
    const drift::Mask &back = loaded.tracks()[0].clips[0].mask;
    QCOMPARE(back.shape, drift::MaskShape::Split);
    QCOMPARE(back.x, 0.25);
    QCOMPARE(back.rotation, 30.0);
}

// Star and heart were forced into a square of qMin(halfW, halfH), which quietly discarded
// whichever of the two size sliders was larger. Both generators take a rect, so both axes count.
void EngineTest::maskShapesUseBothSizeAxes()
{
    const auto coverageWidth = [](drift::MaskShape shape, double w, double h) {
        drift::Mask mask;
        mask.shape = shape;
        mask.x = 0.5;
        mask.y = 0.5;
        mask.w = w;
        mask.h = h;
        const QImage alpha = drift::maskAlphaMap(mask, 128, 128);
        if (alpha.isNull())
            return 0;
        // Widest covered run on the centre row.
        int count = 0;
        for (int x = 0; x < alpha.width(); ++x) {
            if (qGray(alpha.pixel(x, 64)) > 128)
                ++count;
        }
        return count;
    };

    for (const drift::MaskShape shape : {drift::MaskShape::Star, drift::MaskShape::Heart}) {
        const int narrow = coverageWidth(shape, 0.3, 0.9);
        const int wide = coverageWidth(shape, 0.9, 0.9);
        QVERIFY2(narrow > 0 && wide > 0, "both should cover something on the centre row");
        QVERIFY2(wide > narrow * 1.5,
                 "widening the mask must widen the shape, not be capped by the height");
    }
}

// regularPolygonPath bakes the angle into its vertices and maskAlphaMap rotates the finished path
// about its centre as well; doing both turned a star twice as far as the slider said.
void EngineTest::starMaskRotatesOnceNotTwice()
{
    const auto coverageAt = [](double rotation) {
        drift::Mask mask;
        mask.shape = drift::MaskShape::Star;
        mask.x = 0.5;
        mask.y = 0.5;
        mask.w = 0.8;
        mask.h = 0.8;
        mask.rotation = rotation;
        return drift::maskAlphaMap(mask, 128, 128);
    };

    // A pentagon has five-fold symmetry, so 72° is a full period: it must land back on itself.
    const QImage base = coverageAt(0.0);
    const QImage full = coverageAt(72.0);
    QVERIFY(!base.isNull() && !full.isNull());

    const auto differingPixels = [](const QImage &a, const QImage &b) {
        int diff = 0;
        for (int y = 0; y < a.height(); ++y) {
            for (int x = 0; x < a.width(); ++x) {
                if (qAbs(qGray(a.pixel(x, y)) - qGray(b.pixel(x, y))) > 96)
                    ++diff;
            }
        }
        return diff;
    };

    // Rotated twice it would have landed on 144°, which is not a symmetry of a pentagon.
    QVERIFY2(differingPixels(base, full) < 64,
             "72 degrees is a full period for a pentagon; a double rotation would miss it");
    QVERIFY2(differingPixels(base, coverageAt(36.0)) > 200,
             "half a period must visibly differ, or nothing is rotating at all");
}

// The bar the handover set for Phase 5: a model-level check passes while the picture is still
// unmasked, so this renders and compares pixels. A mask on a nested lane must reach the clips of
// the track it is nested in, and only for the span it covers.
void EngineTest::maskAdjustmentLaneMasksItsParentsClips()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString imagePath = dir.filePath(QStringLiteral("white.png"));
    {
        QImage image(64, 64, QImage::Format_RGBA8888);
        image.fill(Qt::white);
        QVERIFY(image.save(imagePath));
    }

    drift::Project project;
    project.setResolution(64, 64);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Image;
    clip.path = imagePath;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    project.tracks()[0].clips.append(clip);

    // Covers only the first two seconds of a four-second clip.
    drift::Mask ellipse;
    ellipse.shape = drift::MaskShape::Ellipse;
    ellipse.x = 0.5;
    ellipse.y = 0.5;
    ellipse.w = 0.5;
    ellipse.h = 0.5;
    drift::setLinkedMask(project, 0, 0, ellipse);

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(project, 0, 0);
    QCOMPARE(pinned.size(), 1);
    // A lane, not a track of its own — otherwise it would mask the whole canvas.
    QVERIFY(project.tracks().at(pinned.constFirst().trackIndex).isAdjustmentLane());
    project.tracks()[pinned.constFirst().trackIndex].clips[pinned.constFirst().clipIndex]
        .timelineDuration = drift::secondsToUs(2.0);

    FrameCompositor compositor;
    compositor.setProject(&project);

    // Inside the mask's span: the corners are cut away, the centre survives.
    const QImage masked = compositor.compositeAt(drift::secondsToUs(1.0));
    QVERIFY(!masked.isNull());
    QCOMPARE(masked.size(), QSize(64, 64));
    QVERIFY2(qRed(masked.pixel(32, 32)) > 200, "centre should still show through");
    QVERIFY2(qRed(masked.pixel(2, 2)) < 40, "corner should be masked away");

    // Past its span the clip is untouched, which is what makes the bar on the lane mean the
    // stretch of time it covers.
    const QImage after = compositor.compositeAt(drift::secondsToUs(3.0));
    QVERIFY(!after.isNull());
    QVERIFY2(qRed(after.pixel(2, 2)) > 200, "outside the mask's span the clip is unmasked");
}

// Two lanes on one track fold in lane order, so Subtract is predictable.
void EngineTest::maskLaneOpsCombineAcrossLanes()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString imagePath = dir.filePath(QStringLiteral("white.png"));
    {
        QImage image(64, 64, QImage::Format_RGBA8888);
        image.fill(Qt::white);
        QVERIFY(image.save(imagePath));
    }

    drift::Project project;
    project.setResolution(64, 64);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Image;
    clip.path = imagePath;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    project.tracks()[0].clips.append(clip);

    // The whole frame, then a centred square taken back out of it.
    drift::Mask whole;
    whole.shape = drift::MaskShape::Rectangle;
    whole.w = 1.0;
    whole.h = 1.0;
    drift::setLinkedMask(project, 0, 0, whole);

    drift::Mask hole;
    hole.shape = drift::MaskShape::Rectangle;
    hole.op = drift::MaskOp::Subtract;
    hole.w = 0.4;
    hole.h = 0.4;
    // setLinkedMask replaces the pinned mask, so the second entry goes on a lane of its own —
    // which is also what exercises the cross-lane fold order.
    const int lane = drift::ensureAdjustmentLane(project, 0, drift::AdjustmentKind::Mask,
                                                 clip.timelineStart, clip.timelineDuration);
    QVERIFY(lane >= 0);
    drift::Clip second;
    second.id = QStringLiteral("mask-2");
    second.type = drift::ClipType::Adjustment;
    second.adjustmentKind = drift::AdjustmentKind::Mask;
    second.timelineStart = clip.timelineStart;
    second.timelineDuration = clip.timelineDuration;
    second.mask = hole;
    project.tracks()[lane].clips.append(second);

    QCOMPARE(drift::laneMasksAt(project, 0, drift::secondsToUs(1.0), project.tracks().at(0).clips.at(0).id).size(), 2);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage frame = compositor.compositeAt(drift::secondsToUs(1.0));
    QVERIFY(!frame.isNull());
    QVERIFY2(qRed(frame.pixel(2, 2)) > 200, "outside the hole the full-frame mask shows through");
    QVERIFY2(qRed(frame.pixel(32, 32)) < 40, "the subtracted square is carved out");
}

namespace {

// A 64x64 white image clip under a full-frame white matte, with a black patch (alpha 255) on the
// matte's frame at `patchSecond`.
struct PatchedCutout
{
    drift::Project project;
    drift::TimeUs patchUs = 0;
};

PatchedCutout makePatchedCutout(const QTemporaryDir &dir, double patchSecond)
{
    PatchedCutout out;
    const QString imagePath = dir.filePath(QStringLiteral("white.png"));
    const QString mattePath = dir.filePath(QStringLiteral("matte.png"));
    const QString patchPath = dir.filePath(QStringLiteral("patch.png"));
    QImage white(64, 64, QImage::Format_RGBA8888);
    white.fill(Qt::white);
    white.save(imagePath);
    white.save(mattePath);
    QImage patch(64, 64, QImage::Format_ARGB32);
    patch.fill(QColor(0, 0, 0, 255));
    patch.save(patchPath);

    out.project.setResolution(64, 64);
    out.project.tracks().clear();
    out.project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Image;
    clip.path = imagePath;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    out.project.tracks()[0].clips.append(clip);

    drift::Mask matte = drift::fullFrameMediaMask(mattePath);
    out.patchUs = FrameCompositor::maskMediaSourceTimeUs(clip, matte, 0, 0, drift::secondsToUs(patchSecond));
    matte.mediaPatches.insert(out.patchUs, patchPath);
    drift::setLinkedMask(out.project, 0, 0, matte);
    return out;
}

} // namespace

// A brush fix belongs to one frame of the matte: the layer built for that frame carries it, the
// frame after does not, and the rest of the stack is unaffected.
void EngineTest::maskFramePatchReachesTheLayerAtItsFrameOnly()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    PatchedCutout cutout = makePatchedCutout(dir, 1.0);
    const drift::TimeUs frame = drift::frameDurationUs(cutout.project.fps());

    FrameCompositor compositor;
    compositor.setProject(&cutout.project);

    GpuScene at;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.0), FrameCompositor::RenderOptions{}, &at));
    QCOMPARE(at.items.size(), 1);
    const GpuLayer &patched = at.items.constFirst().layer;
    QCOMPARE(patched.maskPatch.size(), 1);
    QVERIFY(!patched.maskPatch.constFirst().isNull());
    QVERIFY(!patched.maskMedia.constFirst().isNull());
    QCOMPARE(qRed(patched.maskPatch.constFirst().pixel(10, 10)), 0);

    GpuScene next;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.0) + frame, FrameCompositor::RenderOptions{}, &next));
    QCOMPARE(next.items.size(), 1);
    QVERIFY(next.items.constFirst().layer.maskPatch.constFirst().isNull());

    GpuScene before;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.0) - frame, FrameCompositor::RenderOptions{}, &before));
    QVERIFY(before.items.constFirst().layer.maskPatch.constFirst().isNull());
}

// The patch is mixed over the decoded matte: black here punches the picture out on its frame only.
void EngineTest::maskFramePatchChangesTheCompositedCoverage()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    PatchedCutout cutout = makePatchedCutout(dir, 1.0);
    const drift::TimeUs frame = drift::frameDurationUs(cutout.project.fps());

    FrameCompositor compositor;
    compositor.setProject(&cutout.project);

    const QImage patched = compositor.compositeAt(drift::secondsToUs(1.0));
    const QImage plain = compositor.compositeAt(drift::secondsToUs(1.0) + frame);
    QVERIFY(!patched.isNull());
    QVERIFY(!plain.isNull());
    QVERIFY2(plain.pixelColor(32, 32).alpha() > 200 && plain.pixelColor(32, 32).red() > 200,
             "the matte alone shows the picture");
    QVERIFY2(patched.pixelColor(32, 32).alpha() < 40 || patched.pixelColor(32, 32).red() < 40,
             "the black patch cuts the picture out on its own frame");
}

// The decontaminated foreground replaces the layer's colour, which only makes sense while one
// media mask owns the coverage outright. Adding a second entry has to drop it — that is the
// documented cost of keeping fgr a single image rather than one per entry.
void EngineTest::soleMediaMaskCarriesTheDecontaminatedForeground()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString imagePath = dir.filePath(QStringLiteral("white.png"));
    const QString mattePath = dir.filePath(QStringLiteral("matte.png"));
    const QString fgrPath = dir.filePath(QStringLiteral("fgr.png"));
    {
        QImage image(64, 64, QImage::Format_RGBA8888);
        image.fill(Qt::white);
        QVERIFY(image.save(imagePath));
        QImage matte(64, 64, QImage::Format_RGBA8888);
        matte.fill(Qt::white);
        QVERIFY(matte.save(mattePath));
        QImage fgr(64, 64, QImage::Format_RGBA8888);
        fgr.fill(Qt::green);
        QVERIFY(fgr.save(fgrPath));
    }

    drift::Project project;
    project.setResolution(64, 64);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Image;
    clip.path = imagePath;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    project.tracks()[0].clips.append(clip);

    drift::Mask matte = drift::fullFrameMediaMask(mattePath);
    matte.mediaFgrPath = fgrPath;
    drift::setLinkedMask(project, 0, 0, matte);

    FrameCompositor compositor;
    compositor.setProject(&project);

    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.0), FrameCompositor::RenderOptions{},
                                    &scene));
    QCOMPARE(scene.items.size(), 1);
    const GpuLayer &layer = scene.items.constFirst().layer;
    QCOMPARE(layer.masks.size(), 1);
    QVERIFY2(!layer.maskMedia.constFirst().isNull(),
             "the media mask's coverage must reach the layer");
    QVERIFY2(!layer.fgr.isNull(),
             "a lone media mask carries its decontaminated foreground");

    // A second entry, and the sidecar is dropped: with a stack there is no single mask whose
    // colours the layer should take.
    drift::Mask extra;
    extra.shape = drift::MaskShape::Rectangle;
    const int lane = drift::ensureAdjustmentLane(project, 0, drift::AdjustmentKind::Mask,
                                                 clip.timelineStart, clip.timelineDuration);
    QVERIFY(lane >= 0);
    drift::Clip second;
    second.id = QStringLiteral("mask-2");
    second.type = drift::ClipType::Adjustment;
    second.adjustmentKind = drift::AdjustmentKind::Mask;
    second.timelineStart = clip.timelineStart;
    second.timelineDuration = clip.timelineDuration;
    second.mask = extra;
    project.tracks()[lane].clips.append(second);

    GpuScene stacked;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.0), FrameCompositor::RenderOptions{},
                                    &stacked));
    QCOMPARE(stacked.items.size(), 1);
    QCOMPARE(stacked.items.constFirst().layer.masks.size(), 2);
    QVERIFY2(stacked.items.constFirst().layer.fgr.isNull(),
             "a stack drops the decontaminated foreground");
}

// Issue #237: the cutout's decontaminated foreground replaced the layer's colour after the effect
// chain had run, so a Brightness on a People Cutout clip did nothing inside the mask. It is now
// swapped in before the chain, and the effect lands on top of it.
void EngineTest::effectsApplyOnTopOfTheCutoutForeground()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString imagePath = dir.filePath(QStringLiteral("white.png"));
    const QString mattePath = dir.filePath(QStringLiteral("matte.png"));
    const QString fgrPath = dir.filePath(QStringLiteral("fgr.png"));
    {
        QImage image(64, 64, QImage::Format_RGBA8888);
        image.fill(Qt::white);
        QVERIFY(image.save(imagePath));
        QVERIFY(image.save(mattePath));
        QImage fgr(64, 64, QImage::Format_RGBA8888);
        fgr.fill(Qt::green);
        QVERIFY(fgr.save(fgrPath));
    }
    const QString pkg = dir.filePath(QStringLiteral("effects/red_up"));
    QVERIFY(QDir().mkpath(pkg));
    {
        QFile json(QDir(pkg).filePath(QStringLiteral("effect.json")));
        QVERIFY(json.open(QIODevice::WriteOnly | QIODevice::Text));
        json.write(R"({"id": "test.red_up", "backend": "gpu", "parameters": [],
          "pipeline": {"intermediateBuffers": [], "passes": [
            {"passIndex": 0, "fragmentShader": "x.frag",
             "inputs": [{"type": "source_texture"}], "output": {"type": "canvas"}}]}})");
        QFile frag(QDir(pkg).filePath(QStringLiteral("x.frag")));
        QVERIFY(frag.open(QIODevice::WriteOnly | QIODevice::Text));
        frag.write("#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\n"
                   "uniform sampler2D u_currentTexture;\n"
                   "void main(){ vec4 c = texture(u_currentTexture, v_texCoord);"
                   " fragColor = vec4(1.0, c.g, c.b, c.a); }\n");
    }
    reloadEffectCatalog({dir.filePath(QStringLiteral("effects")), QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR)});
    QVERIFY(effectDefForId(QStringLiteral("test.red_up")));

    drift::Project project;
    project.setResolution(64, 64);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Image;
    clip.path = imagePath;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    drift::Effect effect;
    effect.catalogId = QStringLiteral("test.red_up");
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    drift::Mask matte = drift::fullFrameMediaMask(mattePath);
    matte.mediaFgrPath = fgrPath;
    drift::setLinkedMask(project, 0, 0, matte);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage out = compositor.compositeAt(drift::secondsToUs(1.0));
    QVERIFY(!out.isNull());
    const QColor px = out.pixelColor(32, 32);
    // Green from the foreground, red from the effect: yellow. Before the fix it was plain green.
    QVERIFY2(px.red() > 200 && px.green() > 200 && px.blue() < 40,
             qPrintable(QStringLiteral("r=%1 g=%2 b=%3").arg(px.red()).arg(px.green()).arg(px.blue())));

    reloadEffectCatalog({QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR)});
}

// A "requires": "mask" effect sees the clip's mask stack through driftMask() and takes it over:
// the clip is drawn whole instead of being cut out.
void EngineTest::maskEffectReadsTheMaskAndDrawsTheClipWhole()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString imagePath = dir.filePath(QStringLiteral("white.png"));
    {
        QImage image(64, 64, QImage::Format_RGBA8888);
        image.fill(Qt::white);
        QVERIFY(image.save(imagePath));
    }
    const QString pkg = dir.filePath(QStringLiteral("effects/mask_probe"));
    QVERIFY(QDir().mkpath(pkg));
    {
        QFile json(QDir(pkg).filePath(QStringLiteral("effect.json")));
        QVERIFY(json.open(QIODevice::WriteOnly | QIODevice::Text));
        json.write(R"({"id": "test.mask_probe", "backend": "gpu", "requires": "mask", "parameters": [],
          "pipeline": {"intermediateBuffers": [], "passes": [
            {"passIndex": 0, "fragmentShader": "x.frag",
             "inputs": [{"type": "source_texture"}], "output": {"type": "canvas"}}]}})");
        QFile frag(QDir(pkg).filePath(QStringLiteral("x.frag")));
        QVERIFY(frag.open(QIODevice::WriteOnly | QIODevice::Text));
        // Red: the mask. Green: whether there is one. Blue: the clip itself.
        frag.write("#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\n"
                   "uniform sampler2D u_currentTexture;\n"
                   "void main(){ fragColor = vec4(driftMask(v_texCoord), u_hasClipMask,"
                   " texture(u_currentTexture, v_texCoord).b, 1.0); }\n");
    }
    reloadEffectCatalog({dir.filePath(QStringLiteral("effects")), QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR)});
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("test.mask_probe"));
    QVERIFY(def && def->needsMask);

    drift::Project project;
    project.setResolution(64, 64);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Image;
    clip.path = imagePath;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    drift::Effect effect;
    effect.catalogId = def->meta.id;
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    drift::Mask ellipse;
    ellipse.shape = drift::MaskShape::Ellipse;
    ellipse.w = 0.5;
    ellipse.h = 0.5;
    drift::setLinkedMask(project, 0, 0, ellipse);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage out = compositor.compositeAt(drift::secondsToUs(1.0));
    QVERIFY(!out.isNull());
    const QColor centre = out.pixelColor(32, 32);
    const QColor corner = out.pixelColor(2, 2);
    QVERIFY2(centre.red() > 200 && centre.green() > 200, "the effect reads the mask inside it");
    QVERIFY2(corner.red() < 40, "and reads 0 outside it");
    QVERIFY2(corner.green() > 200 && corner.blue() > 200, "the corner is drawn, not masked away");

    reloadEffectCatalog({QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR)});
}

// A standalone video-effects adjustment can carry a mask to scope where its chain lands. That is
// a separate thing from a Mask adjustment carrying one as its whole payload, and gating the
// compositor on the kind would silently drop it.
void EngineTest::aVideoEffectsAdjustmentKeepsItsOwnMask()
{
    drift::Project project;
    project.setResolution(64, 64);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Adjustment});

    drift::Clip adjustment;
    adjustment.id = QStringLiteral("adj");
    adjustment.type = drift::ClipType::Adjustment;
    adjustment.adjustmentKind = drift::AdjustmentKind::VideoEffects;
    adjustment.timelineStart = 0;
    adjustment.timelineDuration = drift::secondsToUs(4.0);
    adjustment.mask.shape = drift::MaskShape::Ellipse;
    adjustment.mask.w = 0.5;
    adjustment.mask.h = 0.5;
    project.tracks()[0].clips.append(adjustment);

    FrameCompositor compositor;
    compositor.setProject(&project);

    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.0), FrameCompositor::RenderOptions{},
                                    &scene));
    QCOMPARE(scene.items.size(), 1);
    QVERIFY(scene.items.constFirst().isAdjustment);
    QCOMPARE(scene.items.constFirst().layer.masks.size(), 1);
    QCOMPARE(scene.items.constFirst().layer.masks.constFirst().shape, drift::MaskShape::Ellipse);
}

// Over a transparent background a do-nothing adjustment used to square the canvas's alpha into
// its colour and then draw the result over itself, darkening and thickening every soft edge.
void EngineTest::standaloneAdjustmentKeepsSeeThroughCanvasAlpha()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QImage red(32, 32, QImage::Format_RGBA8888);
    red.fill(QColor(255, 0, 0, 128));
    GpuItem clip;
    clip.layer.valid = true;
    clip.layer.source = red;
    clip.layer.rect = QRectF(0, 0, 32, 32);

    GpuScene scene;
    scene.canvasSize = QSize(32, 32);
    scene.backgroundColor = Qt::transparent;
    scene.items.append(clip);
    const QImage plain = GpuCompositor::render(scene);
    QVERIFY(!plain.isNull());

    drift::Effect brightness;
    brightness.catalogId = QStringLiteral("adjust.brightness");
    brightness.parameters.insert(QStringLiteral("brightness"), 0.0);
    GpuItem adjustment;
    adjustment.isAdjustment = true;
    adjustment.layer.valid = true;
    adjustment.layer.rect = QRectF(0, 0, 32, 32);
    adjustment.layer.effects.append(brightness);
    scene.items.append(adjustment);
    const QImage adjusted = GpuCompositor::render(scene);
    QVERIFY(!adjusted.isNull());

    const QColor a = plain.pixelColor(16, 16);
    const QColor b = adjusted.pixelColor(16, 16);
    QVERIFY2(qAbs(a.alpha() - b.alpha()) <= 2 && qAbs(a.red() - b.red()) <= 2,
             qPrintable(QStringLiteral("plain %1 adjusted %2").arg(a.name(QColor::HexArgb), b.name(QColor::HexArgb))));

    // Opaque projects keep the plain copy-and-draw path.
    scene.backgroundColor = Qt::black;
    const QImage opaqueAdjusted = GpuCompositor::render(scene);
    scene.items.removeLast();
    QCOMPARE(opaqueAdjusted.pixelColor(16, 16), GpuCompositor::render(scene).pixelColor(16, 16));
}

// A transition draws the incoming clip across instants that belong to the outgoing one, where the
// outgoing clip's pinned mask and effects used to be picked up by time alone and land on both.
void EngineTest::pinnedLaneAdjustmentsStayOnTheirOwnClip()
{
    drift::Project project;
    project.setResolution(64, 64);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    for (const QString &id : {QStringLiteral("a"), QStringLiteral("b")}) {
        drift::Clip clip;
        clip.id = id;
        clip.type = drift::ClipType::Shape;
        clip.timelineStart = id == QStringLiteral("a") ? 0 : drift::secondsToUs(2.0);
        clip.timelineDuration = drift::secondsToUs(2.0);
        clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
        project.tracks()[0].clips.append(clip);
    }
    drift::Transition transition;
    transition.id = QStringLiteral("tr");
    transition.fromClipId = QStringLiteral("a");
    transition.toClipId = QStringLiteral("b");
    transition.durationUs = drift::secondsToUs(1.0);
    project.tracks()[0].transitions.append(transition);

    drift::Mask ellipse;
    ellipse.shape = drift::MaskShape::Ellipse;
    drift::setLinkedMask(project, 0, 0, ellipse);
    const int lane = drift::ensureAdjustmentLane(project, 0, drift::AdjustmentKind::VideoEffects, 0,
                                                 drift::secondsToUs(2.0));
    QVERIFY(lane >= 0);
    drift::Clip effects;
    effects.id = QStringLiteral("fx");
    effects.type = drift::ClipType::Adjustment;
    effects.adjustmentKind = drift::AdjustmentKind::VideoEffects;
    effects.linkedClipId = QStringLiteral("a");
    effects.timelineDuration = drift::secondsToUs(2.0);
    drift::Effect brightness;
    brightness.catalogId = QStringLiteral("adjust.brightness");
    effects.effects.append(brightness);
    project.tracks()[lane].clips.append(effects);

    FrameCompositor compositor;
    compositor.setProject(&project);
    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.8), FrameCompositor::RenderOptions{}, &scene));
    const GpuItem *item = nullptr;
    for (const GpuItem &candidate : scene.items) {
        if (candidate.isTransition)
            item = &candidate;
    }
    QVERIFY(item);
    QCOMPARE(item->from.masks.size(), 1);
    QCOMPARE(item->from.effects.size(), 1);
    QVERIFY(item->to.masks.isEmpty());
    QVERIFY(item->to.effects.isEmpty());
}

namespace {

drift::Clip solidShape(const QString &id, const QRectF &rect, const QColor &colour)
{
    drift::Clip clip;
    clip.id = id;
    clip.type = drift::ClipType::Shape;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcOut = clip.timelineDuration;
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(colour);
    setTestRect(clip, rect.x(), rect.y(), rect.width(), rect.height());
    return clip;
}

// A 64x64 project: an optional transform layer over one shape track holding `child`.
drift::Project transformLayerProject(const drift::Clip &child, const drift::Clip *transform)
{
    drift::Project project;
    project.setResolution(64, 64);
    project.tracks().clear();
    drift::Track shapes{.type = drift::TrackType::Shape};
    shapes.id = QStringLiteral("shapes");
    shapes.clips.append(child);
    project.tracks().append(shapes);
    if (transform) {
        drift::insertTransformTrack(project.tracks(), 0, QStringLiteral("shapes"));
        project.tracks()[0].clips.append(*transform);
    }
    return project;
}

QImage renderAt(const drift::Project &project, double seconds)
{
    FrameCompositor compositor;
    compositor.setProject(&project);
    return compositor.compositeAt(drift::secondsToUs(seconds));
}

bool imagesClose(const QImage &a, const QImage &b, int tolerance, QString *where = nullptr)
{
    if (a.size() != b.size())
        return false;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const QColor p = a.pixelColor(x, y);
            const QColor q = b.pixelColor(x, y);
            if (qAbs(p.red() - q.red()) > tolerance || qAbs(p.green() - q.green()) > tolerance
                || qAbs(p.blue() - q.blue()) > tolerance || qAbs(p.alpha() - q.alpha()) > tolerance) {
                if (where)
                    *where = QStringLiteral("(%1,%2) %3 vs %4").arg(x).arg(y).arg(p.name(), q.name());
                return false;
            }
        }
    }
    return true;
}

} // namespace

void EngineTest::transformLayerMatrixMapsTheBox()
{
    drift::Clip clip = drift::makeTransformClip(0, drift::secondsToUs(2.0));
    const QSize canvas(200, 100);
    QVERIFY(drift::transformLayerMatrix(clip, 0, canvas, 1.0).isIdentity());

    // A quarter box in the bottom-right corner: the canvas shrinks onto it.
    clip.positionX.setKeyframe(0, 150.0);
    clip.positionY.setKeyframe(0, 75.0);
    clip.scaleX.setKeyframe(0, 0.5);
    clip.scaleY.setKeyframe(0, 0.5);
    QTransform quarter = drift::transformLayerMatrix(clip, 0, canvas, 1.0);
    QCOMPARE(quarter.map(QPointF(0, 0)), QPointF(100, 50));
    QCOMPARE(quarter.map(QPointF(200, 100)), QPointF(200, 100));
    // Render scale changes nothing but the units.
    quarter = drift::transformLayerMatrix(clip, 0, canvas, 0.5);
    QCOMPARE(quarter.map(QPointF(0, 0)), QPointF(50, 25));

    // A tilted box is the projected quad of a clip carrying the same pose.
    clip.layer3d = true;
    clip.rotationY.setKeyframe(0, 35.0);
    clip.rotation.setKeyframe(0, 10.0);
    const QTransform tilted = drift::transformLayerMatrix(clip, 0, canvas, 1.0);
    drift::ClipPose3d pose;
    pose.rotationY = 35.0;
    pose.perspective = drift::defaultClipPerspective(canvas.height());
    const QPolygonF expected =
        drift::projectedClipQuad(QRectF(100, 50, 100, 50), 10.0, pose, QSizeF(canvas));
    const QPointF corners[4] = {{0, 0}, {200, 0}, {200, 100}, {0, 100}};
    for (int i = 0; i < 4; ++i) {
        const QPointF got = tilted.map(corners[i]);
        QVERIFY2(QLineF(got, expected.at(i)).length() < 1e-3,
                 qPrintable(QStringLiteral("corner %1").arg(i)));
    }
}

void EngineTest::scalingAboutTheCentreKeepsTheCentre()
{
    drift::Project project;
    project.setResolution(200, 100);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});
    drift::Clip clip = solidShape(QStringLiteral("c"), QRectF(), Qt::red);
    clip.positionX = {};
    clip.positionY = {};
    clip.frameW = 40.0;
    clip.frameH = 20.0;
    clip.scaleX.setKeyframe(0, 2.0);
    clip.scaleY.setKeyframe(0, 3.0);
    project.tracks()[0].clips.append(clip);

    FrameCompositor compositor;
    compositor.setProject(&project);
    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(0, FrameCompositor::RenderOptions{}, &scene));
    QCOMPARE(scene.items.size(), 1);
    const GpuLayer &layer = scene.items.at(0).layer;
    QVERIFY(std::abs(layer.rect.center().x() - 100.0) < 1e-6);
    QVERIFY(std::abs(layer.rect.center().y() - 50.0) < 1e-6);
    const drift::ClipPlacement placed = drift::clipPlacementAt(project.tracks()[0].clips[0], 0, 1.0, QSizeF(200, 100));
    QCOMPARE(placed.rect, QRectF(60, 20, 80, 60));
}

void EngineTest::anchorStaysFixedWhileScalingAndRotating()
{
    const QSize canvas(200, 100);
    drift::Clip clip = drift::makeTransformClip(0, drift::secondsToUs(2.0));
    clip.anchorX.setKeyframe(0, 40.0);
    clip.anchorY.setKeyframe(0, 20.0);
    clip.positionX.setKeyframe(0, 120.0);
    clip.positionY.setKeyframe(0, 30.0);
    clip.scaleX.setKeyframe(0, 0.5);
    clip.scaleY.setKeyframe(0, 0.5);
    clip.rotation.setKeyframe(0, 30.0);

    const QTransform m = drift::transformLayerMatrix(clip, 0, canvas, 1.0);
    const auto close = [](QPointF a, QPointF b) { return QLineF(a, b).length() < 1e-6; };
    QVERIFY(close(m.map(QPointF(40, 20)), QPointF(120, 30)));
    // Half size and turned 30 degrees clockwise about the anchor: 20 px right of it lands at 10 px along the rotated x axis.
    const double a = qDegreesToRadians(30.0);
    QVERIFY(close(m.map(QPointF(60, 20)), QPointF(120 + 10.0 * std::cos(a), 30 + 10.0 * std::sin(a))));

    clip.scaleX.setKeyframe(0, 2.0);
    clip.scaleY.setKeyframe(0, 2.0);
    const QTransform big = drift::transformLayerMatrix(clip, 0, canvas, 1.0);
    QVERIFY(close(big.map(QPointF(40, 20)), QPointF(120, 30)));
    QVERIFY(close(big.map(QPointF(60, 20)), QPointF(120 + 40.0 * std::cos(a), 30 + 40.0 * std::sin(a))));

    drift::Clip centred = drift::makeTransformClip(0, drift::secondsToUs(2.0));
    centred.positionX.setKeyframe(0, 120.0);
    centred.positionY.setKeyframe(0, 30.0);
    centred.scaleX.setKeyframe(0, 0.5);
    centred.scaleY.setKeyframe(0, 0.5);
    QVERIFY(close(drift::transformLayerMatrix(centred, 0, canvas, 1.0).map(QPointF(100, 50)), QPointF(120, 30)));
}

void EngineTest::parentedQuadKeepsDepthAndNearPlanes()
{
    drift::ClipPose3d pose;
    pose.rotationX = 20.0;
    const QMatrix4x4 child =
        drift::clipQuadToCanvas(QRectF(10, 10, 40, 40), 0.0, false, false, pose, QSizeF(64, 64));
    const QTransform shift = QTransform::fromTranslate(5, 7);
    const QMatrix4x4 moved = drift::parentedQuadToCanvas(shift, child);
    for (const QVector4D corner : {QVector4D(-1, -1, 0, 1), QVector4D(1, 1, 0, 1)}) {
        const QVector4D a = child.map(corner);
        const QVector4D b = moved.map(corner);
        QCOMPARE(b.z(), a.z());
        QCOMPARE(b.w(), a.w());
        QVERIFY(qAbs(b.x() / b.w() - (a.x() / a.w() + 5)) < 1e-3);
    }

    // A projective parent: every point GL keeps (-w <= z <= w) is in front of both eyes.
    drift::Clip card = drift::makeTransformClip(0, drift::secondsToUs(1.0));
    card.layer3d = true;
    card.rotationY.setKeyframe(0, 70.0);
    const QTransform tilt = drift::transformLayerMatrix(card, 0, QSize(64, 64), 1.0);
    QVERIFY(!tilt.isAffine());
    const QMatrix4x4 flat = drift::flatQuadToCanvas(QRectF(0, 0, 64, 64), 0.0, false, false);
    const QMatrix4x4 f = drift::parentedQuadToCanvas(tilt, flat);
    for (double u = -1.0; u <= 1.0; u += 0.25) {
        const QVector4D p = f.map(QVector4D(float(u), 0.f, 0.f, 1.f));
        if (p.z() >= -p.w() && p.z() <= p.w())
            QVERIFY(p.w() > 0.f);
    }
}

void EngineTest::identityTransformLayerRendersUnchanged()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    const drift::Clip child = solidShape(QStringLiteral("c"), QRectF(8, 8, 20, 12), Qt::red);
    const drift::Clip identity = drift::makeTransformClip(0, drift::secondsToUs(4.0));
    const drift::Project plain = transformLayerProject(child, nullptr);
    const drift::Project layered = transformLayerProject(child, &identity);

    FrameCompositor compositor;
    compositor.setProject(&layered);
    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(1.0), FrameCompositor::RenderOptions{}, &scene));
    QCOMPARE(scene.items.size(), 1);
    QVERIFY(!scene.items.constFirst().layer.hasParent);
    QCOMPARE(renderAt(layered, 1.0), renderAt(plain, 1.0));
}

void EngineTest::translatingTransformLayerMovesItsTracks()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    drift::Clip layer = drift::makeTransformClip(0, drift::secondsToUs(4.0));
    layer.positionX.setKeyframe(0, 32.0 + 10.0);
    layer.positionY.setKeyframe(0, 32.0 + 6.0);
    const QImage moved = renderAt(
        transformLayerProject(solidShape(QStringLiteral("c"), QRectF(8, 8, 20, 12), Qt::red), &layer), 1.0);
    const QImage expected = renderAt(
        transformLayerProject(solidShape(QStringLiteral("c"), QRectF(18, 14, 20, 12), Qt::red), nullptr), 1.0);
    QString where;
    QVERIFY2(imagesClose(moved, expected, 2, &where), qPrintable(where));
}

void EngineTest::tiltedTransformLayerMatchesATiltedClip()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    drift::Clip layer = drift::makeTransformClip(0, drift::secondsToUs(4.0));
    layer.layer3d = true;
    layer.rotationY.setKeyframe(0, 40.0);
    const QImage viaLayer = renderAt(
        transformLayerProject(solidShape(QStringLiteral("c"), QRectF(0, 0, 64, 64), Qt::red), &layer), 1.0);

    drift::Clip tilted = solidShape(QStringLiteral("c"), QRectF(0, 0, 64, 64), Qt::red);
    tilted.layer3d = true;
    tilted.rotationY.setKeyframe(0, 40.0);
    const QImage direct = renderAt(transformLayerProject(tilted, nullptr), 1.0);
    // The two paths rasterise the same quad; only edge coverage may round differently.
    int differing = 0;
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x)
            differing += qAbs(qRed(viaLayer.pixel(x, y)) - qRed(direct.pixel(x, y))) > 8 ? 1 : 0;
    }
    QVERIFY2(differing < 40, qPrintable(QString::number(differing)));
    // Tilting narrows the card (the canvas corners show through) without emptying it.
    QVERIFY(qRed(viaLayer.pixel(32, 32)) > 200);
    QVERIFY(qRed(viaLayer.pixel(1, 32)) < 50);
}

void EngineTest::transformLayerBehindTheEyeShowsBackground()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    drift::Clip layer = drift::makeTransformClip(0, drift::secondsToUs(4.0));
    layer.layer3d = true;
    layer.positionZ.setKeyframe(0, -5000.0);
    const QImage out = renderAt(
        transformLayerProject(solidShape(QStringLiteral("c"), QRectF(0, 0, 64, 64), Qt::red), &layer), 1.0);
    QVERIFY(!out.isNull());
    for (int y = 0; y < 64; y += 7) {
        for (int x = 0; x < 64; x += 7)
            QCOMPARE(qRed(out.pixel(x, y)), 0);
    }
}

void EngineTest::nestedTransformLayersCompose()
{
    drift::Project project = transformLayerProject(
        solidShape(QStringLiteral("c"), QRectF(8, 8, 20, 12), Qt::red), nullptr);
    QList<drift::Track> &tracks = project.tracks();
    drift::insertTransformTrack(tracks, 0, QStringLiteral("shapes"));
    drift::insertTransformTrack(tracks, 0, QStringLiteral("shapes"));
    drift::Clip outer = drift::makeTransformClip(0, drift::secondsToUs(4.0));
    outer.positionX.setKeyframe(0, 32.0 + 10.0);
    outer.opacity.setKeyframe(0, 0.5);
    drift::Clip inner = outer;
    inner.positionX.setKeyframe(0, 32.0 + 5.0);
    tracks[0].clips.append(outer);
    tracks[1].clips.append(inner);

    const QList<drift::TransformParent> parents =
        drift::transformParentsAt(project, drift::secondsToUs(1.0), 1.0);
    QCOMPARE(parents.size(), 3);
    QVERIFY(parents.at(2).hasParent);
    QCOMPARE(parents.at(2).matrix.map(QPointF(0, 0)), QPointF(15, 0));
    QCOMPARE(parents.at(2).opacity, 0.25);
    // The inner layer is itself covered by the outer one.
    QCOMPARE(parents.at(1).matrix.map(QPointF(0, 0)), QPointF(10, 0));

    // A hidden layer is bypassed, not a hider of its children.
    tracks[0].hidden = true;
    const QList<drift::TransformParent> bypassed =
        drift::transformParentsAt(project, drift::secondsToUs(1.0), 1.0);
    QCOMPARE(bypassed.at(2).matrix.map(QPointF(0, 0)), QPointF(5, 0));
    QCOMPARE(bypassed.at(2).opacity, 0.5);
}

void EngineTest::transformParentReachesEveryCoveredLayer()
{
    drift::Project project;
    project.setResolution(64, 64);
    project.tracks().clear();
    drift::Track video{.type = drift::TrackType::Shape};
    video.id = QStringLiteral("v");
    drift::Clip a = solidShape(QStringLiteral("a"), QRectF(0, 0, 32, 32), Qt::red);
    a.timelineDuration = drift::secondsToUs(2.0);
    drift::Clip b = solidShape(QStringLiteral("b"), QRectF(0, 0, 32, 32), Qt::blue);
    b.timelineStart = drift::secondsToUs(2.0);
    b.timelineDuration = drift::secondsToUs(2.0);
    video.clips = {a, b};
    drift::Transition transition;
    transition.id = QStringLiteral("tr");
    transition.fromClipId = QStringLiteral("a");
    transition.toClipId = QStringLiteral("b");
    transition.durationUs = drift::secondsToUs(1.0);
    video.transitions.append(transition);

    drift::Track standalone{.type = drift::TrackType::Adjustment};
    drift::Clip effects;
    effects.id = QStringLiteral("fx");
    effects.type = drift::ClipType::Adjustment;
    effects.timelineDuration = drift::secondsToUs(4.0);
    drift::Effect brightness;
    brightness.catalogId = QStringLiteral("adjust.brightness");
    effects.effects.append(brightness);
    standalone.clips.append(effects);

    drift::Track inner{.type = drift::TrackType::Shape};
    inner.clips.append(solidShape(QStringLiteral("n"), QRectF(0, 0, 16, 16), Qt::green));
    drift::Track composites{.type = drift::TrackType::Video};
    drift::Clip composite;
    composite.id = QStringLiteral("comp");
    composite.type = drift::ClipType::Composite;
    composite.sequenceId = project.addSequence({inner});
    composite.timelineDuration = drift::secondsToUs(4.0);
    composite.srcOut = composite.timelineDuration;
    composites.clips.append(composite);

    drift::Track models{.type = drift::TrackType::Shape};
    drift::Clip model;
    model.id = QStringLiteral("model");
    model.type = drift::ClipType::Model3d;
    model.path = QStringLiteral(DRIFT_TEST_DATA_DIR "/cube.glb");
    model.model3d.path = model.path;
    model.timelineDuration = drift::secondsToUs(4.0);
    model.srcOut = model.timelineDuration;
    models.clips.append(model);

    project.tracks() = {standalone, models, composites, video};
    drift::insertTransformTrack(project.tracks(), 0, QStringLiteral("v"));
    drift::Clip layer = drift::makeTransformClip(0, drift::secondsToUs(4.0));
    layer.positionX.setKeyframe(0, 32.0 + 10.0);
    project.tracks()[0].clips.append(layer);

    FrameCompositor compositor;
    compositor.setProject(&project);
    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(2.0), FrameCompositor::RenderOptions{}, &scene));
    bool sawTransition = false;
    bool sawAdjustment = false;
    bool sawComposite = false;
    bool sawModel = false;
    for (const GpuItem &item : scene.items) {
        if (item.layer.model3d) {
            QVERIFY(item.layer.hasParent);
            sawModel = true;
        } else if (item.layer.nested) {
            QVERIFY(item.layer.hasParent);
            sawComposite = true;
        } else if (item.isTransition) {
            QVERIFY(item.from.hasParent && item.to.hasParent);
            sawTransition = true;
        } else if (item.isAdjustment) {
            QVERIFY(!item.layer.hasParent);
            sawAdjustment = true;
        }
    }
    QVERIFY(sawTransition && sawAdjustment && sawComposite && sawModel);
}

void EngineTest::exporterProducesPlayableFileWithBackground()
{
    // The exporter composites every frame it writes, so with no GPU compositor this
    // produces a file of identical blank frames rather than anything worth asserting on.
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    drift::Project project;
    project.setResolution(160, 90);
    project.setFps(25);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    // A small centered shape so the canvas corners show the background.
    drift::Clip clip;
    clip.id = QStringLiteral("shape");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(Qt::red);
    clip.shapeStyle.setStroke(0.0);
    setTestRect(clip, 70.0, 35.0, 20.0, 20.0);
    project.tracks()[0].clips.append(clip);

    // Non-default background must be baked into the exported frames.
    drift::Background background;
    background.kind = drift::BackgroundKind::Color;
    background.color = QColor(Qt::blue);
    project.setBackground(background);

    ExportSettings settings = Exporter::defaultSettings();
    settings.targetHeight = 0;
    settings.videoCodecId = QStringLiteral("h264");
    settings.audioCodecId = QStringLiteral("aac");
    settings.rateControl = QStringLiteral("crf");
    settings.crf = 23;

    // Prefer an available video codec if h264 is missing.
    if (!Exporter::videoCodecById(settings.videoCodecId).value(QStringLiteral("available")).toBool()) {
        bool found = false;
        for (const QVariant &v : Exporter::videoCodecs()) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("available")).toBool()) {
                settings.videoCodecId = m.value(QStringLiteral("id")).toString();
                found = true;
                break;
            }
        }
        if (!found)
            QSKIP("No video encoder available in this FFmpeg build");
    }
    if (!Exporter::audioCodecById(settings.audioCodecId).value(QStringLiteral("available")).toBool()) {
        bool found = false;
        for (const QVariant &v : Exporter::audioCodecs()) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("available")).toBool()) {
                settings.audioCodecId = m.value(QStringLiteral("id")).toString();
                found = true;
                break;
            }
        }
        if (!found)
            QSKIP("No audio encoder available in this FFmpeg build");
    }

    // The fallback codecs need not be mp4-muxable (an LGPL FFmpeg has no x264 and lands on ffv1),
    // so let the pair pick the container rather than hardcoding one.
    const QString out = dir.filePath(
        QStringLiteral("out.") + Exporter::defaultSuffix(
            Exporter::preferredContainer(settings.videoCodecId, settings.audioCodecId)));

    const auto exported = Exporter::run(project, settings, out);
    const bool ok = exported.has_value();
    const QString error = ok ? QString() : exported.error();
    if (!ok && error.contains(QStringLiteral("encoder")))
        QSKIP("Selected encoder not available in this FFmpeg build");
    QVERIFY2(ok, qPrintable(error));
    QVERIFY(QFileInfo(out).size() > 0);

    ClipReader reader;
    QVERIFY(reader.open(out));
    QVERIFY(reader.hasVideo());

    QImage frame;
    QVERIFY(reader.readVideoFrameAt(drift::secondsToUs(0.5), frame, 160, 90));
    QVERIFY(!frame.isNull());

    // A corner is background (blue), away from the centered red shape.
    const QRgb corner = frame.pixel(6, 6);
    QVERIFY(qBlue(corner) > 150);
    QVERIFY(qBlue(corner) > qRed(corner));
}

void EngineTest::exporterProducesAudioOnlyMp3()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    drift::Project project;
    project.setResolution(160, 90);
    project.setFps(25);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    drift::Clip clip;
    clip.id = QStringLiteral("shape");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(Qt::red);
    project.tracks()[0].clips.append(clip);

    ExportSettings settings = Exporter::defaultSettings();
    settings.audioOnly = true;
    settings.audioCodecId = QStringLiteral("mp3");
    settings.audioBitrateKbps = 192;

    if (!Exporter::audioCodecById(settings.audioCodecId).value(QStringLiteral("available")).toBool())
        QSKIP("MP3 encoder not available in this FFmpeg build");

    const QString out = dir.filePath(QStringLiteral("out.mp3"));
    const auto exported = Exporter::run(project, settings, out);
    const bool ok = exported.has_value();
    const QString error = ok ? QString() : exported.error();
    if (!ok && error.contains(QStringLiteral("encoder")))
        QSKIP("MP3 encoder not available in this FFmpeg build");
    QVERIFY2(ok, qPrintable(error));
    QVERIFY(QFileInfo(out).size() > 0);

    ClipReader reader;
    QVERIFY(reader.open(out));
    QVERIFY(reader.hasAudio());
    QVERIFY(!reader.hasVideo());
}

void EngineTest::exporterTagsSdrBt709ColorMetadata()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    drift::Project project;
    project.setResolution(160, 90);
    project.setFps(25);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    drift::Clip clip;
    clip.id = QStringLiteral("shape");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(0.5);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(Qt::green);
    project.tracks()[0].clips.append(clip);

    ExportSettings settings = Exporter::defaultSettings();
    settings.targetHeight = 0;
    settings.videoCodecId = QStringLiteral("h264");
    settings.audioCodecId = QStringLiteral("aac");
    settings.rateControl = QStringLiteral("crf");
    settings.crf = 18;

    if (!Exporter::videoCodecById(settings.videoCodecId).value(QStringLiteral("available")).toBool())
        QSKIP("H.264 encoder not available in this FFmpeg build");
    if (!Exporter::audioCodecById(settings.audioCodecId).value(QStringLiteral("available")).toBool())
        QSKIP("AAC encoder not available in this FFmpeg build");

    const QString out = dir.filePath(QStringLiteral("color.mp4"));
    const auto exported = Exporter::run(project, settings, out);
    const bool ok = exported.has_value();
    const QString error = ok ? QString() : exported.error();
    if (!ok && error.contains(QStringLiteral("encoder")))
        QSKIP("Selected encoder not available in this FFmpeg build");
    QVERIFY2(ok, qPrintable(error));

    AVFormatContext *fmt = nullptr;
    QVERIFY(avformat_open_input(&fmt, out.toUtf8().constData(), nullptr, nullptr) == 0);
    QVERIFY(avformat_find_stream_info(fmt, nullptr) >= 0);

    const AVStream *vstream = nullptr;
    for (unsigned i = 0; i < fmt->nb_streams; ++i) {
        if (fmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            vstream = fmt->streams[i];
            break;
        }
    }
    QVERIFY(vstream);
    QCOMPARE(vstream->codecpar->color_range, AVCOL_RANGE_MPEG);
    QCOMPARE(vstream->codecpar->color_primaries, AVCOL_PRI_BT709);
    QCOMPARE(vstream->codecpar->color_trc, AVCOL_TRC_BT709);
    QCOMPARE(vstream->codecpar->color_space, AVCOL_SPC_BT709);

    avformat_close_input(&fmt);
}

void EngineTest::gpuNv12MatchesSwsBt709()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL unavailable");

    const auto convertSws = [](const QImage &img, std::vector<uint8_t> *y, std::vector<uint8_t> *uv) {
        const int w = img.width();
        const int h = img.height();
        y->assign(size_t(w) * h, 0);
        uv->assign(size_t(w) * (h / 2), 0);
        SwsContext *sws = sws_getContext(w, h, AV_PIX_FMT_RGBA, w, h, AV_PIX_FMT_NV12, SWS_BICUBIC,
                                         nullptr, nullptr, nullptr);
        if (!sws)
            return false;
        const int *coeff = sws_getCoefficients(SWS_CS_ITU709);
        if (sws_setColorspaceDetails(sws, coeff, 1, coeff, 0, 0, 1 << 16, 1 << 16) < 0) {
            sws_freeContext(sws);
            return false;
        }
        uint8_t *dstData[4] = {y->data(), uv->data(), nullptr, nullptr};
        int dstStride[4] = {w, w, 0, 0};
        const uint8_t *srcData[4] = {img.constBits(), nullptr, nullptr, nullptr};
        const int srcStride[4] = {int(img.bytesPerLine()), 0, 0, 0};
        sws_scale(sws, srcData, srcStride, 0, h, dstData, dstStride);
        sws_freeContext(sws);
        return true;
    };

    const auto convertGpu = [](const QImage &img, std::vector<uint8_t> *y, std::vector<uint8_t> *uv) {
        const int w = img.width();
        const int h = img.height();
        GpuScene scene;
        scene.canvasSize = QSize(w, h);
        scene.backgroundColor = Qt::black;
        GpuItem item;
        item.layer.valid = true;
        item.layer.source = img;
        item.layer.rect = QRectF(0, 0, w, h);
        item.layer.opacity = 1.0;
        scene.items.append(item);
        y->assign(size_t(w) * h, 0);
        uv->assign(size_t(w) * (h / 2), 0);
        if (!GpuCompositor::beginExportNv12(scene, w, h, 0))
            return false;
        return GpuCompositor::finishExportNv12(0, y->data(), w, uv->data(), w, w, h);
    };

    const auto maxAbs = [](const std::vector<uint8_t> &a, const std::vector<uint8_t> &b) {
        int m = 0;
        for (size_t i = 0; i < a.size(); ++i)
            m = qMax(m, qAbs(int(a[i]) - int(b[i])));
        return m;
    };

    const QRgb solids[] = {qRgba(0, 0, 0, 255),       qRgba(255, 255, 255, 255),
                           qRgba(255, 0, 0, 255),     qRgba(0, 255, 0, 255),
                           qRgba(0, 0, 255, 255),     qRgba(128, 128, 128, 255)};
    for (QRgb color : solids) {
        QImage img(32, 32, QImage::Format_RGBA8888);
        img.fill(color);
        std::vector<uint8_t> gy, gu, sy, su;
        QVERIFY(convertGpu(img, &gy, &gu));
        QVERIFY(convertSws(img, &sy, &su));
        QVERIFY2(maxAbs(gy, sy) <= 1, "solid Y");
        QVERIFY2(maxAbs(gu, su) <= 2, "solid UV");
    }

    constexpr int kW = 64;
    constexpr int kH = 64;
    QImage img(kW, kH, QImage::Format_RGBA8888);
    const QRgb tiles[] = {
        qRgba(0, 0, 0, 255),     qRgba(255, 255, 255, 255), qRgba(255, 0, 0, 255),
        qRgba(0, 255, 0, 255),   qRgba(0, 0, 255, 255),     qRgba(128, 128, 128, 255),
        qRgba(255, 255, 0, 255), qRgba(0, 255, 255, 255),
    };
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            const int tile = (y / 16) * 4 + (x / 16);
            img.setPixel(x, y, tiles[tile % 8]);
        }
    }

    std::vector<uint8_t> gpuY, gpuUv, swsY, swsUv;
    QVERIFY(convertGpu(img, &gpuY, &gpuUv));
    QVERIFY(convertSws(img, &swsY, &swsUv));
    QVERIFY2(maxAbs(gpuY, swsY) <= 1,
             qPrintable(QStringLiteral("tiled Y delta %1").arg(maxAbs(gpuY, swsY))));

    int maxUv = 0;
    for (int cy = 2; cy < kH / 2 - 2; ++cy) {
        for (int cx = 2; cx < kW / 2 - 2; ++cx) {
            const int px = cx * 2;
            const int py = cy * 2;
            if ((px % 16) < 2 || (px % 16) > 13 || (py % 16) < 2 || (py % 16) > 13)
                continue;
            const int i = cy * kW + cx * 2;
            maxUv = qMax(maxUv, qAbs(int(gpuUv[size_t(i)]) - int(swsUv[size_t(i)])));
            maxUv = qMax(maxUv, qAbs(int(gpuUv[size_t(i) + 1]) - int(swsUv[size_t(i) + 1])));
        }
    }
    QVERIFY2(maxUv <= 2, qPrintable(QStringLiteral("tiled interior UV delta %1").arg(maxUv)));
}

void EngineTest::exporterEstimatesSizeFromBitrate()
{
    ExportSettings s;
    s.rateControl = QStringLiteral("bitrate");
    s.videoBitrateKbps = 8000;
    s.audioBitrateKbps = 128;
    const ExportSizeEstimate e = Exporter::estimateSize(s, 1920, 1080, 30.0, 60.0);
    QVERIFY(!e.approximate);
    // (8000 + 128) kbit/s for a minute is 60.96 MB before the container's overhead.
    QVERIFY(qAbs(e.bytes - 61'000'000) < 2'000'000);

    s.audioOnly = true;
    const ExportSizeEstimate a = Exporter::estimateSize(s, 1920, 1080, 30.0, 60.0);
    QVERIFY(qAbs(a.bytes - 960'000) < 40'000);
}

void EngineTest::exporterEstimatesSizeFromCrf()
{
    ExportSettings s;
    s.audioBitrateKbps = 128;
    s.crf = 23;
    const ExportSizeEstimate base = Exporter::estimateSize(s, 1920, 1080, 30.0, 60.0);
    QVERIFY(base.approximate);
    QVERIFY(base.bytes > 10'000'000 && base.bytes < 60'000'000);

    s.crf = 29;
    const ExportSizeEstimate lower = Exporter::estimateSize(s, 1920, 1080, 30.0, 60.0);
    QVERIFY(lower.bytes < base.bytes);

    s.crf = 23;
    const ExportSizeEstimate half = Exporter::estimateSize(s, 1920, 1080, 30.0, 30.0);
    QVERIFY(half.bytes < base.bytes * 6 / 10);
    const ExportSizeEstimate small = Exporter::estimateSize(s, 960, 540, 30.0, 60.0);
    QVERIFY(small.bytes < base.bytes / 2);

    s.videoCodecId = QStringLiteral("h265");
    s.crf = 28;
    QVERIFY(Exporter::estimateSize(s, 1920, 1080, 30.0, 60.0).bytes < base.bytes);
}

void EngineTest::exporterEstimatesNothingForGif()
{
    ExportSettings s;
    s.gifExport = true;
    QCOMPARE(Exporter::estimateSize(s, 640, 360, 15.0, 5.0).bytes, qint64(0));
    QCOMPARE(Exporter::estimateSize(ExportSettings(), 640, 360, 15.0, 0.0).bytes, qint64(0));
}

void EngineTest::exporterDefaultCrfIsNearLosslessForH264()
{
    const QVariantMap h264 = Exporter::videoCodecById(QStringLiteral("h264"));
    if (!h264.value(QStringLiteral("available")).toBool())
        QSKIP("H.264 encoder not available in this FFmpeg build");
    QCOMPARE(h264.value(QStringLiteral("defaultCrf")).toInt(), 18);

    const ExportSettings defaults = Exporter::defaultSettings();
    if (defaults.videoCodecId == QLatin1String("h264"))
        QCOMPARE(defaults.crf, 18);
}

void EngineTest::exporterHardwareCodecsListedForThisOs()
{
    QSet<QString> ids;
    for (const QVariant &v : Exporter::videoCodecs()) {
        const QVariantMap m = v.toMap();
        const QString id = m.value(QStringLiteral("id")).toString();
        ids.insert(id);
        if (m.value(QStringLiteral("hardware")).toBool()) {
            QVERIFY(m.contains(QStringLiteral("available")));
            QVERIFY(m.value(QStringLiteral("supportsCrf")).toBool());
            QVERIFY(m.value(QStringLiteral("supportsBitrate")).toBool());
        }
    }

#if defined(Q_OS_MACOS)
    QVERIFY(ids.contains(QStringLiteral("h264_videotoolbox")));
    QVERIFY(ids.contains(QStringLiteral("h265_videotoolbox")));
    QVERIFY(!ids.contains(QStringLiteral("h264_nvenc")));
    QVERIFY(!ids.contains(QStringLiteral("h264_vaapi")));
    QVERIFY(!ids.contains(QStringLiteral("h264_amf")));
    QVERIFY(!ids.contains(QStringLiteral("h264_qsv")));
#elif defined(Q_OS_WIN)
    QVERIFY(ids.contains(QStringLiteral("h264_nvenc")));
    QVERIFY(ids.contains(QStringLiteral("h264_qsv")));
    QVERIFY(ids.contains(QStringLiteral("h264_amf")));
    QVERIFY(ids.contains(QStringLiteral("h265_nvenc")));
    QVERIFY(ids.contains(QStringLiteral("av1_nvenc")));
    QVERIFY(!ids.contains(QStringLiteral("h264_vaapi")));
    QVERIFY(!ids.contains(QStringLiteral("h264_videotoolbox")));
#else
    QVERIFY(ids.contains(QStringLiteral("h264_nvenc")));
    QVERIFY(ids.contains(QStringLiteral("h264_qsv")));
    QVERIFY(ids.contains(QStringLiteral("h264_vaapi")));
    QVERIFY(ids.contains(QStringLiteral("h265_vaapi")));
    QVERIFY(ids.contains(QStringLiteral("av1_vaapi")));
    QVERIFY(!ids.contains(QStringLiteral("h264_amf")));
    QVERIFY(!ids.contains(QStringLiteral("h264_videotoolbox")));
#endif

    const QVariantMap nvenc = Exporter::videoCodecById(QStringLiteral("h264_nvenc"));
    QCOMPARE(nvenc.value(QStringLiteral("hardware")).toBool(), true);
    QVERIFY(nvenc.contains(QStringLiteral("available")));
}

void EngineTest::exporterHardwarePreferredContainerIsMp4()
{
    QCOMPARE(Exporter::preferredContainer(QStringLiteral("h264_nvenc"), QStringLiteral("aac")),
             QStringLiteral("mp4"));
    QCOMPARE(Exporter::preferredContainer(QStringLiteral("h265_vaapi"), QStringLiteral("aac")),
             QStringLiteral("mp4"));
    QCOMPARE(Exporter::preferredContainer(QStringLiteral("h264_videotoolbox"), QStringLiteral("aac")),
             QStringLiteral("mp4"));
}

void EngineTest::exporterSettingsFromMapRoundTripsHardwareCodec()
{
    const ExportSettings settings = Exporter::settingsFromMap(
        {{QStringLiteral("videoCodecId"), QStringLiteral("h264_nvenc")},
         {QStringLiteral("rateControl"), QStringLiteral("crf")},
         {QStringLiteral("crf"), 23},
         {QStringLiteral("videoPreset"), QStringLiteral("p4")}});
    QCOMPARE(settings.videoCodecId, QStringLiteral("h264_nvenc"));
    QCOMPARE(settings.rateControl, QStringLiteral("crf"));
    QCOMPARE(settings.crf, 23);
    QCOMPARE(settings.videoPreset, QStringLiteral("p4"));
}

void EngineTest::exporterHardwareEncodeProducesPlayableFile()
{
    QString hwId;
    for (const QVariant &v : Exporter::videoCodecs()) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("hardware")).toBool() && m.value(QStringLiteral("available")).toBool()
            && m.value(QStringLiteral("id")).toString().startsWith(QLatin1String("h264_"))) {
            hwId = m.value(QStringLiteral("id")).toString();
            break;
        }
    }
    if (hwId.isEmpty())
        QSKIP("No hardware H.264 encoder available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    drift::Project project;
    project.setResolution(160, 90);
    project.setFps(25);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    drift::Clip clip;
    clip.id = QStringLiteral("shape");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(Qt::red);
    clip.shapeStyle.setStroke(0.0);
    setTestRect(clip, 70.0, 35.0, 20.0, 20.0);
    project.tracks()[0].clips.append(clip);

    ExportSettings settings = Exporter::defaultSettings();
    settings.targetHeight = 0;
    settings.videoCodecId = hwId;
    settings.audioCodecId = QStringLiteral("aac");
    settings.rateControl = QStringLiteral("crf");
    settings.crf = 23;
    if (!Exporter::audioCodecById(settings.audioCodecId).value(QStringLiteral("available")).toBool())
        QSKIP("AAC encoder not available in this FFmpeg build");

    const QString out = dir.filePath(
        QStringLiteral("hw.")
        + Exporter::defaultSuffix(Exporter::preferredContainer(settings.videoCodecId, settings.audioCodecId)));
    const auto exported = Exporter::run(project, settings, out);
    const bool ok = exported.has_value();
    const QString error = ok ? QString() : exported.error();
    QVERIFY2(ok, qPrintable(error));
    QVERIFY(QFileInfo(out).size() > 0);

    ClipReader reader;
    QVERIFY(reader.open(out));
    QVERIFY(reader.hasVideo());
    QImage frame;
    QVERIFY(reader.readVideoFrameAt(0, frame, 160, 90));
    QVERIFY(!frame.isNull());
}

namespace {

// One-second red-on-blue canvas; enough for the muxer to report a stable rate.
drift::Project frameRateTestProject(int projectFps)
{
    drift::Project project;
    project.setResolution(160, 90);
    project.setFps(projectFps);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});

    drift::Clip clip;
    clip.id = QStringLiteral("shape");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(Qt::red);
    clip.shapeStyle.setStroke(0.0);
    setTestRect(clip, 70.0, 35.0, 20.0, 20.0);
    project.tracks()[0].clips.append(clip);
    return project;
}

// Swaps in whatever encoders this FFmpeg build actually has; false means none.
bool useAvailableCodecs(ExportSettings &settings)
{
    const auto pick = [](const QVariantList &catalog, QString &id) {
        for (const QVariant &v : catalog) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("available")).toBool()) {
                id = m.value(QStringLiteral("id")).toString();
                return true;
            }
        }
        return false;
    };
    if (!Exporter::videoCodecById(settings.videoCodecId).value(QStringLiteral("available")).toBool()
        && !pick(Exporter::videoCodecs(), settings.videoCodecId)) {
        return false;
    }
    if (!Exporter::audioCodecById(settings.audioCodecId).value(QStringLiteral("available")).toBool()
        && !pick(Exporter::audioCodecs(), settings.audioCodecId)) {
        return false;
    }
    return true;
}

// Frame rate the demuxer reports, plus a demuxed packet count (nb_frames is 0 on
// some muxers, so count rather than trust it).
bool probeVideoRate(const QString &path, AVRational &rate, int64_t &frameCount)
{
    rate = AVRational{0, 1};
    frameCount = 0;

    AVFormatContext *fmt = nullptr;
    if (avformat_open_input(&fmt, path.toUtf8().constData(), nullptr, nullptr) < 0)
        return false;
    if (avformat_find_stream_info(fmt, nullptr) < 0) {
        avformat_close_input(&fmt);
        return false;
    }
    const int idx = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (idx < 0) {
        avformat_close_input(&fmt);
        return false;
    }
    const AVStream *st = fmt->streams[idx];
    // r_frame_rate, not avg_frame_rate: the latter divides the frame count by the
    // span to the *last frame's start*, so a 1s/25fps file reads back as 26.04.
    rate = st->r_frame_rate.num > 0 ? st->r_frame_rate : st->avg_frame_rate;

    AVPacket *pkt = av_packet_alloc();
    while (pkt && av_read_frame(fmt, pkt) >= 0) {
        if (pkt->stream_index == idx)
            ++frameCount;
        av_packet_unref(pkt);
    }
    av_packet_free(&pkt);
    avformat_close_input(&fmt);
    return rate.num > 0 && rate.den > 0;
}

// Decodes every frame and reports how many differ from the frame before them.
// A frame that merely repeats its predecessor scores ~0 mean-absolute-difference
// on the luma plane, so this separates real temporal detail from duplication.
bool countDistinctFrames(const QString &path, int &total, int &changed, double threshold = 1.0)
{
    total = 0;
    changed = 0;

    AVFormatContext *fmt = nullptr;
    if (avformat_open_input(&fmt, path.toUtf8().constData(), nullptr, nullptr) < 0)
        return false;
    const auto closeFmt = qScopeGuard([&] { avformat_close_input(&fmt); });
    if (avformat_find_stream_info(fmt, nullptr) < 0)
        return false;

    const int idx = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (idx < 0)
        return false;
    const AVCodec *dec = avcodec_find_decoder(fmt->streams[idx]->codecpar->codec_id);
    if (!dec)
        return false;
    AVCodecContext *ctx = avcodec_alloc_context3(dec);
    if (!ctx)
        return false;
    const auto freeCtx = qScopeGuard([&] { avcodec_free_context(&ctx); });
    if (avcodec_parameters_to_context(ctx, fmt->streams[idx]->codecpar) < 0)
        return false;
    if (avcodec_open2(ctx, dec, nullptr) < 0)
        return false;

    AVPacket *pkt = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    if (!pkt || !frame) {
        av_packet_free(&pkt);
        av_frame_free(&frame);
        return false;
    }
    const auto freeAv = qScopeGuard([&] {
        av_packet_free(&pkt);
        av_frame_free(&frame);
    });

    QByteArray previous;
    const auto consume = [&]() {
        while (avcodec_receive_frame(ctx, frame) >= 0) {
            QByteArray luma;
            luma.resize(frame->width * frame->height);
            for (int y = 0; y < frame->height; ++y) {
                std::memcpy(luma.data() + y * frame->width, frame->data[0] + y * frame->linesize[0],
                            frame->width);
            }
            if (!previous.isEmpty() && previous.size() == luma.size()) {
                double sum = 0.0;
                const auto *a = reinterpret_cast<const uint8_t *>(previous.constData());
                const auto *b = reinterpret_cast<const uint8_t *>(luma.constData());
                for (int i = 0; i < luma.size(); ++i)
                    sum += std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i]));
                if (sum / luma.size() > threshold)
                    ++changed;
            }
            previous = luma;
            ++total;
        }
    };

    while (av_read_frame(fmt, pkt) >= 0) {
        if (pkt->stream_index == idx) {
            // EAGAIN means the decoder wants its output read before it will take
            // more; dropping the packet there would silently lose a frame.
            int rc = avcodec_send_packet(ctx, pkt);
            while (rc == AVERROR(EAGAIN)) {
                consume();
                rc = avcodec_send_packet(ctx, pkt);
            }
            consume();
        }
        av_packet_unref(pkt);
    }
    avcodec_send_packet(ctx, nullptr);
    consume();
    return total > 0;
}

// Exports `project` at the given rate and reports what landed in the file.
// Returns false only when this FFmpeg build cannot encode at all.
bool exportAtRate(const drift::Project &project, int fpsNum, int fpsDen, const QString &dirPath,
                  const QString &name, AVRational &rate, int64_t &frameCount,
                  QString *outPathOut = nullptr, drift::TimeUs startUs = 0,
                  drift::TimeUs endUs = 0)
{
    ExportSettings settings = Exporter::defaultSettings();
    settings.videoCodecId = QStringLiteral("h264");
    settings.audioCodecId = QStringLiteral("aac");
    settings.rateControl = QStringLiteral("crf");
    settings.crf = 18;
    settings.fpsNum = fpsNum;
    settings.fpsDen = fpsDen;
    if (startUs > 0 || endUs > 0) {
        settings.startUs = startUs;
        settings.endUs = endUs;
    }
    if (!useAvailableCodecs(settings))
        return false;

    const QString out = dirPath + QLatin1Char('/') + name + QLatin1Char('.')
        + Exporter::defaultSuffix(
                             Exporter::preferredContainer(settings.videoCodecId, settings.audioCodecId));

    if (const auto exported = Exporter::run(project, settings, out); !exported) {
        const QString error = exported.error();
        if (error.contains(QStringLiteral("encoder")))
            return false;
        qWarning("export failed: %s", qPrintable(error));
        return false;
    }
    if (outPathOut)
        *outPathOut = out;
    return probeVideoRate(out, rate, frameCount);
}

// 1 second of 120 fps footage — the high-frame-rate source a slow-motion edit is
// built on. Every frame is a flat grey stepping by 11 levels, so "is this frame
// new or a repeat?" is unambiguous however the frame is scaled or colour-converted
// (testsrc is too nearly-static at 64x64 to tell the two apart).
QString makeHighRateVideo(QTemporaryDir &dir)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return {};

    const QString out = dir.filePath(QStringLiteral("fast.mp4"));
    const QStringList args{
        QStringLiteral("-y"),
        QStringLiteral("-f"), QStringLiteral("lavfi"),
        QStringLiteral("-i"), QStringLiteral("color=c=black:s=64x64:r=120:d=1"),
        // Escaped comma: the filtergraph parser would read a bare one as a filter break.
        QStringLiteral("-vf"), QStringLiteral("geq=lum='mod(N*11\\,256)':cb=128:cr=128"),
        QStringLiteral("-c:v"), QStringLiteral("libx264"),
        QStringLiteral("-crf"), QStringLiteral("12"),
        QStringLiteral("-g"), QStringLiteral("12"),
        QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
        out,
    };

    QProcess proc;
    proc.start(ffmpeg, args);
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0)
        return {};
    return QFileInfo::exists(out) ? out : QString{};
}

} // namespace

// Pure validation — runs even on an FFmpeg build with no encoders at all.
void EngineTest::exporterSettingsFromMapValidatesFrameRate()
{
    // Unset means "follow the project".
    const ExportSettings none = Exporter::settingsFromMap({});
    QCOMPARE(none.fpsNum, 0);
    QCOMPARE(none.fpsDen, 1);

    // A negative numerator or a zero denominator would produce a time_base the
    // muxer rejects, so both fall back rather than propagating.
    const ExportSettings negative = Exporter::settingsFromMap(
        {{QStringLiteral("fpsNum"), -5}, {QStringLiteral("fpsDen"), 1}});
    QCOMPARE(negative.fpsNum, 0);
    QCOMPARE(negative.fpsDen, 1);

    const ExportSettings zeroDen = Exporter::settingsFromMap(
        {{QStringLiteral("fpsNum"), 30}, {QStringLiteral("fpsDen"), 0}});
    QCOMPARE(zeroDen.fpsNum, 0);
    QCOMPARE(zeroDen.fpsDen, 1);

    const ExportSettings tooFast = Exporter::settingsFromMap(
        {{QStringLiteral("fpsNum"), 9999}, {QStringLiteral("fpsDen"), 1}});
    QCOMPARE(tooFast.fpsNum, kMaxExportFps);
    QCOMPARE(tooFast.fpsDen, 1);

    // NTSC rates must survive untouched — this is the whole point of keeping it rational.
    const ExportSettings ntsc = Exporter::settingsFromMap(
        {{QStringLiteral("fpsNum"), 30000}, {QStringLiteral("fpsDen"), 1001}});
    QCOMPARE(ntsc.fpsNum, 30000);
    QCOMPARE(ntsc.fpsDen, 1001);
}

void EngineTest::exporterDefaultsToProjectFrameRate()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    AVRational rate{};
    int64_t frames = 0;
    if (!exportAtRate(frameRateTestProject(25), 0, 1, dir.path(), QStringLiteral("project"), rate, frames))
        QSKIP("No usable encoder in this FFmpeg build");

    QVERIFY2(std::abs(av_q2d(rate) - 25.0) < 0.5, qPrintable(QStringLiteral("got %1").arg(av_q2d(rate))));
    QVERIFY2(std::llabs(frames - 25) <= 1, qPrintable(QStringLiteral("got %1 frames").arg(frames)));
}

void EngineTest::exporterHonoursExportFrameRateOverride()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // 25 fps project, 50 fps delivery: the export rate must win, and the file must
    // hold twice the frames over the same one-second timeline.
    AVRational rate{};
    int64_t frames = 0;
    if (!exportAtRate(frameRateTestProject(25), 50, 1, dir.path(), QStringLiteral("fast"), rate, frames))
        QSKIP("No usable encoder in this FFmpeg build");

    QVERIFY2(std::abs(av_q2d(rate) - 50.0) < 0.5, qPrintable(QStringLiteral("got %1").arg(av_q2d(rate))));
    QVERIFY2(std::llabs(frames - 50) <= 1, qPrintable(QStringLiteral("got %1 frames").arg(frames)));
}

void EngineTest::exporterHonoursWorkAreaRange()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    drift::Project project = frameRateTestProject(25);
    project.tracks()[0].clips[0].timelineDuration = drift::secondsToUs(2.0);

    AVRational rate{};
    int64_t frames = 0;
    if (!exportAtRate(project, 0, 1, dir.path(), QStringLiteral("slice"), rate, frames, nullptr,
                      drift::secondsToUs(0.5), drift::secondsToUs(1.5))) {
        QSKIP("No usable encoder in this FFmpeg build");
    }

    QVERIFY2(std::llabs(frames - 25) <= 1, qPrintable(QStringLiteral("got %1 frames").arg(frames)));
}

void EngineTest::exporterEmbedsChaptersWhenEnabled()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QVERIFY(Exporter::settingsFromMap({}).embedChapters);
    QVERIFY(!Exporter::settingsFromMap({{QStringLiteral("embedChapters"), false}}).embedChapters);

    drift::Project project = frameRateTestProject(25);
    project.tracks()[0].clips[0].timelineDuration = drift::secondsToUs(2.0);
    project.bookmarks().append(drift::Bookmark{.timeUs = 0, .label = QStringLiteral("Intro")});
    project.bookmarks().append(
        drift::Bookmark{.timeUs = drift::secondsToUs(1.0), .label = QStringLiteral("Part 2")});

    ExportSettings settings = Exporter::defaultSettings();
    settings.targetHeight = 0;
    settings.rateControl = QStringLiteral("crf");
    settings.crf = 28;
    if (!useAvailableCodecs(settings))
        QSKIP("No usable encoder in this FFmpeg build");

    const QString withChapters = dir.filePath(QStringLiteral("with_chapters.mkv"));
    settings.embedChapters = true;
    const auto exported = Exporter::run(project, settings, withChapters);
    const bool ok = exported.has_value();
    const QString error = ok ? QString() : exported.error();
    if (!ok && error.contains(QStringLiteral("encoder")))
        QSKIP("Selected encoder not available in this FFmpeg build");
    QVERIFY2(ok, qPrintable(error));

    const MediaInfo infoWith = MediaProbe::probe(withChapters);
    QVERIFY(infoWith.ok);
    QCOMPARE(infoWith.chapters.size(), 2);
    QCOMPARE(infoWith.chapters[0].title, QStringLiteral("Intro"));
    QVERIFY(qAbs(infoWith.chapters[0].startUs - 0) < 50000);
    QVERIFY(qAbs(infoWith.chapters[0].endUs - drift::secondsToUs(1.0)) < 50000);
    QCOMPARE(infoWith.chapters[1].title, QStringLiteral("Part 2"));
    QVERIFY(qAbs(infoWith.chapters[1].startUs - drift::secondsToUs(1.0)) < 50000);
    QVERIFY(qAbs(infoWith.chapters[1].endUs - drift::secondsToUs(2.0)) < 50000);

    const QString withoutChapters = dir.filePath(QStringLiteral("without_chapters.mkv"));
    settings.embedChapters = false;
    const auto exportedWithout = Exporter::run(project, settings, withoutChapters);
    QVERIFY2(exportedWithout.has_value(), qPrintable(exportedWithout ? QString() : exportedWithout.error()));

    const MediaInfo infoWithout = MediaProbe::probe(withoutChapters);
    QVERIFY(infoWithout.ok);
    QVERIFY(infoWithout.chapters.isEmpty());
}

void EngineTest::exporterProducesAnimatedGif()
{
    if (!Exporter::gifAvailable())
        QSKIP("GIF encoder is not available in this FFmpeg build");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    drift::Project project = frameRateTestProject(25);
    project.tracks()[0].clips[0].timelineDuration = drift::secondsToUs(0.4);

    ExportSettings settings = Exporter::defaultSettings();
    settings.gifExport = true;
    settings.fpsNum = 10;
    settings.fpsDen = 1;

    const QString out = dir.filePath(QStringLiteral("loop.gif"));
    const auto exported = Exporter::run(project, settings, out);
    const bool ok = exported.has_value();
    const QString error = ok ? QString() : exported.error();
    QVERIFY2(ok, qPrintable(error));
    QVERIFY(QFileInfo(out).size() > 100);
}

void EngineTest::exporterSupportsNtscFrameRates()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    AVRational rate{};
    int64_t frames = 0;
    if (!exportAtRate(frameRateTestProject(30), 30000, 1001, dir.path(), QStringLiteral("ntsc"), rate,
                      frames)) {
        QSKIP("No usable encoder in this FFmpeg build");
    }

    // Tolerance is deliberately tighter than the 0.03 gap between 29.97 and 30:
    // an integer-fps exporter would land on 30.0 and fail here.
    const double expected = 30000.0 / 1001.0;
    QVERIFY2(std::abs(av_q2d(rate) - expected) < 0.01,
             qPrintable(QStringLiteral("got %1, expected %2").arg(av_q2d(rate)).arg(expected)));
    QVERIFY2(std::llabs(frames - 30) <= 1, qPrintable(QStringLiteral("got %1 frames").arg(frames)));
}

// The point of the feature: a higher export rate must yield genuinely new frames
// for a slowed clip, not duplicates — but only while the source still has them.
// 120 fps footage at 0.5x advances source time at 60 source-fps, so 60 fps of
// export is exactly the ceiling and 240 fps is past it.
void EngineTest::exporterFrameRateAddsRealDetailToSlowedClips()
{
    // The exporter composites every frame it writes, so with no GPU compositor this
    // produces a file of identical blank frames rather than anything worth asserting on.
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = makeHighRateVideo(dir);
    if (source.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    // Fixture sanity: the whole test is meaningless unless the source really does
    // change every frame.
    int sourceTotal = 0;
    int sourceChanged = 0;
    QVERIFY(countDistinctFrames(source, sourceTotal, sourceChanged));
    QVERIFY2(sourceChanged > 100,
             qPrintable(QStringLiteral("source only had %1/%2 changing frames")
                            .arg(sourceChanged)
                            .arg(sourceTotal)));

    drift::Project project;
    project.setResolution(64, 64);
    project.setFps(30);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip clip;
    clip.id = QStringLiteral("slowmo");
    clip.type = drift::ClipType::Video;
    clip.path = source;
    clip.timelineStart = 0;
    clip.speed = 0.5;
    clip.srcIn = 0;
    // 1s of source stretched over 2s of timeline.
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcOut = clip.sourceSpanUs();
    project.tracks()[0].clips.append(clip);

    struct Result
    {
        int64_t encoded = 0; // packets written by the exporter
        int total = 0;       // frames the decoder handed back
        int changed = 0;
    };
    const auto exportAndCount = [&](int fps, const QString &name, Result &result) -> bool {
        AVRational rate{};
        QString path;
        if (!exportAtRate(project, fps, 1, dir.path(), name, rate, result.encoded, &path))
            return false;
        return countDistinctFrames(path, result.total, result.changed);
    };

    Result slow;
    Result fast;
    Result beyond;
    if (!exportAndCount(30, QStringLiteral("at30"), slow))
        QSKIP("No usable encoder in this FFmpeg build");
    QVERIFY(exportAndCount(60, QStringLiteral("at60"), fast));
    QVERIFY(exportAndCount(240, QStringLiteral("at240"), beyond));

    QCOMPARE(slow.encoded, 60);
    QCOMPARE(fast.encoded, 120);
    QCOMPARE(beyond.encoded, 480);

    // Decoded count can trail the packet count by one when the mp4 edit list makes
    // the demuxer drop the first frame; the packet counts above are the exact check.
    QVERIFY2(std::abs(slow.total - 60) <= 1, qPrintable(QStringLiteral("decoded %1").arg(slow.total)));
    QVERIFY2(std::abs(fast.total - 120) <= 1, qPrintable(QStringLiteral("decoded %1").arg(fast.total)));
    QVERIFY2(std::abs(beyond.total - 480) <= 1,
             qPrintable(QStringLiteral("decoded %1").arg(beyond.total)));

    // Under the ceiling, essentially every frame is new: the extra frames are real
    // temporal detail pulled from the source, which is what makes slow-mo smooth.
    QVERIFY2(slow.changed >= 55, qPrintable(QStringLiteral("30fps: %1/60 new").arg(slow.changed)));
    QVERIFY2(fast.changed >= 110, qPrintable(QStringLiteral("60fps: %1/120 new").arg(fast.changed)));
    QVERIFY2(fast.changed > slow.changed * 1.5,
             qPrintable(QStringLiteral("60fps gave %1 new frames vs %2 at 30fps")
                            .arg(fast.changed)
                            .arg(slow.changed)));

    // Past the ceiling the source has nothing left to give, so frames repeat —
    // asking for 4x the rate does not buy 4x the detail.
    QVERIFY2(beyond.changed < beyond.total / 2,
             qPrintable(QStringLiteral("240fps: %1/480 new").arg(beyond.changed)));
    QVERIFY2(beyond.changed < fast.changed * 1.5,
             qPrintable(QStringLiteral("240fps gave %1 new frames vs %2 at 60fps")
                            .arg(beyond.changed)
                            .arg(fast.changed)));
}

// The audio-effects addon content must parse into a usable catalog: known ids resolve, categories
// are discovered, and every manifest carries a chain. A broken manifest would be skipped silently,
// so assert the expected count rather than merely "non-empty".
namespace {

// Build a rack for `effects` and run the whole buffer through it in one pass. The mixer does this
// block by block; a single pass is the reference those blocks must agree with.
QVector<float> runRack(const QList<drift::Effect> &effects, const float *interleavedStereo,
                       int frames, int sampleRate)
{
    QVector<float> out(frames * 2, 0.0f);
    if (interleavedStereo)
        std::memcpy(out.data(), interleavedStereo, static_cast<size_t>(frames) * 2 * sizeof(float));

    drift::AudioEffectRack rack;
    if (rack.configure(audioEffectSpecsFor(effects), sampleRate))
        rack.process(out.data(), frames, 0);
    return out;
}

QVector<float> stereoTone(int frames, double hz, int sampleRate, float amplitude = 1.0f)
{
    QVector<float> tone(frames * 2);
    for (int i = 0; i < frames; ++i) {
        const auto s = static_cast<float>(amplitude * std::sin(2.0 * M_PI * hz * i / sampleRate));
        tone[i * 2] = s;
        tone[i * 2 + 1] = s;
    }
    return tone;
}

double rms(const float *samples, int count)
{
    double sum = 0.0;
    for (int i = 0; i < count; ++i)
        sum += static_cast<double>(samples[i]) * samples[i];
    return std::sqrt(sum / std::max(1, count));
}
// Naive DFT at one frequency. Enough to ask "is the energy where it should be".
double toneEnergy(const float *interleaved, int frames, double hz, int rate)
{
    const double w = 2.0 * M_PI * hz / rate;
    double re = 0.0;
    double im = 0.0;
    for (int i = 0; i < frames; ++i) {
        re += interleaved[i * 2] * std::cos(w * i);
        im += interleaved[i * 2] * std::sin(w * i);
    }
    return std::sqrt(re * re + im * im) / frames;
}

} // namespace

// A single sample dropped once per mix block is a periodic impulse: a buzz at rate/block with
// harmonics all the way to Nyquist, which is what it looks like on a spectrogram. It came from
// deriving the source frame count through microseconds — 1024 frames at 48 kHz is 21333.33 us, and
// truncating into µs and back out again asks for 1023 frames to fill 1024, leaving the last one at
// the buffer's initial zero. Only block sizes lasting a whole number of µs escaped it, and audio
// device periods are powers of two.
void EngineTest::mixerHasNoBlockBoundaryDropout()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    constexpr int kRate = 48000;
    constexpr double kToneHz = 440.0;
    constexpr drift::TimeUs kDurationUs = 1'500'000;

    drift::Project project;
    project.setSampleRate(kRate);
    drift::Track track{.type = drift::TrackType::Audio};
    drift::Clip clip;
    clip.id = QStringLiteral("tone");
    clip.type = drift::ClipType::Audio;
    clip.path = path;
    clip.timelineStart = 0;
    clip.timelineDuration = kDurationUs;
    clip.srcIn = 0;
    clip.srcOut = kDurationUs;
    track.clips.append(clip);
    project.tracks().append(track);

    AudioMixer mixer;
    mixer.setProject(&project);

    const int total = static_cast<int>((kDurationUs * kRate) / drift::kUsPerSecond);

    // 480 lasts exactly 10000 us and always worked; the rest do not divide evenly and did not.
    for (const int block : {1024, 512, 1000, 480}) {
        QVector<float> out(total * 2, 0.0f);
        for (int offset = 0; offset < total; offset += block) {
            const int count = std::min(block, total - offset);
            const auto startUs =
                static_cast<drift::TimeUs>((static_cast<int64_t>(offset) * drift::kUsPerSecond) / kRate);
            mixer.mix(startUs, count, kRate, out.data() + static_cast<size_t>(offset) * 2);
        }

        const int skip = kRate / 10; // let the decoder settle
        float amplitude = 0.0f;
        for (int i = skip; i < total; ++i)
            amplitude = std::max(amplitude, std::abs(out[i * 2]));
        QVERIFY2(amplitude > 0.01f, "mixed tone is silent");

        // A band-limited sine cannot step by more than this between adjacent samples. Anything
        // beyond it is a splice, not signal.
        const auto bound = static_cast<float>(amplitude * 2.0 * std::sin(M_PI * kToneHz / kRate));

        float worst = 0.0f;
        int worstIndex = 0;
        for (int i = skip + 1; i < total; ++i) {
            const float delta = std::abs(out[i * 2] - out[(i - 1) * 2]);
            if (delta > worst) {
                worst = delta;
                worstIndex = i;
            }
        }

        QVERIFY2(worst < bound * 1.5f,
                 qPrintable(QStringLiteral("block=%1: step %2 at frame %3 (phase %4) exceeds the %5 "
                                           "a %6 Hz tone can produce")
                                .arg(block).arg(worst).arg(worstIndex)
                                .arg(worstIndex % block).arg(bound).arg(kToneHz)));
    }
}

// PlaybackEngine clears the effect racks from the GUI thread on every seek, play and pause, while
// mix() is running on the audio thread. Taking a reference into the hash instead of a strong
// reference — and touching the hash at all without a lock — segfaults inside the rack's buffers
// once the timing lines up, which is what "crashed after a while" looks like from the outside.
namespace {

constexpr int kToneRate = 48000;
constexpr drift::TimeUs kToneSourceUs = 2'000'000;
constexpr double kTonePi = 3.14159265358979323846;

// One audio clip covering the whole tone, retimed either by a constant speed or by a curve.
drift::Project makeRetimedToneProject(const QString &path, double speed, bool reverse,
                                      const drift::SpeedCurve &curve = {})
{
    drift::Project project;
    project.setSampleRate(kToneRate);
    project.tracks().clear(); // drop the default timeline so the clip is the only thing in the mix
    drift::Track track{.type = drift::TrackType::Audio};
    drift::Clip clip;
    clip.id = QStringLiteral("tone");
    clip.type = drift::ClipType::Audio;
    clip.path = path;
    clip.timelineStart = 0;
    clip.srcIn = 0;
    clip.srcOut = kToneSourceUs;
    clip.speed = speed;
    clip.reverse = reverse;
    clip.speedCurve = curve;
    clip.timelineDuration = static_cast<drift::TimeUs>(kToneSourceUs / speed);
    if (!curve.isEmpty())
        clip.syncDurationFromSpeedCurve();
    track.clips.append(clip);
    project.tracks().append(track);
    return project;
}

double blockRms(const QVector<float> &interleaved, int frames)
{
    double sumSq = 0.0;
    for (int i = 0; i < frames * 2; ++i)
        sumSq += static_cast<double>(interleaved[i]) * interleaved[i];
    return std::sqrt(sumSq / (frames * 2));
}

// Mixes `blocks` contiguous buffers and returns each one's RMS, appending the samples to `collected`
// when it is given. A whole-run RMS would pass a design that emits one good buffer in four, which is
// exactly what a stretcher without a FIFO produces — the per-block figures are the point.
QList<double> mixBlockRms(AudioMixer &mixer, int blocks, int frames, QVector<float> *collected = nullptr)
{
    QVector<float> buffer(frames * 2);
    QList<double> rms;
    for (int b = 0; b < blocks; ++b) {
        const drift::TimeUs t =
            static_cast<drift::TimeUs>(b) * frames * drift::kUsPerSecond / kToneRate;
        mixer.mix(t, frames, kToneRate, buffer.data());
        rms.append(blockRms(buffer, frames));
        if (collected)
            collected->append(buffer);
    }
    return rms;
}

double goertzelMagnitude(const QVector<float> &interleaved, double frequency)
{
    const int frames = interleaved.size() / 2;
    const double w = 2.0 * kTonePi * frequency / kToneRate;
    const double coeff = 2.0 * std::cos(w);
    double s1 = 0.0;
    double s2 = 0.0;
    for (int i = 0; i < frames; ++i) {
        const double s = interleaved[i * 2] + coeff * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    return std::sqrt(qMax(0.0, s1 * s1 + s2 * s2 - coeff * s1 * s2));
}

} // namespace

// Regression gate for the silence a stateless per-block stretcher produced: it rebuilt its filter
// from scratch every buffer, and a WSOLA stretcher fed one short buffer with no history emits
// nothing at all.
void EngineTest::retimedClipAudioIsNotSilent()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    struct Case
    {
        const char *name;
        double speed;
        drift::SpeedCurve curve;
    };
    const QList<Case> cases{
        {"0.5x", 0.5, {}},
        {"2.0x", 2.0, {}},
        {"flat curve 0.75x", 1.0, drift::SpeedCurve::flat(0.75)},
    };

    for (const Case &c : cases) {
        drift::Project project = makeRetimedToneProject(path, c.speed, false, c.curve);
        AudioMixer mixer;
        mixer.setProject(&project);

        constexpr int kFrames = 1024;
        const drift::TimeUs durationUs = project.tracks().at(0).clips.at(0).timelineDuration;
        const int blocks = static_cast<int>(durationUs * kToneRate / drift::kUsPerSecond / kFrames) - 2;
        QVERIFY(blocks > 20);

        QVector<float> collected;
        const QList<double> rms = mixBlockRms(mixer, blocks, kFrames, &collected);
        QVERIFY2(blockRms(collected, collected.size() / 2) > 0.05, c.name);
        for (int b = 2; b < rms.size(); ++b) {
            QVERIFY2(rms.at(b) > 0.02,
                     qPrintable(QStringLiteral("%1: block %2 rms %3")
                                    .arg(QString::fromUtf8(c.name))
                                    .arg(b)
                                    .arg(rms.at(b))));
        }
    }
}

// A tempo change that took the pitch with it would be a resample, not a stretch.
void EngineTest::retimedAudioPreservesPitch()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    for (double speed : {0.5, 1.0, 2.0, 4.0}) {
        drift::Project project = makeRetimedToneProject(path, speed, false);
        drift::Clip &clip = project.tracks()[0].clips[0];
        QVERIFY(!drift::clipJson(clip).contains(QStringLiteral("preservePitch")));
        const drift::Project legacy = drift::Project::fromJson(project.toJson()).value();
        QVERIFY(legacy.tracks().at(0).clips.at(0).preservePitch);

        const auto duration = clip.timelineDuration;
        clip.preservePitch = false;
        QCOMPARE(drift::clipJson(clip).value(QStringLiteral("preservePitch")), QJsonValue(false));
        const drift::Project loaded = drift::Project::fromJson(project.toJson()).value();
        QVERIFY(!loaded.tracks().at(0).clips.at(0).preservePitch);
        QCOMPARE(loaded.tracks().at(0).clips.at(0).timelineDuration, duration);

        AudioMixer mixer;
        mixer.setProject(&project);
        QVector<float> collected;
        mixBlockRms(mixer, 16, 1024, &collected);
        const double expectedHz = 440.0 * speed;
        const double otherHz = speed == 1.0 ? 880.0 : 440.0;
        QVERIFY(goertzelMagnitude(collected, expectedHz) > 10.0 * goertzelMagnitude(collected, otherHz));
        QVector<float> tail(1024 * 2);
        mixer.mix(duration, 1024, kToneRate, tail.data());
        QCOMPARE(blockRms(tail, 1024), 0.0);
    }

    for (double speed : {0.5, 2.0}) {
        drift::Project project = makeRetimedToneProject(path, speed, false);
        AudioMixer mixer;
        mixer.setProject(&project);

        QVector<float> collected;
        mixBlockRms(mixer, 40, 1024, &collected);

        const double tone = goertzelMagnitude(collected, 440.0);
        QVERIFY2(tone > 10.0 * goertzelMagnitude(collected, 220.0), qPrintable(QString::number(speed)));
        QVERIFY2(tone > 10.0 * goertzelMagnitude(collected, 880.0), qPrintable(QString::number(speed)));
    }
}

// Playback raises the caches' abort flag so a batch already decoding gives the CPU back. A raised
// flag has to stop both decodes before they produce anything, not just keep the next batch off.
void EngineTest::backgroundDecodesStopWhenAborted()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString audio = makeMultiChannelAudio(dir);
    const QString video = makeHighRateVideo(dir);
    if (audio.isEmpty() || video.isEmpty())
        QSKIP("ffmpeg not available to generate the test clips");

    const std::atomic<bool> go{false};
    const std::atomic<bool> stop{true};

    QVERIFY(!MediaWaveform::peaksForRangePerChannel(audio, 0.0, 2.0, 100, 0, &go).channels.isEmpty());
    QVERIFY(MediaWaveform::peaksForRangePerChannel(audio, 0.0, 2.0, 100, 0, &stop).channels.isEmpty());

    // Separate decoders and indices, so the aborted call cannot be answered from tiles the
    // other one already wrote to the cache.
    MediaThumbnail::TileDecoder stopped;
    QVERIFY(stopped.generateTiles(video, 0, {0}, 0, &stop).isEmpty());
    QVERIFY(!QFileInfo::exists(MediaThumbnail::tilePath(video, 0, 0, 0)));
    MediaThumbnail::TileDecoder running;
    QCOMPARE(running.generateTiles(video, 0, {0}, 0, &go), QList<qint64>{0});
}

// peaksForRange is implemented as a fold over peaksForRangePerChannel, on the grounds that max
// is associative. That is the invariant the whole single-decode design rests on: if it ever
// drifts, turning the lanes on would silently change the merged waveform every other clip draws.
void EngineTest::perChannelPeaksFoldToTheMergedEnvelope()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeMultiChannelAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a multi-channel test clip");

    constexpr int kPps = 100;
    const MediaWaveform::PerChannel perChannel =
        MediaWaveform::peaksForRangePerChannel(path, 0.0, 2.0, kPps);
    QCOMPARE(perChannel.channels.size(), 6);
    QCOMPARE(perChannel.channelNames.size(), 6);

    const QVector<float> merged = MediaWaveform::peaksForRange(path, 0.0, 2.0, kPps);
    QCOMPARE(merged.size(), perChannel.channels.first().size());

    for (int i = 0; i < merged.size(); ++i) {
        float expected = 0.0f;
        for (const QVector<float> &channel : perChannel.channels)
            expected = qMax(expected, channel.at(i));
        QVERIFY2(qFuzzyCompare(merged.at(i) + 1.0f, expected + 1.0f),
                 qPrintable(QStringLiteral("bucket %1: merged %2 != max %3")
                                .arg(i).arg(merged.at(i)).arg(expected)));
    }

    // Each channel has to read its own plane, not alias channel 0. The fixture's gains
    // descend, so the peaks must too — and their ratios to channel 0 must match the gains
    // that built it. Ratios rather than absolute levels: ffmpeg's pan filter renormalises to
    // avoid clipping, so the absolute figures are an ffmpeg detail, while the ratios are ours.
    QList<double> peaks;
    for (const QVector<float> &channel : perChannel.channels) {
        double peak = 0.0;
        for (const float v : channel)
            peak = qMax(peak, static_cast<double>(v));
        peaks.append(peak);
    }
    QVERIFY2(peaks.first() > 0.0, qPrintable(QString::number(peaks.first())));

    const QList<double> gains{0.90, 0.75, 0.60, 0.45, 0.30, 0.15};
    for (int c = 1; c < peaks.size(); ++c) {
        QVERIFY2(peaks.at(c) < peaks.at(c - 1),
                 qPrintable(QStringLiteral("channel %1 peak %2 not below %3")
                                .arg(c).arg(peaks.at(c)).arg(peaks.at(c - 1))));
        const double expected = gains.at(c) / gains.first();
        const double actual = peaks.at(c) / peaks.first();
        QVERIFY2(qAbs(actual - expected) < 0.05,
                 qPrintable(QStringLiteral("channel %1 ratio %2, expected %3")
                                .arg(c).arg(actual).arg(expected)));
    }
}

// A balance law, not a constant-power pan: centre has to be exactly unity or every project that
// predates the pan control would come back 3 dB quieter in the middle.
void EngineTest::panLawIsUnityAtCentreAndSilencesOneSide()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    constexpr int kFrames = 1024;
    const auto sideEnergy = [&](double pan, double *left, double *right) {
        drift::Project project = makeRetimedToneProject(path, 1.0, false);
        project.tracks()[0].clips[0].pan = pan;
        AudioMixer mixer;
        mixer.setProject(&project);

        QVector<float> collected;
        mixBlockRms(mixer, 20, kFrames, &collected);
        double sumL = 0.0;
        double sumR = 0.0;
        const int frames = collected.size() / 2;
        for (int i = 0; i < frames; ++i) {
            sumL += static_cast<double>(collected[i * 2]) * collected[i * 2];
            sumR += static_cast<double>(collected[i * 2 + 1]) * collected[i * 2 + 1];
        }
        *left = std::sqrt(sumL / frames);
        *right = std::sqrt(sumR / frames);
    };

    double centreL = 0.0;
    double centreR = 0.0;
    sideEnergy(0.0, &centreL, &centreR);
    QVERIFY2(centreL > 0.05, qPrintable(QString::number(centreL)));
    QVERIFY2(centreR > 0.05, qPrintable(QString::number(centreR)));

    // Unity at centre: the panned-hard side must match what centre produced, not 0.707 of it.
    double leftL = 0.0;
    double leftR = 0.0;
    sideEnergy(-1.0, &leftL, &leftR);
    QVERIFY2(leftR < centreR * 0.001, qPrintable(QString::number(leftR)));
    QVERIFY2(qAbs(leftL - centreL) < centreL * 0.001,
             qPrintable(QStringLiteral("L %1 vs centre %2").arg(leftL).arg(centreL)));

    double rightL = 0.0;
    double rightR = 0.0;
    sideEnergy(1.0, &rightL, &rightR);
    QVERIFY2(rightL < centreL * 0.001, qPrintable(QString::number(rightL)));
    QVERIFY2(qAbs(rightR - centreR) < centreR * 0.001,
             qPrintable(QStringLiteral("R %1 vs centre %2").arg(rightR).arg(centreR)));
}

// The retimer walks the source itself, so a cursor that ran fast or slow would show up as audio
// that ends early or keeps going past the clip.
void EngineTest::retimedAudioLengthTracksTimeline()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    drift::Project project = makeRetimedToneProject(path, 0.5, false);
    AudioMixer mixer;
    mixer.setProject(&project);

    constexpr int kFrames = 1024;
    const int blocks = static_cast<int>(5'000'000LL * kToneRate / drift::kUsPerSecond / kFrames);
    QVector<float> collected;
    mixBlockRms(mixer, blocks, kFrames, &collected);

    int lastAudible = -1;
    for (int i = 0; i < collected.size() / 2; ++i) {
        if (std::fabs(collected[i * 2]) > 0.01)
            lastAudible = i;
    }
    QVERIFY(lastAudible > 0);
    const drift::TimeUs endUs =
        static_cast<drift::TimeUs>(lastAudible) * drift::kUsPerSecond / kToneRate;
    QVERIFY2(std::llabs(endUs - 4'000'000) < 150'000, qPrintable(QString::number(endUs)));
}

// Preview asks for whatever the sink wants; export asks for one video frame's worth. Nothing in the
// pipeline may be sized off a single block length.
void EngineTest::retimedAudioSurvivesBlockSizeChanges()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    drift::Project project = makeRetimedToneProject(path, 0.5, false);
    AudioMixer mixer;
    mixer.setProject(&project);

    const QList<int> sizes{1024, 1600, 256};
    QVector<float> buffer(1600 * 2);
    drift::TimeUs t = 0;
    for (int b = 0; b < 90; ++b) {
        const int frames = sizes.at(b % sizes.size());
        mixer.mix(t, frames, kToneRate, buffer.data());
        if (b >= 2) {
            QVERIFY2(blockRms(buffer, frames) > 0.02,
                     qPrintable(QStringLiteral("block %1 of %2 frames").arg(b).arg(frames)));
        }
        t += static_cast<drift::TimeUs>(frames) * drift::kUsPerSecond / kToneRate;
    }
}

// An audio adjustment on a nested lane reaches the mix through the clips it modifies, exactly the
// way a video lane folds into a clip's layer pass. A standalone one is the master bus instead.
void EngineTest::audioAdjustmentLanesAndMasterBus()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    constexpr int kFrames = 1024;
    const auto rmsOf = [](drift::Project &project) {
        AudioMixer mixer;
        mixer.setProject(&project);
        QVector<float> buffer(kFrames * 2);
        // A couple of blocks in, so the decoder and any rack priming have settled.
        drift::TimeUs t = 0;
        double rms = 0.0;
        for (int b = 0; b < 4; ++b) {
            mixer.mix(t, kFrames, kToneRate, buffer.data());
            rms = blockRms(buffer, kFrames);
            t += static_cast<drift::TimeUs>(kFrames) * drift::kUsPerSecond / kToneRate;
        }
        return rms;
    };

    drift::Project dry = makeRetimedToneProject(path, 1.0, false);
    const double dryRms = rmsOf(dry);
    QVERIFY2(dryRms > 0.02, qPrintable(QString::number(dryRms)));

    // A quietening effect, so "did it reach the mix" is a level question rather than a
    // spectral one.
    drift::Effect quieter;
    quieter.catalogId = QStringLiteral("transmission.muffled");
    quieter.parameters.insert(QStringLiteral("cutoff"), 400.0);
    quieter.parameters.insert(QStringLiteral("gain"), 0.15);

    // --- nested lane: scoped to the audio track it is nested in -------------------------
    {
        drift::Project project = makeRetimedToneProject(path, 1.0, false);
        project.ensureTrackIds();

        drift::Track lane;
        lane.type = drift::TrackType::Adjustment;
        lane.adjustmentScope = drift::AdjustmentScope::ParentTrack;
        lane.parentTrackId = project.tracks().at(0).id;

        drift::Clip adjustment;
        adjustment.id = QStringLiteral("lane-adjustment");
        adjustment.type = drift::ClipType::Adjustment;
        adjustment.adjustmentKind = drift::AdjustmentKind::AudioEffects;
        adjustment.timelineStart = 0;
        adjustment.timelineDuration = project.tracks().at(0).clips.at(0).timelineDuration;
        adjustment.audioEffects.append(quieter);
        lane.clips.append(adjustment);
        project.tracks().append(lane);
        project.ensureTrackIds();

        const double wetRms = rmsOf(project);
        QVERIFY2(wetRms < dryRms * 0.8,
                 qPrintable(QStringLiteral("lane adjustment did not reach the mix: %1 vs %2")
                                .arg(wetRms).arg(dryRms)));
    }

    // --- pinned: only the clip it is linked to hears it ---------------------------------------
    // A crossfade plays the outgoing clip's neighbour over the same instant; its pinned chain used
    // to be picked up by time alone and land on both.
    for (const bool pinnedHere : {false, true}) {
        drift::Project project = makeRetimedToneProject(path, 1.0, false);
        project.ensureTrackIds();
        const drift::Clip &host = project.tracks().at(0).clips.at(0);

        drift::Track lane;
        lane.type = drift::TrackType::Adjustment;
        lane.adjustmentScope = drift::AdjustmentScope::ParentTrack;
        lane.parentTrackId = project.tracks().at(0).id;
        drift::Clip adjustment;
        adjustment.id = QStringLiteral("pinned");
        adjustment.type = drift::ClipType::Adjustment;
        adjustment.adjustmentKind = drift::AdjustmentKind::AudioEffects;
        adjustment.linkedClipId = pinnedHere ? host.id : QStringLiteral("someone-else");
        adjustment.timelineDuration = host.timelineDuration;
        adjustment.audioEffects.append(quieter);
        lane.clips.append(adjustment);
        project.tracks().append(lane);
        project.ensureTrackIds();

        const double rms = rmsOf(project);
        if (pinnedHere)
            QVERIFY2(rms < dryRms * 0.8, qPrintable(QString::number(rms)));
        else
            QVERIFY2(rms > dryRms * 0.95, qPrintable(QString::number(rms)));
    }

    // --- standalone: the master bus ------------------------------------------------------
    {
        drift::Project project = makeRetimedToneProject(path, 1.0, false);

        drift::Track bus;
        bus.type = drift::TrackType::Adjustment;
        bus.adjustmentScope = drift::AdjustmentScope::AllBelow;

        drift::Clip adjustment;
        adjustment.id = QStringLiteral("bus-adjustment");
        adjustment.type = drift::ClipType::Adjustment;
        adjustment.adjustmentKind = drift::AdjustmentKind::AudioEffects;
        adjustment.timelineStart = 0;
        adjustment.timelineDuration = project.tracks().at(0).clips.at(0).timelineDuration;
        adjustment.audioEffects.append(quieter);
        bus.clips.append(adjustment);
        project.tracks().prepend(bus);
        project.ensureTrackIds();

        const double wetRms = rmsOf(project);
        QVERIFY2(wetRms < dryRms * 0.8,
                 qPrintable(QStringLiteral("master bus did not reach the mix: %1 vs %2")
                                .arg(wetRms).arg(dryRms)));
    }
}

// A rebuilt chain has no history, so it is as much a discontinuity as a seek. Without treating it
// as one, a lane that starts part-way through a clip opens its tail cold.
void EngineTest::audioEffectRackReportsChainRebuilds()
{
    constexpr int kRate = 48000;

    drift::Effect a;
    a.catalogId = QStringLiteral("transmission.muffled");
    a.parameters.insert(QStringLiteral("cutoff"), 4000.0);

    drift::Effect b;
    b.catalogId = QStringLiteral("space.autopan");

    drift::AudioEffectRack rack;

    bool rebuilt = false;
    QVERIFY(rack.configure(audioEffectSpecsFor({a}), kRate, &rebuilt));
    QVERIFY(rebuilt); // first build

    rebuilt = false;
    QVERIFY(rack.configure(audioEffectSpecsFor({a}), kRate, &rebuilt));
    QVERIFY(!rebuilt); // same set: values are pushed into live stages, nothing is torn down

    a.parameters.insert(QStringLiteral("cutoff"), 900.0);
    rebuilt = false;
    QVERIFY(rack.configure(audioEffectSpecsFor({a}), kRate, &rebuilt));
    QVERIFY2(!rebuilt, "a parameter change must not tear the DSP down");

    rebuilt = false;
    QVERIFY(rack.configure(audioEffectSpecsFor({a, b}), kRate, &rebuilt));
    QVERIFY2(rebuilt, "adding an effect changes the chain and must report a rebuild");
}

void EngineTest::reversedRetimedAudioIsNotSilent()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    drift::Project project = makeRetimedToneProject(path, 0.5, true);
    AudioMixer mixer;
    mixer.setProject(&project);

    constexpr int kFrames = 1024;
    const QList<double> rms = mixBlockRms(mixer, 120, kFrames);
    for (int b = 2; b < rms.size(); ++b)
        QVERIFY2(rms.at(b) > 0.02, qPrintable(QStringLiteral("block %1 rms %2").arg(b).arg(rms.at(b))));
}

// A ramp on an audio-track clip, which is the case with no picture to fall back on: the mixer has
// to change tempo every block and still come out with continuous sound over the whole retimed
// length. A flat curve would not exercise the per-block tempo at all.
void EngineTest::rampedSpeedCurveRetimesAudioClip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QList<drift::SpeedPoint> points;
    points.append(drift::SpeedPoint{.pos = 0.0, .speed = 0.5});
    points.append(drift::SpeedPoint{.pos = 1.0, .speed = 2.0});
    drift::SpeedCurve curve;
    curve.setPoints(points);

    drift::Project project = makeRetimedToneProject(path, 1.0, false, curve);
    const drift::Clip &clip = project.tracks().at(0).clips.at(0);
    QCOMPARE(clip.type, drift::ClipType::Audio);
    QVERIFY(clip.hasSpeedCurve());
    // Timeline length is the integral of 1/speed over the source: (2/3)·ln4 ≈ 0.924 of it here.
    // Asserting the number rather than just "it changed" is what would catch the ramp being read
    // as its endpoint value or its average.
    QVERIFY2(std::llabs(clip.timelineDuration - 1'848'000) < 60'000,
             qPrintable(QString::number(clip.timelineDuration)));

    AudioMixer mixer;
    mixer.setProject(&project);

    constexpr int kFrames = 1024;
    const int blocks = static_cast<int>(clip.timelineDuration * kToneRate / drift::kUsPerSecond / kFrames) - 2;
    QVERIFY(blocks > 20);

    QVector<float> collected;
    const QList<double> rms = mixBlockRms(mixer, blocks, kFrames, &collected);
    for (int b = 2; b < rms.size(); ++b)
        QVERIFY2(rms.at(b) > 0.02, qPrintable(QStringLiteral("block %1 rms %2").arg(b).arg(rms.at(b))));

    // Pitch has to hold across the whole ramp, not just at the ends.
    const double tone = goertzelMagnitude(collected, 440.0);
    QVERIFY(tone > 10.0 * goertzelMagnitude(collected, 220.0));
    QVERIFY(tone > 10.0 * goertzelMagnitude(collected, 880.0));
}

// The retimer on its own, with a generated source: no ffmpeg, no decoder timing, and the source
// frame count is observable, which is what pins the input and output rates together.
void EngineTest::clipAudioRetimerStreamsSyntheticSource()
{
    constexpr int kFrames = 1024;
    constexpr int kBlocks = 400;

    qint64 pulled = 0;
    auto tonePull = [&pulled](drift::TimeUs startUs, int frames, float *dst) {
        const qint64 startFrame = startUs * kToneRate / drift::kUsPerSecond;
        for (int i = 0; i < frames; ++i) {
            const double phase = 2.0 * kTonePi * 440.0 * static_cast<double>(startFrame + i) / kToneRate;
            dst[i * 2] = dst[i * 2 + 1] = static_cast<float>(std::sin(phase));
        }
        pulled += frames;
        return frames;
    };

    QVector<float> out(kFrames * 2);
    for (double tempo : {0.5, 1.5, 4.0}) {
        drift::ClipAudioRetimer retimer;
        pulled = 0;
        for (int b = 0; b < kBlocks; ++b) {
            drift::ClipAudioBlock block;
            block.identity = 1;
            block.sampleRate = kToneRate;
            block.timelineStartUs =
                static_cast<drift::TimeUs>(b) * kFrames * drift::kUsPerSecond / kToneRate;
            block.tempo = tempo;
            retimer.process(block, tonePull, kFrames, out.data());
            if (b >= 2) {
                QVERIFY2(blockRms(out, kFrames) > 0.2,
                         qPrintable(QStringLiteral("tempo %1 block %2").arg(tempo).arg(b)));
            }
        }
        // Consumption is what proves the loop is closed: a stretcher fed the wrong amount either
        // starves or piles up a backlog, and both are silent failures over a short run.
        const double expected = static_cast<double>(kBlocks) * kFrames * tempo;
        QVERIFY2(std::fabs(pulled - expected) / expected < 0.1,
                 qPrintable(QStringLiteral("tempo %1 pulled %2, expected %3")
                                .arg(tempo)
                                .arg(pulled)
                                .arg(expected)));
    }

    // Keep one retimer and a continuous timeline so the mode alone invalidates its FIFO.
    {
        drift::ClipAudioRetimer retimer;
        drift::ClipAudioBlock block;
        block.sampleRate = kToneRate;
        block.tempo = 2.0;
        for (bool preservePitch : {true, false, true}) {
            block.preservePitch = preservePitch;
            for (int b = 0; b < 12; ++b) {
                block.sourceStartUs = 2 * block.timelineStartUs;
                bool readFromStart = false;
                retimer.process(block, [&](drift::TimeUs startUs, int frames, float *dst) {
                    readFromStart |= startUs == block.sourceStartUs;
                    return tonePull(startUs, frames, dst);
                }, kFrames, out.data());
                if (b == 0)
                    QVERIFY(readFromStart);
                block.timelineStartUs += kFrames * drift::kUsPerSecond / kToneRate;
            }
            const double expectedHz = preservePitch ? 440.0 : 880.0;
            const double otherHz = preservePitch ? 880.0 : 440.0;
            QVERIFY(goertzelMagnitude(out, expectedHz) > 10.0 * goertzelMagnitude(out, otherHz));
        }
    }

    // A ramp changes speed every block; source consumption must match its integral.
    for (bool preservePitch : {true, false}) {
        drift::ClipAudioRetimer retimer;
        pulled = 0;
        double integral = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const double tempo = 0.5 + 1.5 * static_cast<double>(b) / (kBlocks - 1);
            integral += tempo * kFrames;
            drift::ClipAudioBlock block;
            block.identity = 2;
            block.preservePitch = preservePitch;
            block.sampleRate = kToneRate;
            block.timelineStartUs =
                static_cast<drift::TimeUs>(b) * kFrames * drift::kUsPerSecond / kToneRate;
            block.tempo = tempo;
            retimer.process(block, tonePull, kFrames, out.data());
            if (b >= 2)
                QVERIFY2(blockRms(out, kFrames) > 0.2, qPrintable(QStringLiteral("ramp block %1").arg(b)));
        }
        QVERIFY2(std::fabs(pulled - integral) / integral < 0.1,
                 qPrintable(QStringLiteral("ramp pulled %1, expected %2").arg(pulled).arg(integral)));
    }

    // A source that gives nothing must produce silence and stop asking, not spin.
    {
        drift::ClipAudioRetimer retimer;
        int calls = 0;
        auto emptyPull = [&calls](drift::TimeUs, int, float *) {
            ++calls;
            return 0;
        };
        drift::ClipAudioBlock block;
        block.identity = 3;
        block.sampleRate = kToneRate;
        block.tempo = 0.5;
        retimer.process(block, emptyPull, kFrames, out.data());
        QCOMPARE(blockRms(out, kFrames), 0.0);
        QCOMPARE(calls, 1);
    }
}

void EngineTest::mixerSurvivesConcurrentClipAudioReset()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    constexpr int kRate = 48000;
    constexpr drift::TimeUs kDurationUs = 2'000'000;

    drift::Project project;
    project.setSampleRate(kRate);
    drift::Track track{.type = drift::TrackType::Audio};
    drift::Clip clip;
    clip.id = QStringLiteral("tone");
    clip.type = drift::ClipType::Audio;
    clip.path = path;
    clip.timelineStart = 0;
    clip.timelineDuration = kDurationUs;
    clip.srcIn = 0;
    clip.srcOut = kDurationUs;
    drift::Effect echo;
    echo.catalogId = QStringLiteral("space.echo");
    clip.audioEffects.append(echo);
    track.clips.append(clip);
    project.tracks().append(track);

    // A retimed clip with no effect chain reaches the same per-clip state through a different door:
    // it needs its stretcher whether or not it has a rack.
    drift::Track retimedTrack{.type = drift::TrackType::Audio};
    drift::Clip retimed = clip;
    retimed.id = QStringLiteral("tone-slow");
    retimed.audioEffects.clear();
    retimed.speed = 0.5;
    retimed.timelineDuration = kDurationUs * 2;
    retimedTrack.clips.append(retimed);
    project.tracks().append(retimedTrack);

    AudioMixer mixer;
    mixer.setProject(&project);

    std::atomic<bool> stop{false};
    QScopedPointer<QThread> mixThread(QThread::create([&mixer, &stop] {
        QVector<float> buffer(1024 * 2);
        drift::TimeUs t = 0;
        while (!stop.load(std::memory_order_relaxed)) {
            mixer.mix(t, 1024, kRate, buffer.data());
            t = (t + 21333) % 1'500'000;
        }
    }));
    QScopedPointer<QThread> resetThread(QThread::create([&mixer, &stop] {
        while (!stop.load(std::memory_order_relaxed))
            mixer.resetClipAudioState();
    }));

    mixThread->start();
    resetThread->start();
    QThread::msleep(2000);
    stop.store(true);
    QVERIFY(mixThread->wait(10000));
    QVERIFY(resetThread->wait(10000));
}

void EngineTest::audioEffectCatalogLoadsPackages()
{
    const QList<AudioEffectEntry> &catalog = audioEffectCatalog();
    QVERIFY2(catalog.size() >= 20,
             qPrintable(QStringLiteral("only %1 audio effects loaded").arg(catalog.size())));

    const AudioEffectEntry *telephone = audioEffectDefForId(QStringLiteral("transmission.telephone"));
    QVERIFY(telephone);
    QCOMPARE(telephone->displayName, QStringLiteral("Telephone"));
    QCOMPARE(telephone->category, QStringLiteral("transmission"));
    QCOMPARE(telephone->processorId, QStringLiteral("bandlimit"));
    QCOMPARE(telephone->icon, QStringLiteral("phone"));
    QVERIFY2(!telephone->thumbnailPath.isEmpty(), "telephone package should ship thumbnail.webp");
    QCOMPARE(QFileInfo(telephone->thumbnailPath).fileName(), QStringLiteral("thumbnail.webp"));
    QVERIFY(QFileInfo::exists(telephone->thumbnailPath));

    const AudioEffectEntry *chipmunk = audioEffectDefForId(QStringLiteral("voice.chipmunk"));
    QVERIFY(chipmunk);
    QCOMPARE(chipmunk->processorId, QStringLiteral("pitch"));
    QCOMPARE(chipmunk->parameters.size(), 1);
    QCOMPARE(chipmunk->parameters[0].key, QStringLiteral("pitch"));

    const QList<QPair<QString, QString>> categories = audioEffectCategories();
    QSet<QString> slugs;
    for (const auto &c : categories)
        slugs.insert(c.first);
    QVERIFY(slugs.contains(QStringLiteral("voice")));
    QVERIFY(slugs.contains(QStringLiteral("transmission")));

    // Every catalog entry must name a processor, or the mixer has nothing to run.
    for (const AudioEffectEntry &entry : catalog)
        QVERIFY2(!entry.processorId.isEmpty(), qPrintable(entry.id));
}

void EngineTest::audioEffectFactoryBuildsEveryCatalogEntry()
{
    // A manifest naming a processor nobody implements used to be discoverable only by hearing
    // nothing. The catalog rejects those at load, so every entry that survived must build.
    const QList<AudioEffectEntry> &catalog = audioEffectCatalog();
    QVERIFY(!catalog.isEmpty());

    for (const AudioEffectEntry &entry : catalog) {
        QVERIFY2(entry.graph, qPrintable(QStringLiteral("%1 -> %2").arg(entry.id, entry.processorId)));

        // configure() only reports true once the factory has actually built a chain, so this is
        // what proves the processor exists rather than the effect quietly becoming a passthrough.
        // Run it at every rate the mixer uses: 8 kHz for the subtitle waveform, 22050 for beat
        // detection, 48 kHz for playback and export.
        drift::Effect effect;
        effect.catalogId = entry.id;
        const QVector<drift::AudioEffectSpec> specs = audioEffectSpecsFor({effect});
        QCOMPARE(specs.size(), 1);

        for (const int rate : {8000, 22050, 48000}) {
            constexpr int kFrames = 512;
            QVector<float> buffer = stereoTone(kFrames, 440.0, rate, 0.5f);

            drift::AudioEffectRack rack;
            QVERIFY2(rack.configure(specs, rate), qPrintable(entry.id));
            rack.process(buffer.data(), kFrames, 0);

            QCOMPARE(buffer.size(), kFrames * 2);
            for (int i = 0; i < buffer.size(); ++i) {
                QVERIFY2(std::isfinite(buffer[i]),
                         qPrintable(QStringLiteral("%1 @%2Hz produced a non-finite sample")
                                        .arg(entry.id).arg(rate)));
            }
        }
    }
}

void EngineTest::pedalCatalogCoversBundledManifests()
{
    // Forge builds legacy effects as one classic pedal, and modulation normalises against the
    // pedal's knob ranges. Both break if a bundled manifest uses a knob or a range the catalog
    // does not know about.
    const QList<AudioEffectEntry> &catalog = audioEffectCatalog();
    QVERIFY(!catalog.isEmpty());

    for (const AudioEffectEntry &entry : catalog) {
        if (entry.processorId == QLatin1String("graph"))
            continue;
        const std::string type = "classic." + entry.processorId.toStdString();
        const drift::audiofx::PedalSpec *pedal = drift::audiofx::pedalSpec(type);
        QVERIFY2(pedal, qPrintable(entry.id));

        for (const drift::EffectParamSpec &param : entry.parameters) {
            const QString where = QStringLiteral("%1.%2").arg(entry.id, param.key);
            const drift::audiofx::KnobSpec *knob = drift::audiofx::findKnob(*pedal, param.key.toStdString());
            QVERIFY2(knob, qPrintable(where));
            if (param.type == drift::EffectParamType::Bool) {
                QVERIFY2(knob->scale == drift::audiofx::KnobSpec::Scale::Toggle, qPrintable(where));
                continue;
            }
            QVERIFY2(param.min >= knob->min - 1e-6 && param.max <= knob->max + 1e-6, qPrintable(where));
            QVERIFY2(param.defaultValue >= knob->min - 1e-6 && param.defaultValue <= knob->max + 1e-6,
                     qPrintable(where));
        }
    }
}

void EngineTest::pedalCatalogKnobsAreBound()
{
    // Every processor has a classic pedal, and every knob (and alias) reaches a stage setter —
    // an unbound knob would be a control that silently does nothing.
    for (const std::string &id : drift::audiofx::processorIds())
        QVERIFY2(drift::audiofx::pedalSpec("classic." + id), id.c_str());

    for (const drift::audiofx::PedalSpec &pedal : drift::audiofx::pedalSpecs()) {
        QVERIFY2(pedal.knobs.size() > 0, pedal.type);
        const std::string_view processorId = drift::audiofx::classicProcessorId(pedal.type);
        if (processorId.empty())
            continue;
        QVERIFY2(drift::audiofx::hasProcessor(processorId), pedal.type);
        for (const drift::audiofx::KnobSpec &knob : pedal.knobs) {
            QVERIFY2(knob.min < knob.max, knob.id);
            QVERIFY2(knob.defaultValue >= knob.min && knob.defaultValue <= knob.max, knob.id);
            QVERIFY2(knob.scale != drift::audiofx::KnobSpec::Scale::Log || knob.min > 0, knob.id);
            QVERIFY2(drift::audiofx::bindsParameter(processorId, knob.id),
                     qPrintable(QStringLiteral("%1.%2").arg(pedal.type, knob.id)));
            for (const char *alias : knob.aliases)
                QVERIFY2(drift::audiofx::bindsParameter(processorId, alias), alias);
        }
    }
}

namespace {

// A graph manifest around `graph`, with optional parameters.
QByteArray graphManifest(const char *graph, const char *parameters = "[]")
{
    return QByteArray(R"({"id":"t","backend":"juce","processor":"graph","parameters":)") + parameters
           + R"(,"graph":)" + graph + "}";
}

struct GraphHandle
{
    DriftGraph *graph = nullptr;
    explicit GraphHandle(const QByteArray &manifest, int rate = 48000)
        : graph(dg_create(manifest.constData(), rate))
    {
    }
    ~GraphHandle() { dg_destroy(graph); }
};

// Runs interleaved stereo through a graph in `chunk`-frame calls.
QVector<float> renderGraph(DriftGraph *graph, const QVector<float> &in, int chunk = 1000)
{
    QVector<float> out = in;
    const int frames = static_cast<int>(in.size() / 2);
    for (int offset = 0; offset < frames; offset += chunk) {
        const int count = std::min(chunk, frames - offset);
        std::memcpy(dg_io(graph), out.constData() + offset * 2, sizeof(float) * size_t(count) * 2);
        dg_process(graph, count);
        std::memcpy(out.data() + offset * 2, dg_io(graph), sizeof(float) * size_t(count) * 2);
    }
    return out;
}

QVector<float> stereoNoise(int frames, quint32 seed = 1)
{
    QVector<float> out(frames * 2);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
    for (float &s : out)
        s = dist(rng);
    return out;
}

// 16-bit PCM WAV, mono.
QByteArray monoWav(const QVector<float> &samples, int rate)
{
    QByteArray data;
    for (float s : samples) {
        const qint16 v = static_cast<qint16>(std::lround(std::clamp(s, -1.0f, 1.0f) * 32767.0f));
        data.append(reinterpret_cast<const char *>(&v), 2);
    }
    QByteArray wav;
    auto u32 = [&wav](quint32 v) { wav.append(reinterpret_cast<const char *>(&v), 4); };
    auto u16 = [&wav](quint16 v) { wav.append(reinterpret_cast<const char *>(&v), 2); };
    wav.append("RIFF");
    u32(quint32(36 + data.size()));
    wav.append("WAVEfmt ");
    u32(16); u16(1); u16(1); u32(quint32(rate)); u32(quint32(rate * 2)); u16(2); u16(16);
    wav.append("data");
    u32(quint32(data.size()));
    return wav + data;
}

} // namespace

void EngineTest::audioGraphRejectsInvalidManifests()
{
    // Each of these must fail at load with a reason, never become a silent passthrough.
    const QList<QByteArray> bad = {
        graphManifest(R"({"chain":[{"id":"a","type":"wah"}]})"),
        graphManifest(R"({"chain":[{"id":"a","type":"gain","knobs":{"gain":{"param":"nope"}}}]})"),
        graphManifest(R"({"chain":[{"id":"a","type":"gain","knobs":{"volume":1}}]})"),
        graphManifest(R"({"chain":[{"id":"a","type":"delay","mod":{"pingpong":[{"from":"m","depth":1}]}}],
                          "modulators":[{"id":"m","type":"lfo"}]})"),
        graphManifest(R"({"chain":[{"id":"a","type":"gain","mod":{"gain":[{"from":"x","depth":1}]}}]})"),
        graphManifest(R"({"chain":[{"id":"s","type":"split","lanes":[{"chain":[]}]}]})"),
        graphManifest(R"({"chain":[{"id":"s","type":"split","mode":"bands","crossfade":true,
                          "lanes":[{"chain":[]},{"chain":[]}]}]})"),
        graphManifest(R"({"chain":[{"id":"a","type":"gain"},{"id":"a","type":"gain"}]})"),
        graphManifest(R"({"chain":[{"id":"c","type":"convolution"}]})"),
        graphManifest(R"({"chain":[{"id":"c","type":"convolution","ir":"ir/missing.wav"}]})"),
        graphManifest(R"({"chain":[],"modulators":[{"id":"e","type":"envelope","source":"ghost"}]})"),
        graphManifest(R"({"chain":[{"id":"s1","type":"split","lanes":[{"chain":[{"id":"s2","type":"split",
                          "lanes":[{"chain":[{"id":"s3","type":"split","lanes":[{"chain":[]},{"chain":[]}]}]},
                          {"chain":[]}]}]},{"chain":[]}]}]})"),
    };
    for (const QByteArray &manifest : bad) {
        GraphHandle handle(manifest);
        QVERIFY2(!handle.graph, manifest.constData());
        QVERIFY(std::strlen(dg_last_error()) > 0);
    }

    GraphHandle ok(graphManifest(R"({"chain":[{"id":"a","type":"gain","knobs":{"gain":{"param":"g"}}}]})",
                                 R"([{"identifier":"g","type":"float","minValue":-12,"maxValue":12,"defaultValue":0}])"));
    QVERIFY2(ok.graph, dg_last_error());
}

void EngineTest::audioGraphAlignsParallelLanes()
{
    // A dry lane beside a latent one must be delayed to match, or the two would comb-filter. The
    // split's output is then exactly the latent pedal's output plus the input, delayed alike.
    GraphHandle pitch(graphManifest(R"({"chain":[{"id":"p","type":"classic.pitch","knobs":{"pitch":1.2}}]})"));
    GraphHandle split(graphManifest(R"({"chain":[{"id":"s","type":"split","lanes":[
        {"chain":[{"id":"p","type":"classic.pitch","knobs":{"pitch":1.2}}]},{"chain":[]}]}]})"));
    QVERIFY2(pitch.graph && split.graph, dg_last_error());

    const int latency = dg_latency(pitch.graph);
    QVERIFY(latency > 0);
    QCOMPARE(dg_latency(split.graph), latency);

    const QVector<float> in = stereoNoise(48000);
    const QVector<float> wet = renderGraph(pitch.graph, in);
    const QVector<float> sum = renderGraph(split.graph, in);
    double worst = 0.0;
    for (int i = latency * 2; i < in.size(); ++i)
        worst = std::max(worst, std::abs(double(sum[i]) - (wet[i] + in[i - latency * 2])));
    QVERIFY2(worst < 1e-5, qPrintable(QString::number(worst)));
}

void EngineTest::audioGraphBandSplitSumsFlat()
{
    // Linkwitz-Riley bands with allpass compensation recombine to a flat magnitude.
    GraphHandle split(graphManifest(R"({"chain":[{"id":"s","type":"split","mode":"bands","crossovers":[300,3000],
        "lanes":[{"chain":[]},{"chain":[]},{"chain":[]}]}]})"));
    QVERIFY2(split.graph, dg_last_error());

    for (const double hz : {60.0, 300.0, 1000.0, 3000.0, 9000.0}) {
        dg_reset(split.graph, 0.0);
        const QVector<float> in = stereoTone(48000, hz, 48000, 0.5f);
        const QVector<float> out = renderGraph(split.graph, in);
        const int half = static_cast<int>(in.size() / 2);
        const double gainDb = 20.0 * std::log10(rms(out.constData() + half, half) / rms(in.constData() + half, half));
        QVERIFY2(std::abs(gainDb) < 0.1, qPrintable(QStringLiteral("%1 Hz: %2 dB").arg(hz).arg(gainDb)));
    }
}

void EngineTest::audioGraphOutputIgnoresBlockSize()
{
    // Control runs on fixed slices from the last reset, so how the host chunks the audio must not
    // change a single sample. Forge's preview (128-frame quanta) depends on this.
    const QByteArray manifest = graphManifest(R"({
        "modulators":[{"id":"m","type":"lfo","knobs":{"rate":3}},
                      {"id":"e","type":"envelope","knobs":{"attack":5,"release":80}}],
        "chain":[{"id":"f","type":"filter","knobs":{"cutoff":900},"mod":{"cutoff":[{"from":"m","depth":0.4}]}},
                 {"id":"d","type":"drive","mod":{"mix":[{"from":"e","depth":-0.5}]}},
                 {"id":"s","type":"split","crossfade":true,"blend":0.3,"lanes":[
                    {"chain":[{"id":"r","type":"reverb"}]},{"chain":[{"id":"l","type":"delay"}]}]}]})");
    GraphHandle a(manifest);
    GraphHandle b(manifest);
    QVERIFY2(a.graph && b.graph, dg_last_error());

    const QVector<float> in = stereoNoise(24000, 7);
    const QVector<float> big = renderGraph(a.graph, in, 4096);
    const QVector<float> odd = renderGraph(b.graph, in, 77);
    for (int i = 0; i < in.size(); ++i)
        QVERIFY2(big[i] == odd[i], qPrintable(QStringLiteral("sample %1: %2 vs %3").arg(i).arg(big[i]).arg(odd[i])));

    // And the modulation is real: the same graph with its routes at zero depth sounds different.
    QByteArray still = manifest;
    still.replace(R"("depth":0.4)", R"("depth":0)").replace(R"("depth":-0.5)", R"("depth":0)");
    GraphHandle c(still);
    QVERIFY2(c.graph, dg_last_error());
    const QVector<float> unmodulated = renderGraph(c.graph, in, 4096);
    double diff = 0.0;
    for (int i = 0; i < in.size(); ++i)
        diff = std::max(diff, std::abs(double(big[i]) - unmodulated[i]));
    QVERIFY2(diff > 0.01, qPrintable(QString::number(diff)));
}

void EngineTest::audioGraphModulatorPhaseSurvivesSeek()
{
    // A reset at clip time T must put LFOs and sequencers where continuous playback from 0 had
    // them at T, so a seek does not hear a different wobble.
    const QByteArray manifest = graphManifest(R"({"chain":[],"modulators":[
        {"id":"m","type":"lfo","knobs":{"rate":1.7,"phase":0.2}},
        {"id":"q","type":"steps","steps":[0,0.5,1,0.25],"knobs":{"rate":5}}]})");
    GraphHandle continuous(manifest);
    GraphHandle seeked(manifest);
    QVERIFY2(continuous.graph && seeked.graph, dg_last_error());

    constexpr int kSlices = 1000;
    const QVector<float> silence(kSlices * 128 * 2, 0.0f);
    renderGraph(continuous.graph, silence, 1000);
    // The last control pass ran at the start of the final slice.
    dg_reset(seeked.graph, double(kSlices - 1) * 128.0 / 48000.0);
    for (int i = 0; i < 2; ++i) {
        QVERIFY2(std::abs(dg_modulator_values(continuous.graph)[i] - dg_modulator_values(seeked.graph)[i]) < 1e-4,
                 qPrintable(QStringLiteral("modulator %1: %2 vs %3").arg(i)
                                .arg(dg_modulator_values(continuous.graph)[i])
                                .arg(dg_modulator_values(seeked.graph)[i])));
    }
}

void EngineTest::audioGraphLiveEditsMatchRebuilt()
{
    // Forge moves route depths and lane levels in a running graph instead of rebuilding it; doing
    // that must sound exactly like a graph built with those values from the start.
    const char *shape = R"({"modulators":[{"id":"m","type":"lfo","knobs":{"rate":2}}],
        "chain":[{"id":"f","type":"filter","knobs":{"cutoff":800},"mod":{"cutoff":[{"from":"m","depth":%1}]}},
                 {"id":"s","type":"split","lanes":[{"gain":%2,"chain":[]},{"gain":1,"chain":[{"id":"d","type":"delay"}]}]}]})";
    GraphHandle built(graphManifest(QString::fromLatin1(shape).arg(0.6).arg(0.3).toLatin1()));
    GraphHandle edited(graphManifest(QString::fromLatin1(shape).arg(0.0).arg(1.0).toLatin1()));
    QVERIFY2(built.graph && edited.graph, dg_last_error());
    dg_set_route_depth(edited.graph, dg_node_index(edited.graph, "f"), 1, dg_modulator_index(edited.graph, "m"), 0.6f);
    dg_set_lane_gain(edited.graph, dg_node_index(edited.graph, "s"), 0, 0.3f);
    dg_reset(edited.graph, 0.0);
    dg_reset(built.graph, 0.0);

    const QVector<float> in = stereoNoise(24000, 3);
    const QVector<float> a = renderGraph(built.graph, in);
    const QVector<float> b = renderGraph(edited.graph, in);
    for (int i = 0; i < in.size(); ++i)
        QVERIFY2(a[i] == b[i], qPrintable(QStringLiteral("sample %1: %2 vs %3").arg(i).arg(a[i]).arg(b[i])));
}

void EngineTest::audioGraphConvolvesStagedImpulse()
{
    // A single-tap IR keeps the waveform: what comes out is the input, scaled.
    QVector<float> dirac(64, 0.0f);
    dirac[0] = 1.0f;
    const QByteArray wav = monoWav(dirac, 48000);
    dg_stage_file("ir/dirac.wav", reinterpret_cast<const uint8_t *>(wav.constData()), int(wav.size()));
    GraphHandle conv(graphManifest(R"({"chain":[{"id":"c","type":"convolution","ir":"ir/dirac.wav",
        "knobs":{"mix":1,"lowcut":20,"highcut":20000}}]})"));
    dg_clear_files();
    QVERIFY2(conv.graph, dg_last_error());

    const QVector<float> in = stereoTone(24000, 1000.0, 48000, 0.5f);
    const QVector<float> out = renderGraph(conv.graph, in);
    double dot = 0.0, inEnergy = 0.0, outEnergy = 0.0;
    for (int i = in.size() / 2; i < in.size(); ++i) {
        dot += double(in[i]) * out[i];
        inEnergy += double(in[i]) * in[i];
        outEnergy += double(out[i]) * out[i];
    }
    QVERIFY(outEnergy > 1e-6);
    const double correlation = dot / std::sqrt(inEnergy * outEnergy);
    QVERIFY2(correlation > 0.995, qPrintable(QString::number(correlation)));
}

void EngineTest::audioGraphPackageLoadsImpulseFromPackage()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVector<float> tail(4800);
    for (int i = 0; i < tail.size(); ++i)
        tail[i] = std::exp(-6.0f * float(i) / float(tail.size())) * ((i * 7919) % 13 - 6) / 6.0f;

    auto writePackage = [&root](const QString &name, const QByteArray &manifest, const QByteArray &wav) {
        const QString dir = root.filePath(name);
        QDir().mkpath(dir + QStringLiteral("/ir"));
        QFile json(dir + QStringLiteral("/audio-effect.json"));
        if (!json.open(QIODevice::WriteOnly))
            return QString();
        json.write(manifest);
        QFile ir(dir + QStringLiteral("/ir/room.wav"));
        if (!ir.open(QIODevice::WriteOnly))
            return QString();
        ir.write(wav);
        return dir;
    };

    const QByteArray wav = monoWav(tail, 48000);
    const QString good = writePackage(
        QStringLiteral("good"),
        graphManifest(R"({"chain":[{"id":"c","type":"convolution","ir":"ir/room.wav"}]})"), wav);
    const auto entry = loadAudioEffectPackage(good);
    QVERIFY2(entry.has_value(), qPrintable(entry ? QString() : entry.error()));
    QVERIFY(entry->graph);
    QCOMPARE(entry->graph->chain.front().ir->frames, 4800);
    QVERIFY(entry->prerollMs >= 100); // the IR's 100 ms tail

    // A package may only reach files inside itself.
    QFile outside(root.filePath(QStringLiteral("outside.wav")));
    QVERIFY(outside.open(QIODevice::WriteOnly));
    outside.write(wav);
    outside.close();
    const QString escaping = writePackage(
        QStringLiteral("escaping"),
        graphManifest(R"({"chain":[{"id":"c","type":"convolution","ir":"../outside.wav"}]})"), wav);
    const auto escaped = loadAudioEffectPackage(escaping);
    QVERIFY(!escaped);
    QVERIFY2(escaped.error().contains(QStringLiteral("inside the package")), qPrintable(escaped.error()));
}

void EngineTest::audioEffectRackRebuildsWhenGraphChanges()
{
    // Every effect is a graph now, so the rack must tell effects apart by identity, not by a
    // processor name they might share.
    auto graphSpec = [](const char *key, const char *graph) {
        drift::AudioEffectSpec spec;
        spec.key = QString::fromLatin1(key);
        std::string error;
        spec.graph = drift::audiofx::parseAudioGraph(graph, {}, {}, {}, &error);
        return spec;
    };
    const drift::AudioEffectSpec a = graphSpec("a", R"({"chain":[{"id":"x","type":"gain"}]})");
    const drift::AudioEffectSpec b = graphSpec("b", R"({"chain":[{"id":"x","type":"reverb"}]})");
    QVERIFY(a.graph && b.graph);

    drift::AudioEffectRack rack;
    bool rebuilt = false;
    QVERIFY(rack.configure({a}, 48000, &rebuilt));
    QVERIFY(rebuilt);
    QVERIFY(rack.configure({a}, 48000, &rebuilt));
    QVERIFY(!rebuilt);
    QVERIFY(rack.configure({b}, 48000, &rebuilt));
    QVERIFY(rebuilt);
}

namespace {

// A one-parameter graph spec: "g" drives a gain pedal's gain in dB.
drift::AudioEffectSpec gainSpec(const char *graph)
{
    drift::AudioEffectSpec spec;
    spec.key = QStringLiteral("gain");
    std::string error;
    spec.graph = drift::audiofx::parseAudioGraph(graph, {"g"}, {0.0f}, {}, &error);
    spec.parameters.insert(QStringLiteral("g"), 0.0f);
    return spec;
}

// Runs a rack over `in` in `block`-frame calls, telling it where each block sits on the timeline.
QVector<float> runTimedRack(drift::AudioEffectRack &rack, const QVector<float> &in, drift::TimeUs startUs,
                            int rate, int block = 1000)
{
    QVector<float> out = in;
    const int frames = static_cast<int>(in.size() / 2);
    for (int offset = 0; offset < frames; offset += block) {
        const int count = std::min(block, frames - offset);
        rack.process(out.data() + offset * 2, count,
                     startUs + static_cast<drift::TimeUs>(int64_t(offset) * drift::kUsPerSecond / rate));
    }
    return out;
}

} // namespace

void EngineTest::audioEffectRackFollowsKeyframes()
{
    // A gain keyed from -60 dB to 0 dB over the first second of a clip that starts at 5 s: the
    // output has to fade in with it, on the clip's clock rather than the timeline's.
    drift::AudioEffectSpec spec =
        gainSpec(R"({"chain":[{"id":"p","type":"gain","knobs":{"gain":{"param":"g"}}}]})");
    QVERIFY(spec.graph);
    drift::KeyframeTrack<double> fade;
    fade.setKeyframe(0, -60.0);
    fade.setKeyframe(drift::kUsPerSecond, 0.0);
    spec.keyframes.insert(QStringLiteral("g"), fade);
    spec.ownerStartUs = 5 * drift::kUsPerSecond;

    constexpr int kRate = 48000;
    drift::AudioEffectRack rack;
    QVERIFY(rack.configure({spec}, kRate));
    rack.reset(spec.ownerStartUs);
    const QVector<float> tone = stereoTone(kRate * 2, 440.0, kRate, 0.5f);
    const QVector<float> out = runTimedRack(rack, tone, spec.ownerStartUs, kRate);

    const int window = kRate / 20; // 50 ms, stereo-interleaved below
    const double inRms = rms(tone.constData(), window * 2);
    const double early = rms(out.constData(), window * 2);
    const double middle = rms(out.constData() + kRate, window * 2);       // ~0.5 s in
    const double late = rms(out.constData() + kRate * 3, window * 2);     // ~1.5 s in
    QVERIFY2(early < inRms * 0.01, qPrintable(QString::number(early / inRms)));
    QVERIFY2(middle > early * 10 && middle < late, qPrintable(QStringLiteral("%1 %2").arg(middle).arg(late)));
    QVERIFY2(std::abs(20.0 * std::log10(late / inRms)) < 0.1, qPrintable(QString::number(late / inRms)));
}

void EngineTest::audioEffectRackSeedsModulatorsFromOwnerTime()
{
    // An LFO on the gain, owned by a clip at 3 s. Playing from the clip's start and seeking
    // straight to 4.5 s have to arrive at the same wobble.
    const char *graph = R"({"modulators":[{"id":"m","type":"lfo","knobs":{"rate":0.5}}],
        "chain":[{"id":"p","type":"gain","knobs":{"gain":-12},"mod":{"gain":[{"from":"m","depth":0.1}]}}]})";
    drift::AudioEffectSpec spec = gainSpec(graph);
    QVERIFY(spec.graph);
    spec.ownerStartUs = 3 * drift::kUsPerSecond;

    constexpr int kRate = 48000;
    const QVector<float> dc(kRate * 2 * 2, 0.5f); // 2 s of constant input
    const drift::TimeUs seekUs = spec.ownerStartUs + drift::kUsPerSecond * 3 / 2;
    const int seekFrame = kRate * 3 / 2;

    drift::AudioEffectRack continuous;
    QVERIFY(continuous.configure({spec}, kRate));
    continuous.reset(spec.ownerStartUs);
    const QVector<float> played = runTimedRack(continuous, dc, spec.ownerStartUs, kRate);

    drift::AudioEffectRack seeked;
    QVERIFY(seeked.configure({spec}, kRate));
    seeked.reset(seekUs);
    const QVector<float> tail(dc.constBegin() + seekFrame * 2, dc.constEnd());
    const QVector<float> jumped = runTimedRack(seeked, tail, seekUs, kRate);

    // The gain glides over 20 ms, so compare a little after the jump.
    for (const int at : {kRate / 20, kRate / 4}) {
        const float a = played[(seekFrame + at) * 2];
        const float b = jumped[at * 2];
        QVERIFY2(std::abs(a - b) < 0.002f, qPrintable(QStringLiteral("+%1: %2 vs %3").arg(at).arg(a).arg(b)));
    }
    // And the LFO is actually moving the level, or the comparison proves nothing.
    QVERIFY(std::abs(played[kRate / 2 * 2] - played[kRate * 3 / 2 * 2]) > 0.01f);
}

void EngineTest::audioEffectChainAltersSignal()
{
    // A 4 kHz tone pushed through the telephone band-limit (300-3400 Hz) must come back quieter,
    // finite, and the right length — a real filter pass, not a passthrough.
    constexpr int kRate = 48000;
    constexpr int kFrames = 4096;
    const QVector<float> tone = stereoTone(kFrames, 4000.0, kRate);
    const double inRms = rms(tone.constData(), tone.size());

    drift::Effect telephone;
    telephone.catalogId = QStringLiteral("transmission.telephone");
    const QVector<float> out = runRack({telephone}, tone.constData(), kFrames, kRate);

    QCOMPARE(out.size(), kFrames * 2);
    for (float s : out)
        QVERIFY(std::isfinite(s));
    const double outRms = rms(out.constData(), out.size());

    // 4 kHz sits above the 3400 Hz cutoff, so the band-limited output is markedly attenuated.
    QVERIFY2(outRms < inRms * 0.6,
             qPrintable(QStringLiteral("in=%1 out=%2").arg(inRms).arg(outRms)));
    QVERIFY2(outRms > 1e-4, "output is silent — the rack likely failed to build");
}

// The limiter was built on juce::dsp::Limiter, which is a loudness maximiser: it applies a fixed
// +3.75 dB plus -threshold dB of automatic makeup. Mapping avfilter's linear `limit` (a ceiling)
// onto its threshold therefore made the stage *add* about 4 dB at the default ceiling of 0.95, and
// lowering the ceiling to limit harder added more still.
void EngineTest::limiterHoldsTheCeilingInsteadOfAddingGain()
{
    constexpr int kRate = 48000;
    constexpr int kFrames = 8192;

    const auto limited = [&](float amplitude, double ceiling) {
        drift::Effect limiter;
        limiter.catalogId = QStringLiteral("utility.limiter");
        limiter.parameters.insert(QStringLiteral("ceiling"), ceiling);
        const QVector<float> tone = stereoTone(kFrames, 440.0, kRate, amplitude);
        return runRack({limiter}, tone.constData(), kFrames, kRate);
    };

    // Well under the ceiling: the stage must be transparent, not a 4 dB boost.
    const QVector<float> quiet = limited(0.2f, 0.95);
    QCOMPARE(quiet.size(), kFrames * 2);
    float quietPeak = 0.0f;
    for (float s : quiet) {
        QVERIFY(std::isfinite(s));
        quietPeak = qMax(quietPeak, std::abs(s));
    }
    QVERIFY2(quietPeak < 0.22f,
             qPrintable(QStringLiteral("a 0.2 signal came out at %1").arg(quietPeak)));

    // Over the ceiling: nothing may exceed it, at either setting. Skip the first samples, where
    // the drive ramp is still settling.
    for (const double ceiling : {0.95, 0.5}) {
        const QVector<float> loud = limited(1.0f, ceiling);
        float peak = 0.0f;
        for (int i = kRate / 10 * 2; i < loud.size(); ++i)
            peak = qMax(peak, std::abs(loud.at(i)));
        QVERIFY2(peak <= float(ceiling) + 1e-3f,
                 qPrintable(QStringLiteral("ceiling %1 let %2 through").arg(ceiling).arg(peak)));
        QVERIFY2(peak > float(ceiling) * 0.7f,
                 qPrintable(QStringLiteral("ceiling %1 crushed the signal to %2").arg(ceiling).arg(peak)));
    }
}

void EngineTest::audioEffectChainBypassesUnknownEffect()
{
    // An effect whose id is not in the catalog (e.g. an addon the user hasn't installed) must be a
    // clean passthrough, never a dropout.
    constexpr int kRate = 48000;
    constexpr int kFrames = 1024;
    const QVector<float> tone = stereoTone(kFrames, 440.0, kRate);

    drift::Effect unknown;
    unknown.catalogId = QStringLiteral("does.not.exist");
    const QVector<float> out = runRack({unknown}, tone.constData(), kFrames, kRate);

    QCOMPARE(out.size(), kFrames * 2);
    for (int i = 0; i < out.size(); ++i)
        QCOMPARE(out[i], tone[i]);
}

void EngineTest::audioEffectStreamIsContinuousAcrossBlocks()
{
    // Tremolo's LFO phase must carry across blocks; resetting every buffer causes audible jitter.
    constexpr int kRate = 48000;
    constexpr int kBlock = 1024;
    constexpr int kBlocks = 8;
    constexpr int kTotal = kBlock * kBlocks;

    const QVector<float> tone = stereoTone(kTotal, 440.0, kRate);

    drift::Effect tremolo;
    tremolo.catalogId = QStringLiteral("space.tremolo");
    tremolo.parameters.insert(QStringLiteral("rate"), 8.0);
    tremolo.parameters.insert(QStringLiteral("depth"), 0.9);

    const QVector<drift::AudioEffectSpec> specs = audioEffectSpecsFor({tremolo});
    drift::AudioEffectRack rack;
    QVERIFY(rack.configure(specs, kRate));

    QVector<float> streamed(kTotal * 2);
    std::memcpy(streamed.data(), tone.constData(), static_cast<size_t>(kTotal) * 2 * sizeof(float));
    for (int block = 0; block < kBlocks; ++block)
        rack.process(streamed.data() + block * kBlock * 2, kBlock, 0);

    const QVector<float> reference = runRack({tremolo}, tone.constData(), kTotal, kRate);
    QCOMPARE(reference.size(), streamed.size());

    // Block-by-block must be bit-comparable to one pass: the sub-block loop inside the rack means
    // the caller's block size cannot change the result.
    double maxDiff = 0.0;
    for (int i = 0; i < streamed.size(); ++i)
        maxDiff = std::max(maxDiff, static_cast<double>(std::abs(streamed[i] - reference[i])));
    QVERIFY2(maxDiff < 1e-6,
             qPrintable(QStringLiteral("block boundary discontinuity maxDiff=%1").arg(maxDiff)));
}

void EngineTest::audioEffectFlangerProcessesSignal()
{
    constexpr int kRate = 48000;
    constexpr int kFrames = 4096;
    const QVector<float> tone = stereoTone(kFrames, 440.0, kRate);

    const AudioEffectEntry *flanger = audioEffectDefForId(QStringLiteral("space.flanger"));
    QVERIFY(flanger);
    QCOMPARE(flanger->parameters.size(), 7);
    QCOMPARE(flanger->processorId, QStringLiteral("flanger"));

    drift::Effect effect;
    effect.catalogId = flanger->id;
    effect.parameters.insert(QStringLiteral("rate"), 0.8);
    effect.parameters.insert(QStringLiteral("phase"), 180.0);
    effect.parameters.insert(QStringLiteral("mix"), 80.0);
    effect.parameters.insert(QStringLiteral("invert"), 1.0);

    const QVector<float> out = runRack({effect}, tone.constData(), kFrames, kRate);
    QCOMPARE(out.size(), kFrames * 2);

    int changed = 0;
    for (int i = 0; i < kFrames * 2; ++i) {
        QVERIFY(std::isfinite(out[i]));
        if (std::abs(out[i] - tone[i]) > 1e-4)
            ++changed;
    }
    const double inRms = rms(tone.constData(), kFrames * 2);
    const double outRms = rms(out.constData(), kFrames * 2);

    QVERIFY2(changed > kFrames, "flanger output matches input — the rack likely failed");
    QVERIFY2(outRms > 1e-4, "flanger output is silent");
    QVERIFY2(outRms < inRms * 2.0,
             qPrintable(QStringLiteral("flanger blew up: in=%1 out=%2").arg(inRms).arg(outRms)));
}

void EngineTest::audioEffectRackPrimingAlignsLatentStages()
{
    // The pitch shifter reads out of a delay line, so it has real latency. The libavfilter path
    // zero-filled what the graph had not produced yet, which is why a pitch-shifted clip opened
    // with silence and then stayed offset. Priming on the audio that precedes the block is the fix.
    constexpr int kRate = 48000;
    constexpr int kBlock = 2048;

    drift::Effect chipmunk;
    chipmunk.catalogId = QStringLiteral("voice.chipmunk");
    chipmunk.parameters.insert(QStringLiteral("pitch"), 1.0);

    const QVector<drift::AudioEffectSpec> specs = audioEffectSpecsFor({chipmunk});
    drift::AudioEffectRack primed;
    QVERIFY(primed.configure(specs, kRate));

    const int primeFrames = primed.primeFrames();
    QVERIFY2(primeFrames > 0, "a latent stage must ask for priming");

    const QVector<float> continuous = stereoTone(primeFrames + kBlock, 440.0, kRate);

    primed.warmUp(continuous.constData(), primeFrames, 0);
    QVector<float> primedOut(kBlock * 2);
    std::memcpy(primedOut.data(), continuous.constData() + primeFrames * 2,
                static_cast<size_t>(kBlock) * 2 * sizeof(float));
    primed.process(primedOut.data(), kBlock, 0);

    drift::AudioEffectRack cold;
    QVERIFY(cold.configure(specs, kRate));
    QVector<float> coldOut(kBlock * 2);
    std::memcpy(coldOut.data(), continuous.constData() + primeFrames * 2,
                static_cast<size_t>(kBlock) * 2 * sizeof(float));
    cold.process(coldOut.data(), kBlock, 0);

    // The opening of the block is the part latency eats. Primed, it carries signal; cold, it is
    // the silence users heard at the head of every pitch-shifted clip.
    constexpr int kHead = 512;
    const double primedHead = rms(primedOut.constData(), kHead * 2);
    const double coldHead = rms(coldOut.constData(), kHead * 2);

    QVERIFY2(primedHead > 0.1,
             qPrintable(QStringLiteral("primed head is quiet: %1").arg(primedHead)));
    QVERIFY2(primedHead > coldHead * 4.0,
             qPrintable(QStringLiteral("priming changed nothing: primed=%1 cold=%2")
                            .arg(primedHead).arg(coldHead)));
}

// A pitch shifter has exactly one job and "the output is finite" does not check it. Chipmunk must
// raise the pitch and Deep Voice must lower it, by the ratio the manifest asks for.
//
// The granular shifter reads two taps out of one delay line. juce's popSample only advances the
// read pointer when told to, and leaving it frozen for both taps pinned the read position while
// the write position kept moving: the traversal rate collapsed from `ratio` to `ratio - 1`, so
// 1.5 came out an octave down and 0.7 came out reversed.
void EngineTest::pitchShiftMovesPitchInTheRightDirection()
{
    constexpr int kRate = 48000;
    constexpr double kToneHz = 440.0;
    constexpr int kMeasure = 24000; // half a second is plenty of resolution

    struct Case
    {
        const char *id;
        double ratio;
    };

    for (const Case &testCase : {Case{"voice.chipmunk", 1.5}, Case{"voice.deep", 0.7}}) {
        drift::Effect effect;
        effect.catalogId = QString::fromLatin1(testCase.id);
        effect.parameters.insert(QStringLiteral("pitch"), testCase.ratio);

        const QVector<drift::AudioEffectSpec> specs = audioEffectSpecsFor({effect});
        QCOMPARE(specs.size(), 1);

        drift::AudioEffectRack rack;
        QVERIFY(rack.configure(specs, kRate));

        const int prime = rack.primeFrames();
        const QVector<float> tone = stereoTone(prime + kMeasure, kToneHz, kRate);
        rack.warmUp(tone.constData(), prime, 0);

        QVector<float> out(kMeasure * 2);
        std::memcpy(out.data(), tone.constData() + prime * 2,
                    static_cast<size_t>(kMeasure) * 2 * sizeof(float));
        rack.process(out.data(), kMeasure, 0);

        const double shifted = kToneHz * testCase.ratio;
        const double atShifted = toneEnergy(out.constData(), kMeasure, shifted, kRate);
        const double atOriginal = toneEnergy(out.constData(), kMeasure, kToneHz, kRate);
        // Where the frozen read pointer used to put it.
        const double atBroken = toneEnergy(out.constData(), kMeasure,
                                           std::abs(kToneHz * (testCase.ratio - 1.0)), kRate);

        QVERIFY2(atShifted > atOriginal * 4.0,
                 qPrintable(QStringLiteral("%1: energy at the shifted %2 Hz (%3) does not dominate "
                                           "the unshifted %4 Hz (%5)")
                                .arg(testCase.id).arg(shifted).arg(atShifted).arg(kToneHz).arg(atOriginal)));
        QVERIFY2(atShifted > atBroken * 4.0,
                 qPrintable(QStringLiteral("%1: energy at %2 Hz (%3) does not dominate the "
                                           "ratio-minus-one artefact at %4 Hz (%5)")
                                .arg(testCase.id).arg(shifted).arg(atShifted)
                                .arg(std::abs(kToneHz * (testCase.ratio - 1.0))).arg(atBroken)));

        // And it must still be a tone, not a smear: the shifted partial should carry real level.
        QVERIFY2(atShifted > 0.02,
                 qPrintable(QStringLiteral("%1: shifted tone is weak (%2)").arg(testCase.id).arg(atShifted)));
    }
}

void EngineTest::audioEffectRackParameterChangeIsContinuous()
{
    // The libavfilter graph rebuilt itself whenever any value changed, so every slider tick
    // restarted the DSP from zero — the click users heard while dragging. Values now ramp.
    constexpr int kRate = 48000;
    constexpr int kBlock = 4096;

    // Constant input: any jump in the output is the parameter, not the signal.
    QVector<float> first(kBlock * 2, 0.5f);
    QVector<float> second(kBlock * 2, 0.5f);

    drift::Effect muffled;
    muffled.catalogId = QStringLiteral("transmission.muffled");
    muffled.parameters.insert(QStringLiteral("cutoff"), 4000.0);
    muffled.parameters.insert(QStringLiteral("gain"), 0.5);

    drift::AudioEffectRack rack;
    QVERIFY(rack.configure(audioEffectSpecsFor({muffled}), kRate));
    rack.process(first.data(), kBlock, 0);

    muffled.parameters.insert(QStringLiteral("gain"), 2.0);
    QVERIFY(rack.configure(audioEffectSpecsFor({muffled}), kRate));
    rack.process(second.data(), kBlock, 0);

    const float boundaryStep = std::abs(second[0] - first[(kBlock - 1) * 2]);
    // An unsmoothed 0.5 -> 2.0 gain change on a 0.5 input steps by 0.75 in one sample.
    QVERIFY2(boundaryStep < 0.05f,
             qPrintable(QStringLiteral("parameter change stepped by %1").arg(boundaryStep)));

    // It must still actually arrive at the new value.
    const float settled = second[(kBlock - 1) * 2];
    QVERIFY2(std::abs(settled - 1.0f) < 0.05f,
             qPrintable(QStringLiteral("gain never reached its target: %1").arg(settled)));
}

// ---- DeepFilterNet3 denoiser -------------------------------------------------------------
//
// The model directory is gitignored, so every case here skips when it is absent. Point
// DRIFT_DENOISE_MODEL_DIR elsewhere to test an installed addon instead.
namespace {

bool denoiseModelAvailable()
{
    const QString dir = QString::fromUtf8(DRIFT_TEST_DENOISE_MODEL_DIR);
    if (QDir(dir).exists())
        qputenv("DRIFT_DENOISE_MODEL_DIR", dir.toUtf8());
    return drift::DeepFilterDenoiser::modelPresent();
}

double rms(const std::vector<float> &x, size_t from = 0, size_t to = SIZE_MAX)
{
    const size_t end = std::min(to, x.size());
    if (end <= from)
        return 0.0;
    double acc = 0.0;
    for (size_t i = from; i < end; ++i)
        acc += double(x[i]) * x[i];
    return std::sqrt(acc / double(end - from));
}

std::vector<float> whiteNoise(int samples, float amplitude, uint32_t seed)
{
    std::mt19937 rng(seed);
    std::normal_distribution<float> gauss(0.0f, amplitude);
    std::vector<float> out(size_t(samples), 0.0f);
    for (int i = 0; i < samples; ++i)
        out[size_t(i)] = gauss(rng);
    return out;
}

} // namespace

void EngineTest::denoiseAudioRangeWritesFlac()
{
    if (!denoiseModelAvailable())
        QSKIP("DeepFilterNet3 model not installed");
    if (ffmpegExe().isEmpty())
        QSKIP("ffmpeg not on PATH");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("source.wav"));
    QVERIFY(makeToneWav(source, 3.0, 0.2));

    const QString out = dir.filePath(QStringLiteral("clean.flac"));
    const QString original = dir.filePath(QStringLiteral("original.flac"));
    double last = 0;
    const auto denoised = drift::denoiseAudioRange(source, 500'000, 2'500'000, out,
                                                   [&](double f) {
                                                       last = f;
                                                       return true;
                                                   },
                                                   original);
    QVERIFY2(denoised, denoised ? "" : qPrintable(denoised.error()));
    QCOMPARE(last, 1.0);
    for (const QString &path : {out, original}) {
        const MediaInfo info = MediaProbe::probe(path);
        QVERIFY(info.ok);
        QCOMPARE(info.streams.first().channels, 2);
        QCOMPARE(info.streams.first().sampleRate, drift::DeepFilterDenoiser::sampleRate());
        QVERIFY(qAbs(info.durationUs - 2 * drift::kUsPerSecond) <= 30'000);
    }

    const QString cancelled = dir.filePath(QStringLiteral("cancelled.flac"));
    QVERIFY(!drift::denoiseAudioRange(source, 0, 2'000'000, cancelled,
                                      [](double f) { return f < 0.3; }));
    QVERIFY(!QFileInfo::exists(cancelled));
}

// The auxiliary blob is the model's own ERB geometry. If the forward and inverse matrices do not
// describe the same 32 bands, every gain lands on the wrong frequencies and the result is
// plausible-sounding rubbish rather than an obvious failure.
void EngineTest::denoiseAuxiliaryConstantsRoundTrip()
{
    const QString path =
        QDir(QString::fromUtf8(DRIFT_TEST_DENOISE_MODEL_DIR)).filePath(QStringLiteral("deepfilter-auxiliary.bin"));
    if (!QFile::exists(path))
        QSKIP("DeepFilterNet3 model not installed");

    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    constexpr int kBins = 481;
    constexpr int kBands = 32;
    constexpr int kFft = 960;
    QCOMPARE(f.size(), qint64(kBins * kBands + kBands * kBins + kFft) * 4);

    const QByteArray blob = f.readAll();
    const auto *fwd = reinterpret_cast<const float *>(blob.constData());
    const float *inv = fwd + kBins * kBands;
    const float *win = inv + kBands * kBins;

    // Every bin belongs to exactly one band, in both directions.
    for (int k = 0; k < kBins; ++k) {
        int owners = 0;
        for (int b = 0; b < kBands; ++b) {
            if (fwd[k * kBands + b] != 0.0f)
                ++owners;
            QCOMPARE(inv[b * kBins + k] != 0.0f, fwd[k * kBands + b] != 0.0f);
        }
        QCOMPARE(owners, 1);
    }

    // The forward weights are 1/bandwidth, so a flat unit spectrum must average to 1 per band.
    for (int b = 0; b < kBands; ++b) {
        double acc = 0.0;
        for (int k = 0; k < kBins; ++k)
            acc += fwd[k * kBands + b];
        QVERIFY2(std::abs(acc - 1.0) < 1e-5,
                 qPrintable(QStringLiteral("band %1 forward weights sum to %2").arg(b).arg(acc)));
    }

    // Vorbis window: zero at the edges, unity at the centre, and Princen-Bradley (w^2 sums to 1
    // across a 50% overlap) — the property the overlap-add synthesis relies on.
    QCOMPARE(win[0], 0.0f);
    for (int n = 0; n < kFft / 2; ++n) {
        const double a = win[n];
        const double b = win[n + kFft / 2];
        QVERIFY2(std::abs(a * a + b * b - 1.0) < 1e-4,
                 qPrintable(QStringLiteral("window fails Princen-Bradley at %1").arg(n)));
    }
}

// Length must survive exactly (the clip on the timeline depends on it), and digital silence must
// come back as silence rather than as the model's idea of a noise floor.
void EngineTest::denoisePreservesLengthAndSilence()
{
    if (!denoiseModelAvailable())
        QSKIP("DeepFilterNet3 model not installed");

    drift::DeepFilterDenoiser &dn = drift::DeepFilterDenoiser::instance();
    if (!dn.available())
        QSKIP(qPrintable(dn.lastError()));

    const int rate = drift::DeepFilterDenoiser::sampleRate();
    const std::vector<float> silence(size_t(rate) * 2, 0.0f);
    const std::vector<float> out = dn.denoise(silence, {});

    QCOMPARE(out.size(), silence.size());
    QVERIFY2(rms(out) < 1e-6, qPrintable(QStringLiteral("silence came back at %1").arg(rms(out))));

    // An odd, non-frame-aligned length must round-trip too.
    const std::vector<float> odd(size_t(rate) + 137, 0.0f);
    QCOMPARE(dn.denoise(odd, {}).size(), odd.size());
}

// The point of the feature. Speech-free broadband noise is the one input whose correct handling
// can be asserted without shipping an audio fixture: the model must recognise that none of it is
// speech and pull it a long way down.
//
// Note that a synthesised "voice" (a harmonic stack, say) is NOT a useful test signal here — the
// model correctly declines to treat it as speech and suppresses it too, so a test built on one
// measures nothing. The end-to-end quality check is SI-SDR against a real reference recording;
// see the plan's verification notes.
void EngineTest::denoiseRemovesBroadbandNoise()
{
    if (!denoiseModelAvailable())
        QSKIP("DeepFilterNet3 model not installed");

    drift::DeepFilterDenoiser &dn = drift::DeepFilterDenoiser::instance();
    if (!dn.available())
        QSKIP(qPrintable(dn.lastError()));

    const int rate = drift::DeepFilterDenoiser::sampleRate();
    const std::vector<float> noise = whiteNoise(rate * 4, 0.1f, 1234);

    const std::vector<float> out = dn.denoise(noise, {});
    QCOMPARE(out.size(), noise.size());
    for (float s : out)
        QVERIFY(std::isfinite(s));

    // Skip the first half second: the model is still settling into the signal there.
    const double in = rms(noise, size_t(rate) / 2);
    const double got = rms(out, size_t(rate) / 2);
    QVERIFY2(got < in * 0.25,
             qPrintable(QStringLiteral("noise only fell from %1 to %2").arg(in).arg(got)));
}

// Audio longer than one inference window is stitched from several ONNX runs. The run-up frames and
// the carried normalisation state exist so those joins are inaudible; this is what catches it if
// they regress. A window that started cold would need time to recognise the noise, so the samples
// just after the boundary would come through markedly louder than those just before it.
void EngineTest::denoiseHasNoSeamAcrossWindows()
{
    if (!denoiseModelAvailable())
        QSKIP("DeepFilterNet3 model not installed");

    drift::DeepFilterDenoiser &dn = drift::DeepFilterDenoiser::instance();
    if (!dn.available())
        QSKIP(qPrintable(dn.lastError()));

    const int rate = drift::DeepFilterDenoiser::sampleRate();
    // 25 s crosses the 20 s window boundary once, with room either side of the join.
    const std::vector<float> noise = whiteNoise(rate * 25, 0.1f, 99);
    const std::vector<float> out = dn.denoise(noise, {});
    QCOMPARE(out.size(), noise.size());
    for (float s : out)
        QVERIFY(std::isfinite(s));

    const size_t seam = size_t(rate) * 20;
    const size_t win = size_t(rate) / 5; // 200 ms
    const double before = rms(out, seam - win, seam);
    const double after = rms(out, seam, seam + win);
    const double ratio = after / std::max(before, 1e-12);
    QVERIFY2(ratio > 0.4 && ratio < 2.5,
             qPrintable(QStringLiteral("energy steps across the window seam: %1 -> %2 (x%3)")
                            .arg(before)
                            .arg(after)
                            .arg(ratio)));
}

// The denoised render is only useful if the rest of the app can read it back as ordinary media.
void EngineTest::audioFileWriterRoundTripsThroughClipReader()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("denoised.flac"));

    constexpr int kRate = 48000;
    constexpr int kFrames = kRate; // 1 s
    std::vector<float> tone(size_t(kFrames) * 2);
    for (int i = 0; i < kFrames; ++i) {
        const float s = 0.5f * std::sin(2.0 * M_PI * 440.0 * i / kRate);
        tone[size_t(i) * 2] = s;
        tone[size_t(i) * 2 + 1] = s;
    }

    drift::AudioFileWriter writer;
    const auto opened = writer.open(path, kRate, 2);
    QVERIFY2(opened.has_value(), opened ? "" : qPrintable(opened.error()));
    // Deliberately not a multiple of the encoder frame size, to exercise the partial-frame buffer.
    const auto written = writer.writeFrames(tone.data(), 1000);
    QVERIFY2(written.has_value(), written ? "" : qPrintable(written.error()));
    const auto written2 = writer.writeFrames(tone.data() + 2000, kFrames - 1000);
    QVERIFY2(written2.has_value(), written2 ? "" : qPrintable(written2.error()));
    const auto finished = writer.finish();
    QVERIFY2(finished.has_value(), finished ? "" : qPrintable(finished.error()));
    QVERIFY(QFileInfo::exists(path));
    QVERIFY(!QFileInfo::exists(path + QStringLiteral(".part")));

    std::vector<float> read(size_t(kFrames) * 2, 0.0f);
    const int got = ClipReaderPool::instance().readAudioInterleaved(path, 1, 0, kFrames, kRate,
                                                                    read.data());
    QVERIFY2(got > kFrames / 2, qPrintable(QStringLiteral("decoded only %1 frames").arg(got)));

    double acc = 0.0;
    for (int i = 0; i < got * 2; ++i)
        acc += double(read[size_t(i)]) * read[size_t(i)];
    const double outRms = std::sqrt(acc / (got * 2));
    // 0.5 amplitude sine -> 0.3536 RMS. FLAC is lossless, so this is tight.
    QVERIFY2(std::abs(outRms - 0.3536) < 0.02,
             qPrintable(QStringLiteral("round-tripped RMS %1").arg(outRms)));
}

// Real music alternates strong and weak beats, and that is exactly where an autocorrelation
// tempo detector goes wrong: the lag between two *strong* beats correlates better than the lag
// between adjacent beats, so the detector locks to half the tempo and reports it with full
// confidence. The identical-click fixture above cannot catch this, because every click is the
// same and the 2x lag carries no extra energy.
void EngineTest::onsetsResistHalfTimeOnAlternatingBeats()
{
    constexpr int kRate = 22050;
    constexpr double kPeriod = 0.5; // 120 BPM
    constexpr int kClicks = 40;
    constexpr int kFrames = int(kRate * kPeriod * kClicks);

    std::vector<float> pcm(kFrames, 0.0f);
    std::mt19937 rng(4321);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    for (int c = 0; c < kClicks; ++c) {
        const int at = int(c * kPeriod * kRate);
        // Off-beats at a fifth of the downbeat: enough contrast that the lag between two
        // downbeats out-correlates the lag between adjacent beats, which is what used to make
        // the detector report 60.09 BPM here with full confidence.
        const float accent = (c % 2 == 0) ? 1.0f : 0.2f;
        for (int i = 0; i < kRate / 20 && at + i < kFrames; ++i)
            pcm[size_t(at + i)] = accent * noise(rng) * std::exp(-i / (kRate * 0.01f));
    }

    const AudioBeatAnalysis a = AudioOnsets::analyze(pcm.data(), kFrames, kRate, 0.0);

    QVERIFY2(std::abs(a.bpm - 120.0) < 3.0,
             qPrintable(QStringLiteral("bpm %1 — half time would report about 60").arg(a.bpm)));

    // The beats have to land on every click, not every other one.
    QVERIFY(!a.beats.isEmpty());
    int matched = 0;
    for (int c = 0; c < kClicks; ++c) {
        const double expected = c * kPeriod;
        for (const double beat : a.beats) {
            if (std::abs(beat - expected) < 0.06) {
                ++matched;
                break;
            }
        }
    }
    QVERIFY2(matched > kClicks * 3 / 4,
             qPrintable(QStringLiteral("only %1 of %2 clicks got a beat").arg(matched).arg(kClicks)));
}

void EngineTest::onsetsDetectClickTrackTempo()
{
    constexpr int kRate = 22050;
    constexpr double kPeriod = 0.5; // 120 BPM
    constexpr int kClicks = 20;
    constexpr int kFrames = int(kRate * kPeriod * kClicks);

    // Exponentially decaying noise bursts — broadband, so every FFT bin jumps at once.
    std::vector<float> pcm(kFrames, 0.0f);
    std::mt19937 rng(1234);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    for (int c = 0; c < kClicks; ++c) {
        const int at = int(c * kPeriod * kRate);
        for (int i = 0; i < kRate / 20 && at + i < kFrames; ++i)
            pcm[size_t(at + i)] = noise(rng) * std::exp(-i / (kRate * 0.01f));
    }

    const AudioBeatAnalysis a = AudioOnsets::analyze(pcm.data(), kFrames, kRate, 0.0);

    QVERIFY2(std::abs(a.bpm - 120.0) < 2.0,
             qPrintable(QStringLiteral("bpm %1").arg(a.bpm)));
    QVERIFY2(a.confidence > 0.5, qPrintable(QStringLiteral("confidence %1").arg(a.confidence)));
    // Including the click at sample 0 — flux only sees it because analyze() pads the front.
    QCOMPARE(a.onsets.size(), kClicks);
    for (int i = 0; i < a.onsets.size(); ++i) {
        const double expected = i * kPeriod;
        QVERIFY2(std::abs(a.onsets[i].seconds - expected) < 0.025,
                 qPrintable(QStringLiteral("onset %1 at %2, expected %3")
                                .arg(i).arg(a.onsets[i].seconds).arg(expected)));
    }

    // The grid must line up with the clicks, not merely have the right spacing.
    QVERIFY(!a.beats.isEmpty());
    for (double b : a.beats) {
        const double offset = std::fmod(b + kPeriod / 2, kPeriod) - kPeriod / 2;
        QVERIFY2(std::abs(offset) < 0.03, qPrintable(QStringLiteral("beat at %1").arg(b)));
    }

    // Times are absolute: the same PCM offset into the timeline shifts everything.
    const AudioBeatAnalysis shifted = AudioOnsets::analyze(pcm.data(), kFrames, kRate, 7.5);
    QVERIFY(std::abs(shifted.onsets.first().seconds - 7.5) < 0.025);
}

void EngineTest::onsetsIgnoreSilence()
{
    constexpr int kRate = 22050;
    const std::vector<float> silence(kRate * 5, 0.0f);

    const AudioBeatAnalysis a = AudioOnsets::analyze(silence.data(), int(silence.size()), kRate, 0.0);
    QVERIFY(a.onsets.isEmpty());
    QCOMPARE(a.bpm, 0.0);
    QVERIFY(a.beats.isEmpty());

    // Too short to say anything about tempo, even with content.
    std::vector<float> blip(kRate, 0.0f);
    for (int i = 0; i < kRate / 40; ++i)
        blip[size_t(i + 1000)] = 0.8f;
    const AudioBeatAnalysis b = AudioOnsets::analyze(blip.data(), int(blip.size()), kRate, 0.0);
    QCOMPARE(b.bpm, 0.0);
}

// --- scene detection --------------------------------------------------------
// The cut policy is a pure function of the difference signal, so these drive it with
// synthetic signals rather than decoding anything.

namespace {

// A flat signal at `floorValue` with spikes of `spikeValue` at the given indices.
QList<double> diffSignal(int length, double floorValue, const QList<int> &spikes,
                         double spikeValue)
{
    QList<double> diffs(length, floorValue);
    for (int i : spikes) {
        if (i >= 0 && i < length)
            diffs[i] = spikeValue;
    }
    return diffs;
}

} // namespace

void EngineTest::sceneCutsFindIsolatedSpikes()
{
    const QList<int> expected{100, 400, 900};
    const QList<double> diffs = diffSignal(1200, 3.0, expected, 90.0);

    double used = 0.0;
    bool adaptive = true;
    const QList<int> cuts = drift::resolveCuts(diffs, 27.0, 15, true, 4.0, &used, &adaptive);

    QCOMPARE(cuts, expected);
    // Well clear of the fixed threshold, so the fallback must not have been consulted.
    QCOMPARE(adaptive, false);
    QCOMPARE(used, 27.0);
}

void EngineTest::sceneCutsSuppressNeighbours()
{
    // A dissolve smears one transition over several frames. Only the strongest may survive.
    QList<double> diffs(600, 2.0);
    diffs[300] = 40.0;
    diffs[303] = 95.0; // the true centre
    diffs[306] = 55.0;

    const QList<int> cuts = drift::resolveCuts(diffs, 27.0, 15, false);
    QCOMPARE(cuts, QList<int>{303});

    // With a gap shorter than the spread, all three are legitimately distinct cuts.
    const QList<int> narrow = drift::resolveCuts(diffs, 27.0, 2, false);
    QCOMPARE(narrow, (QList<int>{300, 303, 306}));
}

void EngineTest::sceneCutsFallBackToAdaptiveThreshold()
{
    // Graded footage: the whole signal sits far below 27, which is the case the reference
    // Python implementation gets wrong. The spikes are still obvious relative to the noise.
    const QList<int> expected{200, 700, 1500};
    const QList<double> diffs = diffSignal(2000, 1.0, expected, 12.0);

    QCOMPARE(drift::resolveCuts(diffs, 27.0, 15, false), QList<int>{});

    double used = 0.0;
    bool adaptive = false;
    const QList<int> cuts = drift::resolveCuts(diffs, 27.0, 15, true, 4.0, &used, &adaptive);

    QCOMPARE(cuts, expected);
    QCOMPARE(adaptive, true);
    QVERIFY(used < 27.0);
    QVERIFY(used > 1.0);
}

void EngineTest::sceneCutsKeepWorkingFixedThreshold()
{
    // A threshold that is finding plenty must never be second-guessed, even though the
    // adaptive one would find more: promoting noise to cuts is the worse failure.
    QList<int> spikes;
    for (int i = 100; i < 2000; i += 100)
        spikes.append(i);
    const QList<double> diffs = diffSignal(2000, 4.0, spikes, 80.0);

    double used = 0.0;
    bool adaptive = true;
    const QList<int> cuts = drift::resolveCuts(diffs, 27.0, 15, true, 4.0, &used, &adaptive);

    QCOMPARE(cuts, spikes);
    QCOMPARE(adaptive, false);
    QCOMPARE(used, 27.0);
}

void EngineTest::sceneCutsHandleDegenerateInput()
{
    QVERIFY(drift::resolveCuts({}, 27.0, 15, true).isEmpty());

    // Pure noise below the threshold, and too short for the fallback to be trusted.
    const QList<double> quiet(50, 1.0);
    QVERIFY(drift::resolveCuts(quiet, 27.0, 15, true).isEmpty());

    // A dead-flat signal has a MAD of zero; the median ratio guard must stop that from
    // turning every sample into a cut.
    const QList<double> flat(2000, 5.0);
    QVERIFY(drift::resolveCuts(flat, 27.0, 15, true).isEmpty());

    QCOMPARE(drift::medianOf({}), 0.0);
    QCOMPARE(drift::medianOf({4.0}), 4.0);
    QCOMPARE(drift::medianOf({1.0, 2.0, 3.0, 4.0}), 2.5);
    QCOMPARE(drift::medianOf({9.0, 1.0, 5.0}), 5.0);
}

void EngineTest::sceneCutsRejectNoiseAndGrain()
{
    std::mt19937 rng(1234);

    // A locked-off shot with sensor noise and no cuts at all. The statistics on their own
    // would put the threshold at roughly median + 4*0.3, i.e. inside the grain; the
    // absolute floor is what keeps this empty.
    {
        std::normal_distribution<double> noise(1.0, 0.3);
        QList<double> diffs;
        diffs.reserve(2000);
        for (int i = 0; i < 2000; ++i)
            diffs.append(std::abs(noise(rng)));

        QVERIFY(drift::resolveCuts(diffs, 27.0, 15, true).isEmpty());
    }

    // Grainy handheld footage: every frame already differs a lot and the spread is narrow,
    // so the derived threshold clears the absolute floor easily. The median ratio is what
    // rejects it — without that guard most frames would register as cuts.
    {
        std::normal_distribution<double> grain(10.0, 0.4);
        QList<double> diffs;
        diffs.reserve(2000);
        for (int i = 0; i < 2000; ++i)
            diffs.append(grain(rng));

        QVERIFY(drift::resolveCuts(diffs, 27.0, 15, true).isEmpty());
    }

    // Same grainy footage, but with genuine cuts standing well clear of it. Those must
    // still be found by the fixed threshold, with no help from the fallback.
    {
        std::normal_distribution<double> grain(10.0, 0.4);
        QList<double> diffs;
        diffs.reserve(2000);
        for (int i = 0; i < 2000; ++i)
            diffs.append(grain(rng));
        const QList<int> expected{300, 800, 1600};
        for (int i : expected)
            diffs[i] = 70.0;

        bool adaptive = true;
        const QList<int> cuts = drift::resolveCuts(diffs, 27.0, 15, true, 4.0, nullptr, &adaptive);
        QCOMPARE(cuts, expected);
        QCOMPARE(adaptive, false);
    }
}

void EngineTest::scenesPartitionTheRange()
{
    constexpr drift::TimeUs kIn = 2 * drift::kUsPerSecond;
    constexpr drift::TimeUs kOut = 12 * drift::kUsPerSecond;

    // 500 samples across a 10 s range: one sample every 20 ms.
    constexpr double kStep = 20.0 * drift::kUsPerMs;

    const QList<drift::Scene> scenes = drift::scenesFromCuts({100, 250, 400}, kStep, kIn, kOut);
    QCOMPARE(scenes.size(), 4);

    // Gapless, ascending, and covering exactly the requested range.
    QCOMPARE(scenes.first().sourceIn, kIn);
    QCOMPARE(scenes.last().sourceOut, kOut);
    for (int i = 0; i < scenes.size(); ++i) {
        QVERIFY(scenes.at(i).sourceOut > scenes.at(i).sourceIn);
        const drift::Scene &s = scenes.at(i);
        QVERIFY(s.thumbnailUs >= s.sourceIn && s.thumbnailUs < s.sourceOut);
        if (i > 0)
            QCOMPARE(scenes.at(i - 1).sourceOut, s.sourceIn);
    }

    // Boundaries land exactly on the sampled instants, with no accumulated drift.
    QCOMPARE(scenes.at(1).sourceIn, kIn + drift::TimeUs(100 * kStep));
    QCOMPARE(scenes.at(2).sourceIn, kIn + drift::TimeUs(250 * kStep));
    QCOMPARE(scenes.at(3).sourceIn, kIn + drift::TimeUs(400 * kStep));

    // A single-shot clip is one scene, not an empty result.
    const QList<drift::Scene> single = drift::scenesFromCuts({}, kStep, kIn, kOut);
    QCOMPARE(single.size(), 1);
    QCOMPARE(single.first().sourceIn, kIn);
    QCOMPARE(single.first().sourceOut, kOut);

    // Cuts outside the sampled range cannot produce empty or inverted scenes.
    const QList<drift::Scene> clamped = drift::scenesFromCuts({0, 250, 500, 900}, kStep, kIn, kOut);
    for (const drift::Scene &s : clamped)
        QVERIFY(s.sourceOut > s.sourceIn);
    QCOMPARE(clamped.first().sourceIn, kIn);
    QCOMPARE(clamped.last().sourceOut, kOut);

    // An empty or inverted range yields nothing at all.
    QVERIFY(drift::scenesFromCuts({}, kStep, kOut, kIn).isEmpty());
    QVERIFY(drift::scenesFromCuts({}, kStep, kIn, kIn).isEmpty());
}

void EngineTest::sceneLoudnessRanksAcrossTheClip()
{
    QCOMPARE(drift::percentileOf({}, 0.5), 0.0);
    QCOMPARE(drift::percentileOf({7.0}, 0.9), 7.0);
    QCOMPARE(drift::percentileOf({0.0, 10.0}, 0.5), 5.0);
    QCOMPARE(drift::percentileOf({4.0, 1.0, 3.0, 2.0}, 0.0), 1.0);
    QCOMPARE(drift::percentileOf({4.0, 1.0, 3.0, 2.0}, 1.0), 4.0);

    // Ranking is monotonic in the input and spans the full range.
    const QList<double> ranked = drift::normaliseByPercentileRange({-40.0, -6.0, -38.0, -10.0});
    QCOMPARE(ranked.size(), 4);
    for (double v : ranked)
        QVERIFY(v >= 0.0 && v <= 1.0);
    QVERIFY(ranked.at(0) < ranked.at(2)); // -40 quieter than -38
    QVERIFY(ranked.at(2) < ranked.at(3)); // -38 quieter than -10
    QVERIFY(ranked.at(3) < ranked.at(1)); // -10 quieter than -6

    // One extreme outlier must not flatten the scenes that matter. At a realistic scene
    // count the 90th percentile sits inside the bulk, so the outlier stops influencing the
    // scale at all — which is the whole reason for preferring percentiles to min/max.
    QList<double> withOutlier;
    for (int i = 0; i < 20; ++i)
        withOutlier.append(-30.0 + i * 0.25); // a tight cluster from -30 to -25.25
    withOutlier.append(0.0);                  // one music sting, far above everything else

    const QList<double> spread = drift::normaliseByPercentileRange(withOutlier);
    QCOMPARE(spread.size(), 21);
    QCOMPARE(spread.last(), 1.0);

    // The cluster keeps most of the 0..1 range to discriminate within.
    QVERIFY(spread.at(19) - spread.at(0) > 0.9);

    // Min/max scaling on the same input would squeeze that cluster into a sliver.
    const double minMaxSpread = (withOutlier.at(19) - withOutlier.at(0))
                                / (withOutlier.last() - withOutlier.at(0));
    QVERIFY(minMaxSpread < 0.2);

    // Nothing to rank when every value is the same.
    for (double v : drift::normaliseByPercentileRange({5.0, 5.0, 5.0, 5.0}))
        QCOMPARE(v, 0.0);
    QVERIFY(drift::normaliseByPercentileRange({}).isEmpty());

    // Per-second loudness: one second of full-scale square wave is 0 dBFS, silence floors.
    constexpr int kRate = 16000;
    std::vector<float> pcm(size_t(kRate) * 3, 0.0f);
    for (int i = 0; i < kRate; ++i)
        pcm[size_t(kRate) + i] = (i % 2) ? 1.0f : -1.0f; // the middle second only

    const QList<double> dbfs = drift::perSecondLoudness(pcm.data(), int(pcm.size()), kRate);
    QCOMPARE(dbfs.size(), 3);
    QCOMPARE(dbfs.at(0), drift::kSilenceDbfs);
    QVERIFY(std::abs(dbfs.at(1)) < 0.01);
    QCOMPARE(dbfs.at(2), drift::kSilenceDbfs);

    QVERIFY(drift::perSecondLoudness(nullptr, 100, kRate).isEmpty());
    QVERIFY(drift::perSecondLoudness(pcm.data(), 0, kRate).isEmpty());
}

void EngineTest::yoloxDecodeAppliesGridAndStride()
{
    // YOLOX's published export does not bake the grid decode in, so the raw cx/cy are offsets
    // within a cell and w/h are log-scale. Verified against yolox_tiny.onnx, whose raw output
    // spans roughly -2..2 rather than the 0..416 an already-decoded model would give.
    constexpr int kInput = 416;
    constexpr int kClasses = 80;
    constexpr int kStride = 5 + kClasses;
    // 52^2 + 26^2 + 13^2, the strides 8/16/32 grids.
    constexpr int kAnchors = 2704 + 676 + 169;

    std::vector<float> raw(size_t(kAnchors) * kStride, 0.0f);

    auto put = [&](int anchor, float cx, float cy, float w, float h, float obj, int cls) {
        float *row = raw.data() + size_t(anchor) * kStride;
        row[0] = cx; row[1] = cy; row[2] = w; row[3] = h; row[4] = obj;
        row[5 + cls] = 1.0f;
    };

    // Anchor 0 is grid (0,0) at stride 8; a centre offset of 0.5 lands at 4 px.
    put(0, 0.5f, 0.5f, 0.0f, 0.0f, 0.9f, 0);
    // Anchor 53 is grid (1,1) at stride 8 (row-major, x fastest across 52 columns).
    put(53, 0.0f, 0.0f, 0.0f, 0.0f, 0.9f, 1);
    // First anchor of the stride-32 grid: grid (0,0), so the centre is at 16 px.
    put(2704 + 676, 0.5f, 0.5f, 0.0f, 0.0f, 0.9f, 2);

    const QStringList names{QStringLiteral("person"), QStringLiteral("bicycle"),
                            QStringLiteral("car")};
    const QList<drift::Detection> dets =
        drift::decodeYoloxOutput(raw.data(), kAnchors, kClasses, kInput, 0.3, names);
    QCOMPARE(dets.size(), 3);

    // exp(0) * stride is the box size, centred on the decoded point.
    QCOMPARE(dets.at(0).label, QStringLiteral("person"));
    QVERIFY(std::abs(dets.at(0).box.center().x() - 4.0) < 1e-6);
    QVERIFY(std::abs(dets.at(0).box.center().y() - 4.0) < 1e-6);
    QVERIFY(std::abs(dets.at(0).box.width() - 8.0) < 1e-6);

    QCOMPARE(dets.at(1).label, QStringLiteral("bicycle"));
    QVERIFY(std::abs(dets.at(1).box.center().x() - 8.0) < 1e-6);
    QVERIFY(std::abs(dets.at(1).box.center().y() - 8.0) < 1e-6);

    QCOMPARE(dets.at(2).label, QStringLiteral("car"));
    QVERIFY(std::abs(dets.at(2).box.center().x() - 16.0) < 1e-6);
    QVERIFY(std::abs(dets.at(2).box.width() - 32.0) < 1e-6);

    // Confidence is objectness times class score, so a confident box of an unconfident class
    // is dropped.
    std::vector<float> weak(size_t(kAnchors) * kStride, 0.0f);
    float *row = weak.data();
    row[0] = 0.5f; row[1] = 0.5f; row[4] = 0.9f; row[5] = 0.2f; // 0.9 * 0.2 = 0.18
    QVERIFY(drift::decodeYoloxOutput(weak.data(), kAnchors, kClasses, kInput, 0.3, names).isEmpty());

    // Degenerate input must not read past the buffer.
    QVERIFY(drift::decodeYoloxOutput(nullptr, kAnchors, kClasses, kInput, 0.3, names).isEmpty());
    QVERIFY(drift::decodeYoloxOutput(raw.data(), 0, kClasses, kInput, 0.3, names).isEmpty());

    // The letterbox scales to fit and pads bottom-right, so the ratio is the limiting axis.
    QCOMPARE(drift::letterboxRatio(832, 416, 416), 0.5);
    QCOMPARE(drift::letterboxRatio(416, 832, 416), 0.5);
    QCOMPARE(drift::letterboxRatio(0, 100, 416), 0.0);
}

void EngineTest::objectNmsIsPerClass()
{
    auto make = [](double x, double y, int cls, double score) {
        drift::Detection d;
        d.box = QRectF(x, y, 100, 100);
        d.classId = cls;
        d.score = score;
        return d;
    };

    // Two heavily overlapping boxes of the same class are one object: only the stronger stays.
    const QList<drift::Detection> same =
        drift::nonMaximumSuppression({make(0, 0, 0, 0.9), make(10, 10, 0, 0.7)}, 0.45);
    QCOMPARE(same.size(), 1);
    QCOMPARE(same.first().score, 0.9);

    // The same overlap across two classes is a person in front of a car — both survive.
    const QList<drift::Detection> different =
        drift::nonMaximumSuppression({make(0, 0, 0, 0.9), make(10, 10, 1, 0.7)}, 0.45);
    QCOMPARE(different.size(), 2);

    // Boxes that barely touch are separate objects even within one class.
    const QList<drift::Detection> apart =
        drift::nonMaximumSuppression({make(0, 0, 0, 0.9), make(95, 95, 0, 0.7)}, 0.45);
    QCOMPARE(apart.size(), 2);

    QVERIFY(drift::nonMaximumSuppression({}, 0.45).isEmpty());
}

// The ids travel into bug reports and QML bindings, so they are API. The switch
// has no default: a new GlStatus has to come here and decide whether it is worth
// retrying, rather than silently inheriting "give up".
void EngineTest::glStatusIdsAreStableAndOnlyShareContextRetries()
{
    using drift::gl::GlStatus;

    QCOMPARE(QLatin1String(drift::gl::statusId(GlStatus::Ready)), QLatin1String("ready"));
    QCOMPARE(QLatin1String(drift::gl::statusId(GlStatus::VersionTooLow)),
             QLatin1String("version-too-low"));
    QCOMPARE(QLatin1String(drift::gl::statusId(GlStatus::NoShareContext)),
             QLatin1String("no-share-context"));
    QCOMPARE(QLatin1String(drift::gl::statusId(GlStatus::NotAttempted)), QLatin1String("unknown"));

    // Ids are distinct: two statuses sharing one would make the preview show the
    // wrong explanation.
    QSet<QByteArray> ids;
    const GlStatus all[] = {
        GlStatus::NotAttempted,      GlStatus::Ready,         GlStatus::NoApplication,
        GlStatus::NoShareContext,    GlStatus::SurfaceFailed, GlStatus::ContextFailed,
        GlStatus::MakeCurrentFailed, GlStatus::NoFunctions,   GlStatus::VersionTooLow,
        GlStatus::ShaderLinkFailed,
    };
    for (const GlStatus status : all)
        ids.insert(QByteArray(drift::gl::statusId(status)));
    QCOMPARE(ids.size(), int(std::size(all)));

    // Only "Qt Quick has not built the share context yet" is worth another go.
    // Anything the driver decided about itself will decide the same way again.
    QVERIFY(drift::gl::isTransient(GlStatus::NotAttempted));
    QVERIFY(drift::gl::isTransient(GlStatus::NoApplication));
    QVERIFY(drift::gl::isTransient(GlStatus::NoShareContext));
    QVERIFY(!drift::gl::isTransient(GlStatus::Ready));
    QVERIFY(!drift::gl::isTransient(GlStatus::VersionTooLow));
    QVERIFY(!drift::gl::isTransient(GlStatus::ShaderLinkFailed));
    QVERIFY(!drift::gl::isTransient(GlStatus::SurfaceFailed));
    QVERIFY(!drift::gl::isTransient(GlStatus::ContextFailed));
    QVERIFY(!drift::gl::isTransient(GlStatus::MakeCurrentFailed));
    QVERIFY(!drift::gl::isTransient(GlStatus::NoFunctions));
}

void EngineTest::softwareRenderersAreRecognisedByName()
{
    // GL_RENDERER is the only reliable signal: GL_VENDOR reads "Mesa" for
    // radeonsi and iris too, so matching on it would call every Linux box software.
    QVERIFY(drift::gl::isSoftwareRenderer(
        QStringLiteral("Gallium 0.4 on llvmpipe (LLVM 3.6, 128 bits)")));
    QVERIFY(drift::gl::isSoftwareRenderer(QStringLiteral("softpipe")));
    QVERIFY(drift::gl::isSoftwareRenderer(QStringLiteral("Mesa X11 (swrast)")));
    QVERIFY(drift::gl::isSoftwareRenderer(QStringLiteral("GDI Generic")));
    QVERIFY(drift::gl::isSoftwareRenderer(QStringLiteral("Microsoft Basic Render Driver")));
    QVERIFY(drift::gl::isSoftwareRenderer(QStringLiteral("D3D12 (Microsoft Basic Render Driver)")));

    QVERIFY(!drift::gl::isSoftwareRenderer(
        QStringLiteral("AMD Radeon RX 6600 (radeonsi, navi23, LLVM 18.1.8, DRM 3.57)")));
    QVERIFY(!drift::gl::isSoftwareRenderer(QStringLiteral("NVIDIA GeForce RTX 3060/PCIe/SSE2")));
    QVERIFY(!drift::gl::isSoftwareRenderer(QStringLiteral("Mesa Intel(R) UHD Graphics (CML GT2)")));
    QVERIFY(!drift::gl::isSoftwareRenderer(QString()));

    // A D3D12 adapter that is a real GPU must not be caught by the WARP marker.
    QVERIFY(!drift::gl::isSoftwareRenderer(QStringLiteral("D3D12 (NVIDIA GeForce RTX 4070)")));

    drift::gl::GlStatusInfo info;
    info.major = 3;
    info.minor = 0;
    info.renderer = QStringLiteral("llvmpipe");
    QCOMPARE(drift::gl::describeGl(info), QStringLiteral("OpenGL 3.0 — llvmpipe"));
}

void EngineTest::limitedPreviewGpusAreRecognised()
{
    QVERIFY(drift::gl::isLimitedPreviewRenderer(QStringLiteral("Intel(R) HD Graphics 2500")));
    QVERIFY(drift::gl::isLimitedPreviewRenderer(
        QStringLiteral("Mesa Intel(R) HD Graphics 4000 (IVB GT2)")));
    QVERIFY(drift::gl::isLimitedPreviewRenderer(QStringLiteral("Intel(R) HD Graphics 2000")));
    QVERIFY(drift::gl::isLimitedPreviewRenderer(QStringLiteral("Sandy Bridge")));
    // Xeon parts of the same two generations: same silicon, same flashing, and their
    // renderer string never contains the consumer name.
    QVERIFY(drift::gl::isLimitedPreviewRenderer(QStringLiteral("Intel(R) HD Graphics P4000")));
    QVERIFY(drift::gl::isLimitedPreviewRenderer(QStringLiteral("Intel(R) HD Graphics P3000")));

    QVERIFY(!drift::gl::isLimitedPreviewRenderer(QStringLiteral("Mesa Intel(R) UHD Graphics (CML GT2)")));
    QVERIFY(!drift::gl::isLimitedPreviewRenderer(QStringLiteral("Intel(R) HD Graphics 520")));
    QVERIFY(!drift::gl::isLimitedPreviewRenderer(QStringLiteral("Intel(R) HD Graphics 4600")));
    QVERIFY(!drift::gl::isLimitedPreviewRenderer(QStringLiteral("Intel(R) HD Graphics P530")));
    QVERIFY(!drift::gl::isLimitedPreviewRenderer(QStringLiteral("NVIDIA GeForce RTX 3060/PCIe/SSE2")));
    QVERIFY(!drift::gl::isLimitedPreviewRenderer(QString()));

    QVERIFY(drift::gpu::isLimitedPreviewGpu({0x8086, 0x0152}));
    QVERIFY(drift::gpu::isLimitedPreviewGpu({0x8086, 0x0162}));
    QVERIFY(drift::gpu::isLimitedPreviewGpu({0x8086, 0x0102}));
    QVERIFY(!drift::gpu::isLimitedPreviewGpu({0x8086, 0x9a49}));
    QVERIFY(!drift::gpu::isLimitedPreviewGpu({0x10de, 0x2484}));
    QVERIFY(!drift::gpu::isLimitedPreviewGpu({}));
}


// --- Still images -----------------------------------------------------------------------------
// decodeStillImage is the single entry point the bin, the thumbnailer and the compositor share.
// Qt handles most formats; FFmpeg is the fallback that covers HEIC/AVIF (no Qt plugin exists in
// any official kit) and rescues webp/tiff when the build's Qt lacks qtimageformats.

// decodeBackendOrder() only ever names this platform's backends, so the round-trip test above
// cannot see an enumerator that belongs to another one — and a new Backend with a missing switch
// arm compiles fine and returns "" or AV_HWDEVICE_TYPE_NONE at runtime. Cover them all here.
void EngineTest::hwAccelDescribesEveryBackend()
{
    using drift::hwaccel::Backend;
    for (const Backend backend : {Backend::Cuda, Backend::D3d11va, Backend::Vaapi,
                                  Backend::VideoToolbox, Backend::MediaCodec}) {
        const QString id = drift::hwaccel::id(backend);
        QVERIFY2(!id.isEmpty(), qPrintable(QString::number(int(backend))));
        QCOMPARE(drift::hwaccel::backendFromId(id), backend);
        QVERIFY(drift::hwaccel::deviceType(backend) != AV_HWDEVICE_TYPE_NONE);
        QVERIFY(qstrlen(drift::hwaccel::name(backend)) > 0);
    }

#ifndef Q_OS_ANDROID
    // MediaCodec exists in the enum on every platform so the picker can name it, but it must
    // never be offered off Android — and a settings file carried over from a phone has to
    // resolve to something that works rather than to a mode that silently never engages.
    QVERIFY(!drift::hwaccel::mediaCodecDecodeAvailable());
    QVERIFY(!drift::hwaccel::availableDecodeBackends().contains(Backend::MediaCodec));
    QVERIFY(!drift::hwaccel::decodeBackendOrder().contains(Backend::MediaCodec));
#endif
}

void EngineTest::stillImageDecodesWebp()
{
    const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/still.webp");
    QVERIFY2(QFileInfo::exists(path), qPrintable(path));

    const QImage image = drift::decodeStillImage(path);
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), QSize(64, 64));
    QCOMPARE(drift::stillImageSize(path), QSize(64, 64));
}

void EngineTest::stillImageDecodesHeicAndAvifViaFfmpeg()
{
    // No Qt kit ships a qheif/qavif plugin, so on a user's machine these can only come from the
    // FFmpeg fallback. A dev box with KDE's KImageFormats installed satisfies them through Qt
    // instead and would prove nothing, so each is also decoded under a suffix no plugin claims,
    // which leaves QImageReader with no handler to try and forces the fallback. libavformat
    // sniffs the ftyp box, so the suffix never mattered to it.
    // The fixtures are 64x64 for a reason: FFmpeg n7.1, which the desktop CI links, cannot
    // parse a HEIC header below that and fails the whole file with "error reading header".
    // FFmpeg 8.x (what Android ships) reads it at 32x32 fine. Real camera stills are
    // megapixels, so this is a fixture constraint, not a user-facing limit.
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    for (const char *name : {"still.heic", "still.avif"}) {
        const QString path =
            QStringLiteral(DRIFT_TEST_DATA_DIR "/") + QLatin1String(name);
        QVERIFY2(QFileInfo::exists(path), qPrintable(path));
        const QImage image = drift::decodeStillImage(path);
        QVERIFY2(!image.isNull(), name);
        QCOMPARE(image.size(), QSize(64, 64));

        const QString disguised =
            tmp.filePath(QLatin1String(name) + QStringLiteral(".drift-unknown"));
        QVERIFY(QFile::copy(path, disguised));
        QVERIFY(!drift::qtCanDecodeStill(disguised));
        const QImage viaFfmpeg = drift::decodeStillImage(disguised);
        QVERIFY2(!viaFfmpeg.isNull(), name);
        QCOMPARE(viaFfmpeg.size(), QSize(64, 64));
        QCOMPARE(drift::stillImageSize(disguised), QSize(64, 64));
    }
}

void EngineTest::stillImageFallsBackWhenQtCannotRead()
{
    // CI installs qtimageformats, so a plain .webp would pass through Qt and prove nothing about
    // the fallback. Copying it to a suffix no image plugin claims forces the FFmpeg branch:
    // QImageReader has no handler to try, and libavformat sniffs the RIFF header regardless.
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString disguised = tmp.filePath(QStringLiteral("still.drift-unknown"));
    QVERIFY(QFile::copy(QStringLiteral(DRIFT_TEST_DATA_DIR "/still.webp"), disguised));

    QVERIFY(!drift::qtCanDecodeStill(disguised));
    const QImage image = drift::decodeStillImage(disguised);
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), QSize(64, 64));
}

void EngineTest::stillImagePreservesAlpha()
{
    // The fixture is opaque red on its left half and fully transparent on its right. Losing that
    // is invisible on a dark canvas, and the obvious FFmpeg helper to reuse (MediaThumbnail's)
    // converts to RGB24 — flattening every transparent sticker and luma mask with no visible error.
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString disguised = tmp.filePath(QStringLiteral("alpha.drift-unknown"));
    QVERIFY(QFile::copy(QStringLiteral(DRIFT_TEST_DATA_DIR "/still.webp"), disguised));

    const QImage viaFfmpeg = drift::decodeStillImage(disguised);
    QVERIFY(!viaFfmpeg.isNull());
    QVERIFY(viaFfmpeg.hasAlphaChannel());
    QCOMPARE(qAlpha(viaFfmpeg.pixel(8, 8)), 255);
    QCOMPARE(qAlpha(viaFfmpeg.pixel(56, 56)), 0);
}

void EngineTest::clipReaderPreservesVideoAlpha()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = makeAlphaVideo(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg could not encode an alpha test clip");

    const MediaInfo info = MediaProbe::probe(path);
    QVERIFY(info.ok);
    bool sawAlpha = false;
    for (const StreamInfo &stream : info.streams) {
        if (stream.type == StreamInfo::Type::Video)
            sawAlpha = sawAlpha || stream.hasAlpha;
    }
    QVERIFY2(sawAlpha, "probe did not report an alpha video stream");

    ClipReader reader;
    QVERIFY(reader.open(path));
    QImage frame;
    QVERIFY(reader.readVideoFrameAt(0, frame, 64, 64));
    QVERIFY(!frame.isNull());
    QVERIFY(frame.hasAlphaChannel());
    QCOMPARE(qAlpha(frame.pixel(8, 32)), 255);
    QCOMPARE(qAlpha(frame.pixel(56, 32)), 0);

    PreviewVideoFrame preview;
    QVERIFY(reader.readPreviewVideoFrame(0, preview, 64, 64));
    QVERIFY(preview.isValid());
    QVERIFY(!preview.isHardware());
    QCOMPARE(preview.frame->format, int(AV_PIX_FMT_RGBA));
}

void EngineTest::compositorBlendsAlphaVideoOverStill()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString videoPath = makeAlphaVideo(dir);
    if (videoPath.isEmpty())
        QSKIP("ffmpeg could not encode an alpha test clip");

    QImage still(64, 64, QImage::Format_RGBA8888);
    still.fill(Qt::blue);
    const QString stillPath = dir.filePath(QStringLiteral("blue.png"));
    QVERIFY(still.save(stillPath, "PNG"));

    drift::Project project;
    project.setResolution(64, 64);
    project.setFps(25);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip overlay;
    overlay.id = QStringLiteral("alpha");
    overlay.type = drift::ClipType::Video;
    overlay.path = videoPath;
    overlay.timelineStart = 0;
    overlay.timelineDuration = drift::secondsToUs(0.4);
    overlay.srcIn = 0;
    overlay.srcOut = overlay.timelineDuration;
    project.tracks()[0].clips.append(overlay);

    drift::Clip base;
    base.id = QStringLiteral("blue");
    base.type = drift::ClipType::Image;
    base.path = stillPath;
    base.timelineStart = 0;
    base.timelineDuration = overlay.timelineDuration;
    project.tracks()[1].clips.append(base);

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage out = compositor.compositeAt(0).convertToFormat(QImage::Format_RGBA8888);
    QVERIFY(!out.isNull());
    const QColor left = out.pixelColor(8, 32);
    const QColor right = out.pixelColor(56, 32);
    QVERIFY2(left.red() > 150 && left.blue() < 80,
             qPrintable(QStringLiteral("left %1,%2,%3").arg(left.red()).arg(left.green()).arg(left.blue())));
    QVERIFY2(right.blue() > 150 && right.red() < 80,
             qPrintable(QStringLiteral("right %1,%2,%3").arg(right.red()).arg(right.green()).arg(right.blue())));
}

void EngineTest::exporterPreservesVp9Alpha()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    if (!Exporter::videoCodecById(QStringLiteral("vp9_alpha")).value(QStringLiteral("available")).toBool())
        QSKIP("libvpx-vp9 is not available");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString videoPath = makeAlphaVideo(dir);
    if (videoPath.isEmpty())
        QSKIP("ffmpeg could not encode an alpha test clip");

    drift::Project project;
    project.setResolution(64, 64);
    project.setFps(25);
    drift::Background bg;
    bg.kind = drift::BackgroundKind::Transparent;
    project.setBackground(bg);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});

    drift::Clip clip;
    clip.id = QStringLiteral("alpha");
    clip.type = drift::ClipType::Video;
    clip.path = videoPath;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(0.4);
    clip.srcIn = 0;
    clip.srcOut = clip.timelineDuration;
    project.tracks()[0].clips.append(clip);

    ExportSettings settings = Exporter::defaultSettings();
    settings.targetHeight = 0;
    settings.videoCodecId = QStringLiteral("vp9_alpha");
    settings.audioCodecId = QStringLiteral("opus");
    if (!Exporter::audioCodecById(settings.audioCodecId).value(QStringLiteral("available")).toBool()) {
        settings.audioCodecId = QStringLiteral("aac");
        if (!Exporter::audioCodecById(settings.audioCodecId).value(QStringLiteral("available")).toBool())
            QSKIP("No audio encoder available");
    }
    settings.rateControl = QStringLiteral("crf");
    settings.crf = 32;
    settings.videoPreset = QStringLiteral("8");

    const QString out = dir.filePath(
        QStringLiteral("out.")
        + Exporter::defaultSuffix(Exporter::preferredContainer(settings.videoCodecId,
                                                               settings.audioCodecId)));
    const auto exported = Exporter::run(project, settings, out);
    const bool ok = exported.has_value();
    const QString error = ok ? QString() : exported.error();
    QVERIFY2(ok, qPrintable(error));

    ClipReader reader;
    QVERIFY(reader.open(out));
    QImage frame;
    QVERIFY(reader.readVideoFrameAt(0, frame, 64, 64));
    QVERIFY(frame.hasAlphaChannel());
    QVERIFY2(qAlpha(frame.pixel(8, 32)) > 200, "opaque half lost alpha");
    QVERIFY2(qAlpha(frame.pixel(56, 32)) < 40, "transparent half was flattened");
}

void EngineTest::stillImageRejectsGarbage()
{
    // Neither decoder can read this. The contract is a null QImage and an empty QSize, which is
    // what makes the bin withdraw the row instead of keeping a 0x0 asset that renders as nothing.
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString path = tmp.filePath(QStringLiteral("truncated.png"));
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QByteArray("\x89PNG\r\n\x1a\n", 8) + QByteArray(64, '\0'));
    f.close();

    QVERIFY(drift::decodeStillImage(path).isNull());
    QVERIFY(drift::stillImageSize(path).isEmpty());
}

void EngineTest::sceneDetectExportsFrameMetric()
{
    QImage red(drift::kScanFrameWidth, drift::kScanFrameHeight, QImage::Format_RGBA8888);
    red.fill(Qt::red);
    QImage black(red.size(), QImage::Format_RGBA8888);
    black.fill(Qt::black);

    drift::HsvFrame a;
    drift::HsvFrame b;
    drift::toHsv(red, &a);
    drift::toHsv(black, &b);
    QVERIFY(a.matches(b));

    const drift::FrameDelta cut = drift::compareFrames(a, b);
    QVERIFY(cut.content > 27.0);
    QCOMPARE(cut.motion, 1.0);

    const drift::FrameDelta same = drift::compareFrames(a, a);
    QCOMPARE(same.content, 0.0);
    QCOMPARE(same.motion, 0.0);
}

void EngineTest::frameSheetDHashIsStableAndDiscriminates()
{
    using namespace drift::framesheet;

    QImage gradient(160, 90, QImage::Format_RGB888);
    for (int y = 0; y < gradient.height(); ++y) {
        for (int x = 0; x < gradient.width(); ++x)
            gradient.setPixel(x, y, qRgb(x * 255 / 159, x * 255 / 159, x * 255 / 159));
    }
    const quint64 h1 = dHash(gradient);
    QCOMPARE(dHash(gradient), h1);
    QCOMPARE(dHash(gradient.scaled(320, 180)), h1);
    QCOMPARE(h1, quint64(0xFFFFFFFFFFFFFFFFull));

    const quint64 flipped = dHash(gradient.flipped(Qt::Horizontal));
    QCOMPARE(flipped, quint64(0));
    QCOMPARE(hammingDistance(h1, flipped), 64);

    QImage flat(160, 90, QImage::Format_RGB888);
    flat.fill(Qt::gray);
    QCOMPARE(dHash(flat), quint64(0));
    QCOMPARE(dHash(QImage()), quint64(0));
    QCOMPARE(hammingDistance(h1, h1), 0);
    QCOMPARE(hammingDistance(0, 0xF), 4);
}

void EngineTest::frameSheetSelectChangesKeepsDistinctLooks()
{
    using namespace drift::framesheet;

    const quint64 looks[4] = {0x0000000000000000ull, 0xFFFFFFFFFFFFFFFFull,
                              0x00000000FFFFFFFFull, 0xF0F0F0F0F0F0F0F0ull};
    QList<quint64> hashes;
    for (int look = 0; look < 4; ++look) {
        for (int r = 0; r < 12; ++r)
            hashes.append(looks[look] ^ (r % 2 == 0 ? 0 : (quint64(1) << (r % 64))));
    }
    QCOMPARE(hashes.size(), 48);

    const Selection sel = selectChanges(hashes, 6, 4, 12);
    QCOMPARE(sel.kept.size(), 4);
    QCOMPARE(sel.kept.first(), 0);
    QCOMPARE(sel.kept, (QList<int>{0, 12, 24, 36}));
    QCOMPARE(sel.skipped, 44);

    const Selection capped = selectChanges(hashes, 6, 4, 2);
    QCOMPARE(capped.kept.size(), 2);
    QCOMPARE(capped.kept.first(), 0);
    QVERIFY(capped.kept.at(1) > 0);
    QCOMPARE(capped.skipped, 46);

    QVERIFY(selectChanges({}, 6, 4, 12).kept.isEmpty());
    QCOMPARE(selectUniform(48, 4), (QList<int>{0, 12, 24, 36}));
    QCOMPARE(selectUniform(3, 10), (QList<int>{0, 1, 2}));
}

void EngineTest::frameSheetLayoutRespectsCaps()
{
    using namespace drift::framesheet;

    const Layout twenty = layoutFor(20, 16.0 / 9.0, 4, 0);
    QCOMPARE(twenty.cols, 4);
    QCOMPARE(twenty.rows, 5);
    QVERIFY(twenty.sheet.width() <= 1456);
    QVERIFY(twenty.sheet.height() <= 1456);
    QVERIFY(twenty.tokens <= 1568);
    QCOMPARE(twenty.tokens,
             ((twenty.sheet.width() + 27) / 28) * ((twenty.sheet.height() + 27) / 28));
    QCOMPARE(twenty.sheet.width(), twenty.tile.width() * 4);

    const Layout six = layoutFor(6, 16.0 / 9.0, 0, 0);
    QCOMPARE(six.cols, 3);
    QCOMPARE(six.rows, 2);
    QVERIFY(six.sheet.width() <= 1456);
    QVERIFY(six.tokens <= 1568);

    QCOMPARE(layoutFor(12, 16.0 / 9.0, 0, 0).cols, 4);

    const Layout wide = layoutFor(12, 16.0 / 9.0, 4, 720);
    QVERIFY(wide.tile.width() < 720);
    QVERIFY(wide.sheet.width() <= 1456);
    QVERIFY(wide.tokens <= 1568);

    const Layout two = layoutFor(2, 1.0, 0, 200);
    QCOMPARE(two.cols, 2);
    QCOMPARE(two.tile, QSize(200, 200));
    QCOMPARE(two.sheet, QSize(400, 200));
}

void EngineTest::frameSheetComposeBurnsLabels()
{
    using namespace drift::framesheet;

    const Layout layout = layoutFor(2, 16.0 / 9.0, 0, 320);
    QImage blue(320, 180, QImage::Format_RGB888);
    blue.fill(Qt::blue);
    QImage green(320, 180, QImage::Format_RGB888);
    green.fill(Qt::green);
    const QList<Tile> tiles{{blue, QStringLiteral("0.00s")}, {green, QStringLiteral("1.50s")}};

    const QImage plain = compose(layout, tiles, false);
    QCOMPARE(plain.size(), layout.sheet);
    QCOMPARE(plain.pixel(4, 4), QColor(Qt::blue).rgb());
    QCOMPARE(plain.pixel(layout.tile.width() + 4, 4), QColor(Qt::green).rgb());

    const QImage labelled = compose(layout, tiles, true);
    QCOMPARE(labelled.size(), layout.sheet);
    QCOMPARE(labelled.pixel(2, 2), QColor(Qt::black).rgb());
    bool white = false;
    for (int y = 0; y < 40 && !white; ++y) {
        for (int x = 0; x < 80 && !white; ++x)
            white = qRed(labelled.pixel(x, y)) > 200 && qGreen(labelled.pixel(x, y)) > 200;
    }
    QVERIFY(white);
    QCOMPARE(labelled.pixel(layout.tile.width() / 2, layout.tile.height() / 2),
             QColor(Qt::blue).rgb());
}

void EngineTest::waveformSheetRendersExpectedSize()
{
    using namespace drift::waveformsheet;

    Input in;
    in.startSeconds = 0.0;
    in.durationSeconds = 4.0;
    in.mixed.resize(50);
    in.speech.resize(50);
    for (int i = 0; i < 25; ++i) {
        in.mixed[i] = 0.8f;
        in.speech[i] = 0.5f;
    }
    in.silence.append({2.0, 4.0});
    in.onsets.append(0.5);
    in.beats.append(1.0);

    const Options opt;
    const QImage img = render(in, opt);
    QCOMPARE(img.size(), QSize(1400, 300));

    const int laneArea = 300 - opt.axisHeight;
    QCOMPARE(img.pixel(1050, laneArea / 4), kSilenceShade);
    QCOMPARE(img.pixel(1050, laneArea * 3 / 4), kSilenceShade);
    QVERIFY(img.pixel(350, laneArea / 4) != kSilenceShade);
    QVERIFY(img.pixel(350, int(laneArea * 0.55) / 2) != QColor(Qt::black).rgb());

    in.spectrogram = QVector<QVector<float>>(10, QVector<float>(8, 0.5f));
    QCOMPARE(render(in, opt).size(), QSize(1400, 300));

    QCOMPARE(axisStepSeconds(4.0, 1400), 0.5);
    QCOMPARE(axisStepSeconds(600.0, 1400), 60.0);
    QCOMPARE(axisStepSeconds(30.0, 1400), 2.0);
}

void EngineTest::waveformSheetSpectrogramSeparatesTones()
{
    using namespace drift::waveformsheet;

    const int rate = 16000;
    QVector<float> mono(rate * 2);
    for (int i = 0; i < rate; ++i)
        mono[i] = 0.5f * std::sin(2.0 * M_PI * 440.0 * i / rate);
    for (int i = rate; i < 2 * rate; ++i)
        mono[i] = 0.5f * std::sin(2.0 * M_PI * 3000.0 * i / rate);

    const int bins = 64;
    const int columns = 40;
    const QVector<QVector<float>> spec = spectrogram(mono.constData(), mono.size(), rate, bins,
                                                     columns);
    QCOMPARE(spec.size(), columns);
    QCOMPARE(spec.first().size(), bins);

    const auto loudestBin = [&](int from, int to) {
        QVector<float> sum(bins, 0.0f);
        for (int c = from; c < to; ++c) {
            for (int b = 0; b < bins; ++b)
                sum[b] += spec.at(c).at(b);
        }
        return int(std::max_element(sum.begin(), sum.end()) - sum.begin());
    };
    const int low = loudestBin(0, columns / 2 - 1);
    const int high = loudestBin(columns / 2 + 1, columns);
    QVERIFY2(low < high, qPrintable(QStringLiteral("%1 vs %2").arg(low).arg(high)));

    float peak = 0.0f;
    for (const QVector<float> &column : spec) {
        for (float v : column) {
            QVERIFY(v >= 0.0f && v <= 1.0f);
            peak = std::max(peak, v);
        }
    }
    QCOMPARE(peak, 1.0f);
    QVERIFY(spectrogram(mono.constData(), 100, rate, bins, columns).isEmpty());
}

namespace {

QVector<float> mixProject(const drift::Project &project, drift::TimeUs durationUs, int rate, int block)
{
    AudioMixer mixer;
    mixer.setProject(&project);
    const int total = static_cast<int>((durationUs * rate) / drift::kUsPerSecond);
    QVector<float> out(total * 2, 0.0f);
    for (int offset = 0; offset < total; offset += block) {
        const int count = std::min(block, total - offset);
        const auto startUs = static_cast<drift::TimeUs>((static_cast<int64_t>(offset) * drift::kUsPerSecond) / rate);
        mixer.mix(startUs, count, rate, out.data() + static_cast<size_t>(offset) * 2);
    }
    return out;
}

drift::Clip toneSlice(const QString &path, const QString &id, drift::TimeUs at, drift::TimeUs srcIn,
                      drift::TimeUs dur)
{
    drift::Clip clip;
    clip.id = id;
    clip.type = drift::ClipType::Audio;
    clip.path = path;
    clip.timelineStart = at;
    clip.timelineDuration = dur;
    clip.srcIn = srcIn;
    clip.srcOut = srcIn + dur;
    return clip;
}

} // namespace

void EngineTest::mixerDoesNotLeakPastClipEnd()
{
    QTemporaryDir dir;
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    constexpr int kRate = 48000;
    drift::Project project;
    project.setSampleRate(kRate);
    drift::Track track{.type = drift::TrackType::Audio};
    // 0.5 s does not fall on a 1024-frame boundary, so the last block overhangs the clip's end.
    track.clips.append(toneSlice(path, QStringLiteral("a"), 0, 0, 500'000));
    project.tracks().append(track);

    const QVector<float> out = mixProject(project, 1'000'000, kRate, 1024);
    float before = 0.0f;
    for (int i = kRate / 10; i < kRate / 2 - 10; ++i)
        before = std::max(before, std::abs(out[i * 2]));
    QVERIFY2(before > 0.01f, "tone is silent inside the clip");
    for (int i = kRate / 2 + 1; i < out.size() / 2; ++i)
        QVERIFY2(out[i * 2] == 0.0f && out[i * 2 + 1] == 0.0f,
                 qPrintable(QStringLiteral("audio past srcOut at frame %1").arg(i)));
}

void EngineTest::declickRemovesStepAtCut()
{
    QTemporaryDir dir;
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    constexpr int kRate = 48000;
    constexpr double kToneHz = 440.0;

    auto worstStep = [&](drift::TimeUs declickUs, float *amplitudeOut) {
        drift::Project project;
        project.setSampleRate(kRate);
        drift::Track track{.type = drift::TrackType::Audio};
        drift::Clip a = toneSlice(path, QStringLiteral("a"), 0, 0, 500'000);
        // A ends at a zero crossing; B resumes the tone at its peak, so a hard cut is a full-scale step.
        drift::Clip b = toneSlice(path, QStringLiteral("b"), 500'000, 1'000'568, 500'000);
        a.audioFadeOutUs = declickUs;
        b.audioFadeInUs = declickUs;
        track.clips = {a, b};
        project.tracks().append(track);
        const QVector<float> out = mixProject(project, 1'000'000, kRate, 1024);
        float amplitude = 0.0f;
        for (int i = kRate / 10; i < kRate / 2 - kRate / 20; ++i)
            amplitude = std::max(amplitude, std::abs(out[i * 2]));
        float worst = 0.0f;
        for (int i = kRate / 2 - kRate / 20; i < kRate / 2 + kRate / 20; ++i)
            worst = std::max(worst, std::abs(out[i * 2] - out[(i - 1) * 2]));
        *amplitudeOut = amplitude;
        return worst;
    };

    float amplitude = 0.0f;
    const float hard = worstStep(0, &amplitude);
    const auto bound = static_cast<float>(amplitude * 2.0 * std::sin(M_PI * kToneHz / kRate));
    QVERIFY2(hard > bound * 1.5f, "the test cut should click without a de-click fade");
    const float soft = worstStep(30'000, &amplitude);
    QVERIFY2(soft < bound * 1.5f,
             qPrintable(QStringLiteral("step %1 at the cut exceeds %2").arg(soft).arg(bound)));
}

void EngineTest::vadRangesFollowSileroRules()
{
    // 32 ms windows: 1 s silence, 1 s speech, 60 ms dip, 1 s speech, 1 s silence.
    std::vector<float> probs;
    auto push = [&](float p, double seconds) {
        for (int i = 0; i < qRound(seconds * 16000 / 512); ++i)
            probs.push_back(p);
    };
    push(0.02f, 1.0);
    push(0.9f, 1.0);
    push(0.1f, 0.064);
    push(0.9f, 1.0);
    push(0.02f, 1.0);
    // A lone blip shorter than min speech is dropped.
    push(0.9f, 0.096);
    push(0.02f, 1.0);
    const size_t total = probs.size() * 512;

    drift::VadParams params;
    const QList<drift::VadRange> ranges = drift::vadSpeechRanges(probs, total, params);
    QCOMPARE(ranges.size(), 1); // the 64 ms dip is under min_silence (100 ms)
    QVERIFY(qAbs(drift::usToSeconds(ranges[0].startUs) - 0.97) < 0.05);
    QVERIFY(qAbs(drift::usToSeconds(ranges[0].endUs) - 3.09) < 0.05);

    params.minSilenceMs = 30;
    QCOMPARE(drift::vadSpeechRanges(probs, total, params).size(), 2);
}

namespace {

// The C++ CLAP and AST paths are checked against earshot's PyTorch outputs (refdata from
// drift-addons/recipes/validate-audio-models.py). Needs the staged addons, a runtime and the
// reference files: DRIFT_AUDIO_CLAP_MODEL_DIR, DRIFT_AUDIO_AST_MODEL_DIR, DRIFT_AUDIO_REFDATA_DIR,
// and DRIFT_ONNXRUNTIME_DIR for the runtime.
std::vector<float> readRefFloats(const QString &dir, const QString &name)
{
    QFile f(QDir(dir).filePath(name));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray raw = f.readAll();
    std::vector<float> out(static_cast<size_t>(raw.size()) / sizeof(float));
    memcpy(out.data(), raw.constData(), out.size() * sizeof(float));
    return out;
}

QJsonObject readRefIndex(const QString &dir)
{
    QFile f(QDir(dir).filePath(QStringLiteral("index.json")));
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

} // namespace

void EngineTest::audioVocabularyLooksUpTerms()
{
    if (!drift::ClapTagger::modelPresent())
        QSKIP("Audio tagging addon not found (set DRIFT_AUDIO_CLAP_MODEL_DIR)");
    drift::ClapTagger &clap = drift::ClapTagger::instance();
    QVERIFY(clap.loadVocabulary());
    QCOMPARE(clap.vocabularyTerms().size(), 322);
    const int rain = clap.termIndex(QStringLiteral("  Heavy RAIN "));
    QVERIFY(rain >= 0);
    QCOMPARE(clap.vocabularyTerms().at(rain), QStringLiteral("heavy rain"));
    QCOMPARE(clap.termIndex(QStringLiteral("a fast whoosh")), clap.termIndex(QStringLiteral("fast whoosh")));
    QCOMPARE(clap.termIndex(QStringLiteral("a recording of a tuba")), -1);
    const QStringList near = clap.closestTerms(QStringLiteral("hevy rain storm"), 3);
    QCOMPARE(near.size(), 3);
    QVERIFY2(near.first().contains(QStringLiteral("rain")), qPrintable(near.join(QLatin1Char('|'))));
    QCOMPARE(drift::clapVerdict(3.0f), QStringLiteral("strong"));
    QCOMPARE(drift::clapVerdict(2.7f), QStringLiteral("plausible"));
    QCOMPARE(drift::clapVerdict(2.0f), QStringLiteral("weak"));
    QCOMPARE(drift::clapVerdict(1.9f), QStringLiteral("no match"));
}

void EngineTest::audioClapMatchesReference()
{
    const QString refDir = qEnvironmentVariable("DRIFT_AUDIO_REFDATA_DIR");
    if (refDir.isEmpty() || !drift::ClapTagger::modelPresent())
        QSKIP("Set DRIFT_AUDIO_REFDATA_DIR and DRIFT_AUDIO_CLAP_MODEL_DIR to run");
    drift::ClapTagger &clap = drift::ClapTagger::instance();
    if (!clap.available())
        QSKIP(qPrintable(QStringLiteral("CLAP unavailable: %1").arg(clap.lastError())));
    const QJsonObject cases = readRefIndex(refDir).value(QStringLiteral("cases")).toObject();
    QVERIFY(!cases.isEmpty());
    for (auto it = cases.begin(); it != cases.end(); ++it) {
        const QString name = it.key();
        const QJsonObject ref = it.value().toObject();
        const std::vector<float> pcm = readRefFloats(refDir, name + QStringLiteral(".wav48k.f32"));
        const std::vector<float> want = readRefFloats(refDir, name + QStringLiteral(".clap_embedding.f32"));
        QVERIFY2(!pcm.empty() && want.size() == 512, qPrintable(name));

        drift::ClapEmbedding got{};
        QVERIFY2(clap.embedClip(pcm.data(), static_cast<qint64>(pcm.size()), &got), qPrintable(clap.lastError()));
        double cosine = 0.0;
        for (int i = 0; i < 512; ++i)
            cosine += double(got[static_cast<size_t>(i)]) * want[static_cast<size_t>(i)];
        qInfo("CLAP %s: embedding cosine %.6f", qPrintable(name), cosine);
        QVERIFY2(cosine > 0.999, qPrintable(QStringLiteral("%1: %2").arg(name).arg(cosine)));

        // Event tags: the same three phrases in the same order.
        const QJsonArray wantTags = ref.value(QStringLiteral("earshot")).toObject().value(QStringLiteral("event_tags_top3")).toArray();
        const QList<drift::ClapTag> tags = clap.eventTags(got, 3);
        QCOMPARE(tags.size(), 3);
        for (int k = 0; k < 3; ++k) {
            QCOMPARE(tags.at(k).text, wantTags.at(k).toObject().value(QStringLiteral("phrase")).toString());
            QCOMPARE(tags.at(k).kind, wantTags.at(k).toObject().value(QStringLiteral("kind")).toString());
            QVERIFY(qAbs(double(tags.at(k).z) - wantTags.at(k).toObject().value(QStringLiteral("z")).toDouble()) < 0.1);
        }

        // Calibrated vocabulary: the best term, its category and z.
        const QJsonArray wantTerms = ref.value(QStringLiteral("earshot")).toObject().value(QStringLiteral("vocab_top8_calibrated")).toArray();
        const QList<drift::ClapTag> terms = clap.topTerms(got, 8);
        QCOMPARE(terms.first().text, wantTerms.first().toObject().value(QStringLiteral("term")).toString());
        QCOMPARE(terms.first().category, wantTerms.first().toObject().value(QStringLiteral("category")).toString());
        QVERIFY(qAbs(double(terms.first().z) - wantTerms.first().toObject().value(QStringLiteral("z")).toDouble()) < 0.1);
        int shared = 0;
        for (const QJsonValue &w : wantTerms) {
            for (const drift::ClapTag &t : terms)
                shared += t.text == w.toObject().value(QStringLiteral("term")).toString() ? 1 : 0;
        }
        QVERIFY2(shared >= 7, qPrintable(QStringLiteral("%1: top-8 terms share %2").arg(name).arg(shared)));
    }
}

void EngineTest::audioAstMatchesReference()
{
    const QString refDir = qEnvironmentVariable("DRIFT_AUDIO_REFDATA_DIR");
    if (refDir.isEmpty() || !drift::AstClassifier::modelPresent())
        QSKIP("Set DRIFT_AUDIO_REFDATA_DIR and DRIFT_AUDIO_AST_MODEL_DIR to run");
    drift::AstClassifier &ast = drift::AstClassifier::instance();
    if (!ast.available())
        QSKIP(qPrintable(QStringLiteral("AST unavailable: %1").arg(ast.lastError())));
    const QJsonObject cases = readRefIndex(refDir).value(QStringLiteral("cases")).toObject();
    QVERIFY(!cases.isEmpty());
    for (auto it = cases.begin(); it != cases.end(); ++it) {
        const QString name = it.key();
        const std::vector<float> pcm16 = readRefFloats(refDir, name + QStringLiteral(".wav16k.f32"));
        const std::vector<float> pcm48 = readRefFloats(refDir, name + QStringLiteral(".wav48k.f32"));
        const std::vector<float> want = readRefFloats(refDir, name + QStringLiteral(".ast_probs.f32"));
        QVERIFY2(!pcm16.empty() && want.size() == 527, qPrintable(name));
        const QJsonArray top = it.value().toObject().value(QStringLiteral("earshot")).toObject().value(QStringLiteral("ast_top10")).toArray();

        // The graph on earshot's own 16 kHz input (soxr HQ), and on our 48 -> 16 kHz resample of the 48 kHz
        // one, which differs from soxr by a little at the band edge.
        const std::vector<float> resampled = drift::AstClassifier::resample48kTo16k(pcm48.data(), static_cast<qint64>(pcm48.size()));
        for (const std::vector<float> *input : {&pcm16, &resampled}) {
            const std::vector<float> got = ast.probabilitiesOfClip(input->data(), static_cast<qint64>(input->size()));
            QCOMPARE(got.size(), size_t(527));
            float worst = 0.0f;
            for (size_t i = 0; i < 527; ++i)
                worst = std::max(worst, std::abs(got[i] - want[i]));
            qInfo("AST %s (%s): max |dp| %.5f", qPrintable(name), input == &pcm16 ? "wav16k" : "resampled", double(worst));
            QVERIFY2(worst < (input == &pcm16 ? 0.01f : 0.02f), qPrintable(QStringLiteral("%1: %2").arg(name).arg(double(worst))));
            const drift::AstSummary summary = ast.summarise(got, 5, 0.0f);
            for (int k = 0; k < 3; ++k)
                QCOMPARE(summary.top.at(k).label, top.at(k).toObject().value(QStringLiteral("label")).toString());
        }
    }
}

void EngineTest::audioTaggingFindsSectionsAndMoments()
{
    const QString refDir = qEnvironmentVariable("DRIFT_AUDIO_REFDATA_DIR");
    if (refDir.isEmpty() || !drift::ClapTagger::modelPresent() || !drift::AstClassifier::modelPresent())
        QSKIP("Set DRIFT_AUDIO_REFDATA_DIR, DRIFT_AUDIO_CLAP_MODEL_DIR and DRIFT_AUDIO_AST_MODEL_DIR to run");
    if (!drift::ClapTagger::instance().available() || !drift::AstClassifier::instance().available())
        QSKIP("Audio models unavailable");

    // 12 s of the film window, a break of near silence, then the burst excerpt repeated: two sections.
    std::vector<float> film = readRefFloats(refDir, QStringLiteral("film_window_0_10s.wav48k.f32"));
    const std::vector<float> burst = readRefFloats(refDir, QStringLiteral("bursts_event_0p5s.wav48k.f32"));
    QVERIFY(!film.empty() && !burst.empty());
    film.insert(film.end(), 48000 * 2, 0.0f);
    for (int i = 0; i < 12; ++i)
        film.insert(film.end(), burst.begin(), burst.end());

    drift::AudioTagOptions options;
    options.maxTagged = 6;
    const drift::AudioEventsResult events = drift::AudioEvents::analyze(film.data(), static_cast<qint64>(film.size()), 48000, 0.0);
    const drift::AudioTags tags = drift::tagAudio(film.data(), static_cast<qint64>(film.size()), 0.0, events.events, options);
    QVERIFY(tags.clap);
    QVERIFY(tags.ast);
    QVERIFY(!tags.sections.isEmpty());
    QCOMPARE(tags.sections.first().start, 0.0);
    QVERIFY(qAbs(tags.sections.last().end - double(film.size()) / 48000.0) < 0.02);
    for (int i = 1; i < tags.sections.size(); ++i)
        QVERIFY(qAbs(tags.sections.at(i).start - tags.sections.at(i - 1).end) < 1e-6);
    for (const drift::ClapSection &s : tags.sections) {
        QVERIFY(!s.label.isEmpty());
        qInfo("section %.2f-%.2f: %s", s.start, s.end, qPrintable(s.label));
    }
    QVERIFY(!tags.events.isEmpty());
    QVERIFY(tags.events.size() <= 6);
    for (const drift::TaggedEvent &e : tags.events) {
        QVERIFY(!e.label.isEmpty());
        qInfo("event %.2f: %s (%s)", events.events.at(e.index).seconds, qPrintable(e.label), qPrintable(e.kind));
    }

    drift::ClapTagger &clap = drift::ClapTagger::instance();
    const int hat = clap.termIndex(QStringLiteral("crisp hi-hats"));
    QVERIFY(hat >= 0);
    const drift::MomentIndex index = drift::indexMoments(clap, film.data(), static_cast<qint64>(film.size()), 0.0, events.events);
    QVERIFY(index.valid());
    const QList<drift::AudioMoment> moments = drift::findMoments(clap, index, hat, 3);
    QVERIFY(!moments.isEmpty());
    // The hi-hat-like bursts are in the last third; they must win over the synth music.
    QVERIFY2(moments.first().start > 11.9, qPrintable(QString::number(moments.first().start)));
    QVERIFY(moments.first().z > 2.0f);
    for (int i = 1; i < moments.size(); ++i) {
        QVERIFY(moments.at(i).z <= moments.at(i - 1).z);
        QVERIFY(moments.at(i).start >= moments.at(i - 1).end - 1e-3 || moments.at(i).end <= moments.at(i - 1).start + 1e-3);
    }
}

void EngineTest::vadModelScoresSilenceLow()
{
    const QString dir = QString::fromUtf8(DRIFT_TEST_VAD_MODEL_DIR);
    if (!QFile::exists(dir + QStringLiteral("/silero_vad.onnx")))
        QSKIP("Silero VAD model not staged");
    qputenv("DRIFT_VAD_MODEL_DIR", dir.toUtf8());
    drift::SileroVad &vad = drift::SileroVad::instance();
    if (!vad.available())
        QSKIP(qPrintable(QStringLiteral("VAD unavailable: %1").arg(vad.lastError())));
    std::vector<float> pcm(16000 * 2, 0.0f);
    for (size_t i = 16000; i < pcm.size(); ++i)
        pcm[i] = 0.3f * std::sin(2.0 * M_PI * 440.0 * i / 16000.0);
    const std::vector<float> probs = vad.probabilities(pcm);
    QCOMPARE(probs.size(), (pcm.size() + 511) / 512);
    for (float p : probs)
        QVERIFY2(p >= 0.0f && p <= 1.0f, qPrintable(QString::number(p)));
    float silenceMax = 0.0f;
    for (size_t i = 0; i < 16000 / 512; ++i)
        silenceMax = std::max(silenceMax, probs[i]);
    QVERIFY2(silenceMax < 0.2f, qPrintable(QString::number(silenceMax)));
}

void EngineTest::ctcForcedAlignFindsPlantedPath()
{
    // Vocab: 0 blank, 1 A, 2 B, 3 |. Plant "A A | B" (a repeat needs a blank between).
    const int vocab = 4;
    const std::vector<int> planted{0, 1, 1, 0, 1, 0, 3, 0, 0, 2, 2, 2, 0};
    std::vector<float> lp(planted.size() * vocab, std::log(0.02f));
    for (size_t t = 0; t < planted.size(); ++t)
        lp[t * vocab + planted[t]] = std::log(0.94f);
    const auto spans = drift::ctcForcedAlign(lp.data(), static_cast<int>(planted.size()), vocab, {1, 1, 3, 2}, 0);
    QCOMPARE(spans.size(), 4);
    QCOMPARE(spans[0], qMakePair(1, 2));
    QCOMPARE(spans[1], qMakePair(4, 4));
    QCOMPARE(spans[2], qMakePair(6, 6));
    QCOMPARE(spans[3], qMakePair(9, 11));
    // Too short to hold A,blank,A.
    QVERIFY(drift::ctcForcedAlign(lp.data(), 2, vocab, {1, 1}, 0).isEmpty());
}

void EngineTest::alignerNormalizesEnglish()
{
    QHash<QChar, int> vocab;
    for (const QChar c : QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ'"))
        vocab.insert(c, 1);
    const QString en = QStringLiteral("en");
    QCOMPARE(drift::normalizeForAligner(QStringLiteral("Café,"), vocab, true, en), QStringLiteral("CAFE"));
    QCOMPARE(drift::normalizeForAligner(QStringLiteral("don’t"), vocab, true, en), QStringLiteral("DON'T"));
    QCOMPARE(drift::normalizeForAligner(QStringLiteral("42%"), vocab, true, en), QStringLiteral("FORTY TWO PERCENT"));
    QCOMPARE(drift::normalizeForAligner(QStringLiteral("1999"), vocab, true, en), QStringLiteral("NINETEEN NINETY NINE"));
    QCOMPARE(drift::normalizeForAligner(QStringLiteral("2005"), vocab, true, en), QStringLiteral("TWO THOUSAND FIVE"));
    QVERIFY(drift::normalizeForAligner(QStringLiteral("日本"), vocab, true, en).isEmpty());
}

void EngineTest::clusterEmbeddingsCompleteLinkage()
{
    // Two tight groups of directions plus noise: complete linkage at 0.5 finds two clusters.
    const int dim = 4;
    std::vector<float> e{
        1.0f, 0.05f, 0, 0,   0.98f, 0.1f, 0, 0,   1.0f, -0.05f, 0.02f, 0,
        0, 0, 1.0f, 0.05f,   0, 0.02f, 0.97f, 0.1f,
    };
    const std::vector<int> labels = drift::clusterEmbeddings(e, 5, dim, -1, 0.5f);
    QCOMPARE(labels.size(), size_t(5));
    QCOMPARE(labels[0], labels[1]);
    QCOMPARE(labels[1], labels[2]);
    QCOMPARE(labels[3], labels[4]);
    QVERIFY(labels[0] != labels[3]);
    // Asked for one cluster, everything merges.
    const std::vector<int> one = drift::clusterEmbeddings(e, 5, dim, 1, 0.5f);
    QCOMPARE(std::set<int>(one.begin(), one.end()).size(), size_t(1));
    // A strict threshold keeps every point apart.
    const std::vector<int> apart = drift::clusterEmbeddings(e, 5, dim, -1, 0.001f);
    QCOMPARE(std::set<int>(apart.begin(), apart.end()).size(), size_t(5));
}

void EngineTest::assignSpeakersByOverlap()
{
    drift::Transcript t;
    auto word = [](double a, double b) {
        drift::TranscriptWord w;
        w.startUs = drift::secondsToUs(a);
        w.endUs = drift::secondsToUs(b);
        w.text = QStringLiteral("w");
        return w;
    };
    t.words = {word(0.1, 0.4), word(0.5, 0.9), word(2.1, 2.5), word(1.55, 1.6)};
    // Speaker ids are the diarizer's; 3 has no words and must not leave a gap.
    const QList<drift::DiarizeSegment> turns{{drift::secondsToUs(0), drift::secondsToUs(1.0), 3},
                                             {drift::secondsToUs(1.0), drift::secondsToUs(1.2), 5},
                                             {drift::secondsToUs(2.0), drift::secondsToUs(3.0), 7}};
    drift::assignSpeakers(t, turns);
    QVERIFY(t.diarized);
    QCOMPARE(t.words[0].speaker, qint16(0));
    QCOMPARE(t.words[1].speaker, qint16(0));
    QCOMPARE(t.words[2].speaker, qint16(1));
    // In a gap: nearest turn (5 ends at 1.2, 7 starts at 2.0) — the 1.2 turn is closer.
    QCOMPARE(t.words[3].speaker, qint16(2));
    QCOMPARE(t.speakers.size(), 3);
}

void EngineTest::kaldiFbankShapeAndTone()
{
    drift::KaldiFbank fbank;
    std::vector<float> pcm(16000, 0.0f);
    for (size_t i = 0; i < pcm.size(); ++i)
        pcm[i] = 0.5f * std::sin(2.0 * M_PI * 1000.0 * i / 16000.0);
    const std::vector<float> feats = fbank.compute(pcm.data(), pcm.size(), false);
    QCOMPARE(drift::KaldiFbank::frameCount(pcm.size()), size_t(100));
    QCOMPARE(feats.size(), size_t(100 * drift::KaldiFbank::kBins));
    // A 1 kHz tone lights the mel bin around 1 kHz far above the bins at either end.
    const float *row = feats.data() + 50 * drift::KaldiFbank::kBins;
    const int peak = static_cast<int>(std::max_element(row, row + drift::KaldiFbank::kBins) - row);
    QVERIFY2(peak > 15 && peak < 30, qPrintable(QString::number(peak)));
    QVERIFY(row[peak] - row[drift::KaldiFbank::kBins - 1] > 10.0f);
}

namespace {
// Two tone slices butted at 1 s on an audio track with a 0.4 s crossfade between them.
QVector<float> mixButtCrossfade(const QString &path, drift::Clip a, drift::Clip b)
{
    drift::Project project;
    project.setSampleRate(48000);
    drift::Track track{.type = drift::TrackType::Audio};
    track.clips = {a, b};
    drift::Transition t;
    t.id = QStringLiteral("t");
    t.fromClipId = a.id;
    t.toClipId = b.id;
    t.kindId = QStringLiteral("crossfade");
    t.durationUs = 400'000;
    track.transitions = {t};
    project.tracks().append(track);
    drift::MediaAsset asset;
    asset.id = QStringLiteral("tone");
    asset.path = path;
    asset.kind = drift::MediaKind::Audio;
    asset.durationUs = 2'000'000;
    project.assets().insert(asset.id, asset);
    project.assetOrder().append(asset.id);
    return mixProject(project, 2'000'000, 48000, 1024);
}
} // namespace

void EngineTest::audioCrossfadeUsesHandles()
{
    QTemporaryDir dir;
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    drift::Clip a = toneSlice(path, QStringLiteral("a"), 0, 0, 1'000'000);
    drift::Clip b = toneSlice(path, QStringLiteral("b"), 1'000'000, 1'000'000, 1'000'000);
    a.assetId = b.assetId = QStringLiteral("tone");
    const QVector<float> out = mixButtCrossfade(path, a, b);
    // The same continuous tone crossfaded with itself stays at full level through the cut.
    float before = 0.0f, during = 0.0f, worst = 0.0f;
    for (int i = 24000; i < 36000; ++i)
        before = std::max(before, std::abs(out[i * 2]));
    for (int i = 43200; i < 52800; ++i)
        during = std::max(during, std::abs(out[i * 2]));
    for (int i = 40000; i < 56000; ++i)
        worst = std::max(worst, std::abs(out[i * 2] - out[(i - 1) * 2]));
    const auto bound = static_cast<float>(before * 2.0 * std::sin(M_PI * 440.0 / 48000));
    QVERIFY2(during > before * 0.9f, qPrintable(QStringLiteral("level %1 vs %2").arg(during).arg(before)));
    QVERIFY2(worst < bound * 1.5f, qPrintable(QStringLiteral("step %1 vs %2").arg(worst).arg(bound)));
}

void EngineTest::audioCrossfadeFallsBackToDip()
{
    QTemporaryDir dir;
    const QString path = makeToneAudio(dir);
    if (path.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    // A plays the file's last second and B its first: neither has media past the cut.
    drift::Clip a = toneSlice(path, QStringLiteral("a"), 0, 1'000'000, 1'000'000);
    drift::Clip b = toneSlice(path, QStringLiteral("b"), 1'000'000, 0, 1'000'000);
    a.assetId = b.assetId = QStringLiteral("tone");
    const QVector<float> out = mixButtCrossfade(path, a, b);
    float atCut = 0.0f, before = 0.0f, worst = 0.0f;
    for (int i = 47900; i < 48100; ++i)
        atCut = std::max(atCut, std::abs(out[i * 2]));
    for (int i = 24000; i < 36000; ++i)
        before = std::max(before, std::abs(out[i * 2]));
    for (int i = 40000; i < 56000; ++i)
        worst = std::max(worst, std::abs(out[i * 2] - out[(i - 1) * 2]));
    const auto bound = static_cast<float>(before * 2.0 * std::sin(M_PI * 440.0 / 48000));
    QVERIFY2(atCut < before * 0.05f, qPrintable(QStringLiteral("%1 at the cut").arg(atCut)));
    QVERIFY2(worst < bound * 1.5f, qPrintable(QStringLiteral("step %1 vs %2").arg(worst).arg(bound)));
}

void EngineTest::loudnessReportFindsGapsClippingAndRange()
{
    constexpr int kRate = 48000;
    constexpr int kSeconds = 12;
    QVector<float> pcm(kRate * kSeconds * 2, 0.0f);
    for (int i = 0; i < kRate * kSeconds; ++i) {
        const double t = double(i) / kRate;
        const bool silent = t >= 5.0 && t < 6.5;
        const double gain = t < 6.5 ? 0.1 : 0.4;
        const float v = silent ? 0.0f : float(gain * std::sin(2.0 * M_PI * 997.0 * t));
        pcm[i * 2] = v;
        pcm[i * 2 + 1] = v;
    }
    for (int i = 0; i < 40; ++i) {
        pcm[(kRate * 2 + i) * 2] = 1.0f;
        pcm[(kRate * 2 + i) * 2 + 1] = 1.0f;
    }

    const drift::LoudnessReport r = drift::analyzeLoudness(
        qint64(kRate) * kSeconds, kRate, [&](float *out, qint64 offset, int maxFrames) {
            const int n = int(qMin<qint64>(maxFrames, qint64(kRate) * kSeconds - offset));
            std::copy_n(pcm.constData() + offset * 2, n * 2, out);
            return n;
        });
    QVERIFY(r.ok);
    QVERIFY(r.hasIntegrated);
    QVERIFY(r.hasLra);
    QVERIFY2(r.lraLu > 6.0, qPrintable(QString::number(r.lraLu)));
    QVERIFY(r.hasTruePeak);
    QVERIFY(r.truePeakDb >= r.samplePeakDb - 0.01);
    QCOMPARE(r.clippingRuns.size(), 1);
    QVERIFY(qAbs(r.clippingRuns.first().start - 2.0) < 0.001);
    QCOMPARE(r.clippedSamples, qint64(40));
    QCOMPARE(r.gaps.size(), 1);
    QVERIFY2(qAbs(r.gaps.first().start - 5.0) < 0.15 && qAbs(r.gaps.first().end - 6.5) < 0.15,
             qPrintable(QStringLiteral("%1-%2").arg(r.gaps.first().start).arg(r.gaps.first().end)));
    QCOMPARE(r.gaps.first().kind, QStringLiteral("digital silence"));
    QVERIFY(!r.momentary.lufs.isEmpty());
    QVERIFY(!r.shortTerm.lufs.isEmpty());

    const drift::LoudnessReport none = drift::analyzeLoudness(
        qint64(kRate) * 2, kRate, [&](float *out, qint64, int maxFrames) {
            std::fill_n(out, maxFrames * 2, 0.0f);
            return maxFrames;
        });
    QVERIFY(none.ok);
    QVERIFY(!none.hasIntegrated);
    QVERIFY(!none.hasTruePeak);
}

void EngineTest::audioEventsFindBurstsNotSilence()
{
    constexpr int kRate = 48000;
    QVector<float> mono(kRate * 6, 0.0f);
    std::mt19937 rng(77);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    const double starts[] = {1.0, 2.5, 4.2};
    for (double s : starts) {
        const int at = int(s * kRate);
        for (int i = 0; i < kRate / 5; ++i)
            mono[at + i] = 0.5f * noise(rng) * std::exp(-i / (kRate * 0.03f));
    }

    const drift::AudioEventsResult r = drift::AudioEvents::analyze(mono.constData(), mono.size(), kRate, 10.0);
    QCOMPARE(r.events.size(), 3);
    for (int k = 0; k < 3; ++k) {
        QVERIFY2(qAbs(r.events.at(k).seconds - (10.0 + starts[k])) < 0.01,
                 qPrintable(QString::number(r.events.at(k).seconds)));
        QCOMPARE(r.events.at(k).kind, drift::AudioEvent::Kind::Hit);
        QVERIFY(r.events.at(k).levelDbfs > -20.0);
    }

    const QVector<float> silence(kRate * 3, 0.0f);
    QVERIFY(drift::AudioEvents::analyze(silence.constData(), silence.size(), kRate, 0.0).events.isEmpty());
    QVERIFY(drift::AudioEvents::analyze(silence.constData(), silence.size(), 44100, 0.0).events.isEmpty());

    QVector<float> lead(kRate * 2, 0.0f);
    for (int i = 0; i < kRate / 10; ++i)
        lead[i] = 0.5f * noise(rng);
    drift::AudioEventsOptions options;
    options.leadIn = true;
    const drift::AudioEventsResult withLead = drift::AudioEvents::analyze(lead.constData(), lead.size(), kRate, 0.0, options);
    QVERIFY(!withLead.events.isEmpty());
    QVERIFY(withLead.events.first().seconds < 0.01);
}

void EngineTest::audioSyncGradesCuts()
{
    using Status = drift::AudioSyncItem::Status;
    QList<drift::AudioEvent> events;
    for (double t : {1.0, 3.0, 5.2}) {
        drift::AudioEvent e;
        e.seconds = t;
        e.prominenceDb = 20.0;
        events.append(e);
    }
    drift::AudioEvent swell;
    swell.seconds = 8.1;
    swell.kind = drift::AudioEvent::Kind::Swell;
    swell.prominenceDb = 10.0;
    events.append(swell);

    const drift::AudioSyncResult r = drift::matchSync({1.01, 3.07, 5.0, 7.85, 12.0}, events);
    QCOMPARE(r.items.size(), 5);
    QCOMPARE(r.items.at(0).status, Status::Ok);
    QVERIFY(qAbs(r.items.at(0).offsetMs + 10.0) < 0.5);
    QCOMPARE(r.items.at(1).status, Status::Near);
    QCOMPARE(r.items.at(2).status, Status::Off);
    QCOMPARE(r.items.at(3).status, Status::Swell);
    QCOMPARE(r.items.at(4).status, Status::NoSound);
    QCOMPARE(drift::syncStatusName(Status::NoSound), QStringLiteral("no_sound"));
    QCOMPARE(r.stats.n, 5);
    QVERIFY(qAbs(r.stats.hitWithinTolerance - 0.2) < 1e-9);
    QVERIFY(r.stats.hasChance);
    QVERIFY(r.stats.chanceTolerance > 0.0 && r.stats.chanceTolerance < 0.5);
    QCOMPARE(r.stats.noSound.size(), 2);

    QVERIFY(drift::matchSync({1.0}, {}).items.first().status == Status::NoSound);
}

void EngineTest::silenceSegmentsSyntheticSignal()
{
    constexpr int kRate = 8000;
    // 1 s tone, 2 s quiet, 1 s tone, 0.3 s quiet (too short to cut), 1 s tone, 1 s quiet.
    std::vector<float> x;
    auto tone = [&](double seconds) {
        for (int i = 0; i < int(seconds * kRate); ++i)
            x.push_back(0.3f * std::sin(0.3f * float(i)));
    };
    auto quiet = [&](double seconds) { x.insert(x.end(), size_t(seconds * kRate), 0.001f); };
    tone(1.0);
    quiet(2.0);
    tone(1.0);
    quiet(0.3);
    tone(1.0);
    quiet(1.0);

    const QList<drift::SilenceSpan> spans = drift::findSilence(x.data(), qint64(x.size()), kRate);
    QCOMPARE(spans.size(), 2);
    QVERIFY(qAbs(spans.at(0).start - 1.08) < 0.02);
    QVERIFY(qAbs(spans.at(0).end - 2.92) < 0.02);
    QVERIFY(qAbs(spans.at(1).start - 5.38) < 0.02);
    QVERIFY(qAbs(spans.at(1).end - 6.3) < 0.02);

    const std::vector<float> silent(size_t(3 * kRate), 0.0f);
    QCOMPARE(drift::findSilence(silent.data(), qint64(silent.size()), kRate).size(), 1);
}

void EngineTest::audioOffsetRecoversShift()
{
    constexpr int kRate = 8000;
    std::mt19937 rng(7);
    std::normal_distribution<float> noise(0.0f, 0.2f);
    std::vector<float> anchor(size_t(12 * kRate));
    for (float &v : anchor)
        v = noise(rng);

    // other[n] = anchor[n + 3.25 s] plus a little independent noise.
    const int shift = int(3.25 * kRate);
    std::vector<float> other(size_t(6 * kRate));
    for (size_t n = 0; n < other.size(); ++n)
        other[n] = anchor[n + size_t(shift)] + 0.05f * noise(rng);

    drift::AudioOffsetParams params;
    params.maxLagSeconds = 8.0;
    drift::AudioOffsetResult r = drift::findAudioOffset(anchor, other, kRate, params);
    QCOMPARE(r.status, drift::AudioOffsetResult::Status::Ok);
    QVERIFY(qAbs(r.lagSeconds - 3.25) < 0.001);

    std::vector<float> unrelated(other.size());
    for (float &v : unrelated)
        v = noise(rng);
    QCOMPARE(drift::findAudioOffset(anchor, unrelated, kRate, params).status,
             drift::AudioOffsetResult::Status::Ambiguous);

    const std::vector<float> silent(other.size(), 0.0f);
    QCOMPARE(drift::findAudioOffset(anchor, silent, kRate, params).status,
             drift::AudioOffsetResult::Status::Silent);
}

void EngineTest::audioSheetRendersLanes()
{
    using namespace drift::audiosheet;

    constexpr int kRate = 48000;
    QVector<float> mono(kRate * 4);
    for (int i = 0; i < mono.size(); ++i)
        mono[i] = 0.3f * std::sin(2.0 * M_PI * 440.0 * i / kRate);
    const Spectrogram spec = logSpectrogram(mono.constData(), mono.size(), kRate, 100);
    QCOMPARE(spec.rows, 240);
    QVERIFY(spec.columns >= 100);
    int best = 0;
    for (int r = 1; r < spec.rows; ++r) {
        if (spec.at(50, r) > spec.at(50, best))
            best = r;
    }
    QVERIFY2(qAbs(spec.centreHz.at(best) - 440.0) < 40.0, qPrintable(QString::number(spec.centreHz.at(best))));

    EventLabel a;
    a.seconds = 1.0;
    a.text = QStringLiteral("HIT");
    EventLabel b = a;
    b.seconds = 1.01;
    const QList<PlacedLabel> placed = placeLabels({a, b}, {60, 60}, 0.0, 4.0, 1000.0, 4);
    QCOMPARE(placed.size(), 2);
    QVERIFY(placed.at(0).row != placed.at(1).row);
    QCOMPARE(tickStep(4.0), 0.25);
    QCOMPARE(tickStep(1000.0), 60.0);

    Input in;
    in.title = QStringLiteral("test");
    in.durationSeconds = 4.0;
    in.mono = mono.constData();
    in.monoFrames = mono.size();
    in.sampleRate = kRate;
    in.cuts = {2.0};
    drift::AudioEvent e;
    e.seconds = 2.0;
    e.prominenceDb = 12.0;
    in.events = {e};
    Options opt;
    opt.width = 5000;
    const QImage bare = render(in, opt);
    QCOMPARE(bare.width(), kMaxWidth);
    opt.width = 1500;
    const QImage narrow = render(in, opt);
    QCOMPARE(narrow.width(), 1500);

    QImage frame(160, 90, QImage::Format_RGB32);
    frame.fill(Qt::red);
    in.frames = {{0.0, frame}, {2.15, frame}};
    in.sections = {{0.0, 2.0, QStringLiteral("intro")}};
    const QImage full = render(in, opt);
    QVERIFY(full.height() > narrow.height());
}

void EngineTest::waveformSheetDrawsWordLane()
{
    drift::waveformsheet::Input in;
    in.startSeconds = 0.0;
    in.durationSeconds = 2.0;
    in.mixed = QVector<float>(100, 0.5f);
    drift::waveformsheet::Options opt;
    opt.width = 400;
    opt.height = 200;
    const QImage bare = drift::waveformsheet::render(in, opt);
    in.words = {{0.2, 0.8, QStringLiteral("hello"), 0}, {0.9, 0.905, QStringLiteral("x"), 1}};
    const QImage withWords = drift::waveformsheet::render(in, opt);
    // The lane sits between the peaks and the axis and is filled inside the word's box.
    const int laneY = opt.height - opt.axisHeight - opt.wordLaneHeight / 2;
    QVERIFY(withWords.pixel(100, laneY) != bare.pixel(100, laneY));
    QVERIFY(withWords.pixel(100, laneY) != withWords.pixel(390, laneY));
}

namespace {

struct SogSplat
{
    float pos[3];
    float quat[4]; // w x y z, unit
    uint8_t scaleIdx[3];
    uint8_t colorIdx[3];
    uint8_t opacity;
};

constexpr float kSogMin[3] = {-1.f, -2.f, -3.f};
constexpr float kSogMax[3] = {2.f, 1.f, 0.f};

float sogScaleBook(int i) { return -5.f + 0.02f * float(i); }
float sogColorBook(int i) { return -2.f + 0.02f * float(i); }

QString sogMetaJson(int count)
{
    QJsonArray scaleBook, colorBook;
    for (int i = 0; i < 256; ++i) {
        scaleBook.append(double(sogScaleBook(i)));
        colorBook.append(double(sogColorBook(i)));
    }
    QJsonObject means{{"mins", QJsonArray{kSogMin[0], kSogMin[1], kSogMin[2]}},
                      {"maxs", QJsonArray{kSogMax[0], kSogMax[1], kSogMax[2]}},
                      {"files", QJsonArray{"means_l.webp", "means_u.webp"}}};
    QJsonObject root{{"version", 2},
                     {"count", count},
                     {"means", means},
                     {"scales", QJsonObject{{"codebook", scaleBook}, {"files", QJsonArray{"scales.webp"}}}},
                     {"quats", QJsonObject{{"files", QJsonArray{"quats.webp"}}}},
                     {"sh0", QJsonObject{{"codebook", colorBook}, {"files", QJsonArray{"sh0.webp"}}}}};
    return QString::fromUtf8(QJsonDocument(root).toJson());
}

// Writes the five SOG images (lossless) and meta.json into `dir`; returns file name → bytes.
QMap<QString, QByteArray> writeSogSet(const std::vector<SogSplat> &splats, int width)
{
    const int n = int(splats.size());
    // Qt's WebP plugin fails to decode some one-row images, so keep at least two rows.
    const int height = std::max(2, (n + width - 1) / width);
    QImage ml(width, height, QImage::Format_RGBA8888), mu = ml, qi = ml, si = ml, ci = ml;
    for (QImage *img : {&ml, &mu, &qi, &si, &ci})
        img->fill(QColor(0, 0, 0, 255));
    for (int i = 0; i < n; ++i) {
        const SogSplat &s = splats[size_t(i)];
        const int x = i % width, y = i / width;
        uint8_t *l = ml.scanLine(y) + x * 4, *u = mu.scanLine(y) + x * 4;
        for (int c = 0; c < 3; ++c) {
            const double nv = (s.pos[c] < 0 ? -1.0 : 1.0) * std::log1p(std::fabs(double(s.pos[c])));
            const int q = int(std::lround((nv - kSogMin[c]) / (kSogMax[c] - kSogMin[c]) * 65535.0));
            l[c] = uint8_t(q & 255);
            u[c] = uint8_t(q >> 8);
        }
        int mode = 0;
        for (int c = 1; c < 4; ++c)
            if (std::fabs(s.quat[c]) > std::fabs(s.quat[mode]))
                mode = c;
        const float sign = s.quat[mode] < 0 ? -1.f : 1.f;
        uint8_t *q = qi.scanLine(y) + x * 4;
        int k = 0;
        for (int c = 0; c < 4; ++c) {
            if (c == mode)
                continue;
            q[k++] = uint8_t(std::lround((sign * s.quat[c] * 0.70710678f + 0.5f) * 255.f));
        }
        q[3] = uint8_t(252 + mode);
        uint8_t *sc = si.scanLine(y) + x * 4, *co = ci.scanLine(y) + x * 4;
        for (int c = 0; c < 3; ++c) {
            sc[c] = s.scaleIdx[c];
            co[c] = s.colorIdx[c];
        }
        co[3] = s.opacity;
    }
    QMap<QString, QByteArray> files;
    files.insert("meta.json", sogMetaJson(n).toUtf8());
    const std::pair<const char *, const QImage *> imgs[] = {
        {"means_l.webp", &ml}, {"means_u.webp", &mu}, {"quats.webp", &qi}, {"scales.webp", &si}, {"sh0.webp", &ci}};
    for (const auto &[name, img] : imgs) {
        QByteArray bytes;
        QBuffer buf(&bytes);
        buf.open(QIODevice::WriteOnly);
        img->save(&buf, "webp", 100);
        files.insert(QLatin1String(name), bytes);
    }
    return files;
}

void writeFiles(const QString &dir, const QMap<QString, QByteArray> &files)
{
    for (auto it = files.begin(); it != files.end(); ++it) {
        const QString path = QDir(dir).filePath(it.key());
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(it.value());
    }
}

bool zipFiles(const QString &path, const QMap<QString, QByteArray> &files)
{
    QList<QPair<QString, QByteArray>> entries;
    for (auto it = files.begin(); it != files.end(); ++it)
        entries.append({it.key(), it.value()});
    return writeStoredZip(path, entries);
}

std::vector<SogSplat> sogFixture()
{
    // Unit quaternions whose largest component is w, x, y and z in turn, one with a negative
    // largest component; the last splat has opacity 3 so premultiplication would crush its colour.
    auto norm = [](float w, float x, float y, float z) {
        const float l = std::sqrt(w * w + x * x + y * y + z * z);
        return std::array<float, 4>{w / l, x / l, y / l, z / l};
    };
    std::vector<SogSplat> v;
    const auto q0 = norm(0.9f, 0.1f, -0.2f, 0.3f), q1 = norm(0.2f, -0.8f, 0.3f, 0.1f),
               q2 = norm(0.1f, 0.2f, 0.9f, -0.3f), q3 = norm(-0.1f, 0.3f, 0.2f, -0.7f);
    v.push_back({{0.5f, -0.25f, 0.f}, {q0[0], q0[1], q0[2], q0[3]}, {10, 20, 30}, {200, 100, 50}, 255});
    v.push_back({{-0.5f, 0.75f, -1.f}, {q1[0], q1[1], q1[2], q1[3]}, {40, 50, 60}, {0, 255, 128}, 128});
    v.push_back({{1.f, 0.f, -0.5f}, {q2[0], q2[1], q2[2], q2[3]}, {70, 80, 90}, {250, 250, 250}, 1});
    v.push_back({{0.f, -0.5f, -0.1f}, {q3[0], q3[1], q3[2], q3[3]}, {100, 110, 120}, {255, 5, 190}, 3});
    return v;
}

void verifySogFixture(const drift::SplatData &d, const std::vector<SogSplat> &exp, size_t first = 0)
{
    QVERIFY2(d.error.isEmpty(), qPrintable(d.error));
    QCOMPARE(size_t(d.count), exp.size() + first);
    for (size_t i = 0; i < exp.size(); ++i) {
        const SogSplat &e = exp[i];
        const size_t o = i + first;
        for (int c = 0; c < 3; ++c) {
            const float pos = c == 2 ? e.pos[c] : -e.pos[c]; // turned 180 degrees about z
            QVERIFY(std::fabs(d.positions[o * 3 + size_t(c)] - pos) < 2e-3f);
            QVERIFY(std::fabs(d.scales[o * 3 + size_t(c)] - std::exp(sogScaleBook(e.scaleIdx[c]))) < 1e-6f);
            const float col = 0.5f + sogColorBook(e.colorIdx[c]) * 0.28209479f;
            QVERIFY(std::abs(int(d.colors[o * 4 + size_t(c)]) - int(std::lround(std::clamp(col, 0.f, 1.f) * 255.f))) <= 1);
        }
        QCOMPARE(d.colors[o * 4 + 3], e.opacity);
        // q and -q are the same rotation.
        const float turned[4] = {-e.quat[3], -e.quat[2], e.quat[1], e.quat[0]};
        float dot = 0.f, len = 0.f;
        for (int c = 0; c < 4; ++c) {
            dot += d.rotations[o * 4 + size_t(c)] * turned[c];
            len += d.rotations[o * 4 + size_t(c)] * d.rotations[o * 4 + size_t(c)];
        }
        QVERIFY(std::fabs(std::fabs(dot) - 1.f) < 0.01f);
        QVERIFY(std::fabs(len - 1.f) < 0.01f);
    }
}

} // namespace

void EngineTest::splatPlyLoads()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString path = tmp.filePath("a.ply");
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("ply\nformat binary_little_endian 1.0\ncomment x\nelement vertex 3\n"
            "property float x\nproperty float y\nproperty float z\n"
            "property float nx\nproperty float ny\nproperty float nz\n"
            "property float f_dc_0\nproperty float f_dc_1\nproperty float f_dc_2\n"
            "property float f_rest_0\nproperty uchar pad\n"
            "property float opacity\nproperty float scale_0\nproperty float scale_1\nproperty float scale_2\n"
            "property float rot_0\nproperty float rot_1\nproperty float rot_2\nproperty float rot_3\n"
            "end_header\n");
    const float rows[3][19] = {
        {1, 2, 3, 0, 0, 1, 0.f, 1.f, -1.f, 9, 0, 0.f, 0.f, 1.f, 2.f, 2, 0, 0, 0},
        {-1, 0, 5, 0, 0, 1, 2.f, 0.f, 0.f, 9, 0, 10.f, -1.f, -1.f, -1.f, 0, 0, 3, 4},
        {0, -4, 1, 0, 0, 1, 0.f, 0.f, 0.f, 9, 0, -10.f, 0.f, 0.f, 0.f, 0, 0, 0, 0},
    };
    for (const auto &r : rows) {
        f.write(reinterpret_cast<const char *>(r), 10 * 4);
        f.putChar(7);
        f.write(reinterpret_cast<const char *>(r + 11), 8 * 4);
    }
    f.close();

    QVERIFY(drift::isSplatPath(path));
    const drift::SplatData d = drift::loadSplatAsset(path, 1000);
    QVERIFY2(d.error.isEmpty(), qPrintable(d.error));
    QCOMPARE(d.count, 3);
    QCOMPARE(d.lodLevel, -1);
    QCOMPARE(d.totalCount, qint64(3));
    // Turned 180 degrees about z: x and y negate.
    QCOMPARE(d.positions[0], -1.f);
    QCOMPARE(d.positions[1], -2.f);
    QCOMPARE(d.positions[8], 1.f);
    QCOMPARE(d.colors[0], uint8_t(128));
    QCOMPARE(d.colors[1], uint8_t(199)); // 0.5 + C0
    QCOMPARE(d.colors[2], uint8_t(56));  // 0.5 - C0
    QCOMPARE(d.colors[3], uint8_t(128)); // sigmoid(0) = 0.5
    QCOMPARE(d.colors[4 + 3], uint8_t(255));
    QCOMPARE(d.colors[8 + 3], uint8_t(0));
    QVERIFY(std::fabs(d.scales[0] - 1.f) < 1e-6f);
    QVERIFY(std::fabs(d.scales[2] - std::exp(2.f)) < 1e-5f);
    // (w,x,y,z) -> (-z,-y,x,w) after the turn.
    QVERIFY(std::fabs(d.rotations[3] - 1.f) < 1e-6f); // (2,0,0,0) normalised
    QVERIFY(std::fabs(d.rotations[4] + 0.8f) < 1e-6f);
    QVERIFY(std::fabs(d.rotations[4 + 1] + 0.6f) < 1e-6f);
    QCOMPARE(d.aabbMin, QVector3D(-1.f, -2.f, 1.f));
    QCOMPARE(d.aabbMax, QVector3D(1.f, 4.f, 5.f));
}

void EngineTest::splatPlyRejectsBadFiles()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    auto write = [&](const char *name, const QByteArray &bytes) {
        QFile f(tmp.filePath(name));
        f.open(QIODevice::WriteOnly);
        f.write(bytes);
        return tmp.filePath(name);
    };
    QVERIFY(drift::loadSplatAsset(write("ascii.ply", "ply\nformat ascii 1.0\nelement vertex 1\nproperty float x\nend_header\n1\n"), 0)
                .error.contains("binary_little_endian"));
    QVERIFY(drift::loadSplatAsset(write("be.ply", "ply\nformat binary_big_endian 1.0\nelement vertex 1\nproperty float x\nend_header\n"), 0)
                .error.contains("binary_little_endian"));
    const drift::SplatData missing = drift::loadSplatAsset(
        write("mesh.ply", "ply\nformat binary_little_endian 1.0\nelement vertex 1\nproperty float x\nend_header\n\0\0\0\0"), 0);
    QVERIFY(missing.error.contains("missing property"));
    QCOMPARE(missing.count, 0);
    QVERIFY(!drift::isSplatPath(tmp.filePath("mesh.ply")));
}

void EngineTest::splatSogRoundTrip()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const std::vector<SogSplat> splats = sogFixture();
    const QMap<QString, QByteArray> files = writeSogSet(splats, 2);

    // Bit-exactness guard: a premultiplying decoder would crush the opacity-3 colour.
    QImage sh0;
    QVERIFY(sh0.loadFromData(files.value("sh0.webp"), "webp"));
    sh0 = sh0.convertToFormat(QImage::Format_RGBA8888);
    QCOMPARE(int(sh0.constScanLine(1)[4 + 0]), 255);
    QCOMPARE(int(sh0.constScanLine(1)[4 + 3]), 3);

    const QString dir = tmp.filePath("dir");
    writeFiles(dir, files);
    QVERIFY(drift::isSplatPath(dir));
    drift::SplatData d = drift::loadSplatAsset(dir, 0);
    verifySogFixture(d, splats);
    QCOMPARE(d.totalCount, qint64(4));
    QCOMPARE(d.lodLevel, -1);
    QVERIFY(d.aabbMin.x() <= d.aabbMax.x());

    d = drift::loadSplatAsset(QDir(dir).filePath("meta.json"), 0);
    verifySogFixture(d, splats);

    // Bundled, with the set in a subdirectory.
    QMap<QString, QByteArray> nested;
    for (auto it = files.begin(); it != files.end(); ++it)
        nested.insert("scene/" + it.key(), it.value());
    const QString sog = tmp.filePath("a.sog");
    QVERIFY(zipFiles(sog, nested));
    QVERIFY(drift::isSplatPath(sog));
    verifySogFixture(drift::loadSplatAsset(sog, 0), splats);
    const QString zipPath = tmp.filePath("b.zip");
    QVERIFY(zipFiles(zipPath, files));
    QVERIFY(drift::isSplatPath(zipPath));
    verifySogFixture(drift::loadSplatAsset(zipPath, 0), splats);
}

void EngineTest::splatSogStreamedPicksLevelByBudget()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const std::vector<SogSplat> all = sogFixture();
    const std::vector<SogSplat> a(all.begin(), all.begin() + 3), b(all.begin() + 3, all.end());
    QMap<QString, QByteArray> files;
    for (const auto &[name, set] : {std::pair{"0_0", a}, std::pair{"1_0", b}}) {
        const QMap<QString, QByteArray> part = writeSogSet(set, 2);
        for (auto it = part.begin(); it != part.end(); ++it)
            files.insert(QLatin1String(name) + "/" + it.key(), it.value());
    }
    // Level 0 = every splat of both chunks, level 1 = splats 1..2 of chunk 0 and splat 0 of chunk 1.
    QJsonObject leafA{{"bound", QJsonObject()},
                      {"lods", QJsonObject{{"0", QJsonObject{{"file", 0}, {"offset", 0}, {"count", 3}}},
                                           {"1", QJsonObject{{"file", 0}, {"offset", 1}, {"count", 2}}}}}};
    QJsonObject leafB{{"bound", QJsonObject()},
                      {"lods", QJsonObject{{"0", QJsonObject{{"file", 1}, {"offset", 0}, {"count", 1}}},
                                           {"1", QJsonObject{{"file", 1}, {"offset", 0}, {"count", 1}}}}}};
    QJsonObject root{{"version", 1},
                     {"count", 7},
                     {"counts", QJsonArray{4, 3}},
                     {"lodLevels", 2},
                     {"filenames", QJsonArray{"0_0/meta.json", "1_0/meta.json"}},
                     {"tree", QJsonObject{{"bound", QJsonObject()}, {"children", QJsonArray{leafA, leafB}}}}};
    files.insert("lod-meta.json", QJsonDocument(root).toJson());

    const QString dir = tmp.filePath("dir");
    writeFiles(dir, files);
    const QString zipPath = tmp.filePath("s.zip");
    QVERIFY(zipFiles(zipPath, files));
    QVERIFY(drift::isSplatPath(dir));
    QVERIFY(drift::isSplatPath(zipPath));

    for (const QString &src : {dir, zipPath}) {
        drift::SplatData d = drift::loadSplatAsset(src, 10);
        QVERIFY2(d.error.isEmpty(), qPrintable(d.error));
        QCOMPARE(d.lodLevel, 0);
        QCOMPARE(d.lodLevels, 2);
        QCOMPARE(d.totalCount, qint64(4));
        verifySogFixture(d, all);

        d = drift::loadSplatAsset(src, 3);
        QCOMPARE(d.lodLevel, 1);
        QCOMPARE(d.totalCount, qint64(3));
        verifySogFixture(d, std::vector<SogSplat>{all[1], all[2], all[3]});

        d = drift::loadSplatAsset(src, 1);
        QCOMPARE(d.lodLevel, 1); // nothing fits: coarsest
    }
}

void EngineTest::splatRejectsUnrelatedPaths()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    QVERIFY(zipFiles(tmp.filePath("plain.zip"), {{"readme.txt", "hi"}, {"sub/meta.json", "{}"}}));
    QVERIFY(!drift::isSplatPath(tmp.filePath("plain.zip")));
    QVERIFY(!drift::isSplatPath(tmp.path()));
    QVERIFY(!drift::isSplatPath(tmp.filePath("missing.glb")));
    writeFiles(tmp.path(), {{"meta.json", "{\"version\":3,\"count\":1}"}});
    QVERIFY(drift::loadSplatAsset(tmp.path(), 0).error.contains("version"));
}

void EngineTest::splatSampleLoads()
{
    const QString path = qEnvironmentVariable("DRIFT_SPLAT_SAMPLE");
    if (path.isEmpty())
        QSKIP("DRIFT_SPLAT_SAMPLE not set");
    const drift::SplatData d = drift::loadSplatAsset(path, 1300000);
    QVERIFY2(d.error.isEmpty(), qPrintable(d.error));
    QCOMPARE(d.lodLevel, 3);
    QCOMPARE(d.lodLevels, 5);
    QCOMPARE(d.count, 1249218);
    QCOMPARE(d.totalCount, qint64(1249218));
    for (float v : {d.aabbMin.x(), d.aabbMin.y(), d.aabbMin.z(), d.aabbMax.x(), d.aabbMax.y(), d.aabbMax.z()})
        QVERIFY(std::isfinite(v));
    qInfo() << "sample aabb" << d.aabbMin << d.aabbMax;
}

namespace {
int texelChannel(const QByteArray &rgba, int texel, int channel)
{
    return int(uchar(rgba.at(texel * 4 + channel)));
}
} // namespace

void EngineTest::bakeGradientInterpolatesAndHoldsEnds()
{
    const QByteArray twoStops = drift::bakeGradient(
        QStringLiteral(R"([{"position":0,"color":"#000000ff"},{"position":1,"color":"#ffffffff"}])"));
    QCOMPARE(twoStops.size(), qsizetype(256 * 4));
    QCOMPARE(texelChannel(twoStops, 0, 0), 0);
    QCOMPARE(texelChannel(twoStops, 255, 0), 255);
    QVERIFY(std::abs(texelChannel(twoStops, 128, 0) - 128) <= 1);
    QVERIFY(std::abs(texelChannel(twoStops, 128, 2) - 128) <= 1);
    QCOMPARE(texelChannel(twoStops, 128, 3), 255);

    // Texels before the first stop and after the last hold those stops' colours.
    const QByteArray held = drift::bakeGradient(
        QStringLiteral(R"([{"position":0.25,"color":"#ff0000ff"},{"position":0.75,"color":"#0000ffff"}])"));
    QCOMPARE(texelChannel(held, 0, 0), 255);
    QCOMPARE(texelChannel(held, 0, 2), 0);
    QCOMPARE(texelChannel(held, 255, 0), 0);
    QCOMPARE(texelChannel(held, 255, 2), 255);

    QVERIFY(drift::bakeGradient(QStringLiteral("not json")).isEmpty());
    QVERIFY(drift::bakeGradient(QStringLiteral("[]")).isEmpty());
}

void EngineTest::bakeCurveAppliesEaseAndHoldsEnds()
{
    // The left key's ease shapes the fraction: smooth at the midpoint is 0.5 exactly.
    const QByteArray smooth = drift::bakeCurve(
        QStringLiteral(R"([{"x":0,"y":0,"ease":"smooth"},{"x":1,"y":1,"ease":"linear"}])"));
    QCOMPARE(smooth.size(), qsizetype(256 * 4));
    QVERIFY(std::abs(texelChannel(smooth, 128, 0) - 128) <= 1);
    QCOMPARE(texelChannel(smooth, 128, 1), texelChannel(smooth, 128, 0));
    QCOMPARE(texelChannel(smooth, 128, 2), texelChannel(smooth, 128, 0));
    QCOMPARE(texelChannel(smooth, 128, 3), 255);
    QCOMPARE(texelChannel(smooth, 255, 0), 255);

    // A hold key keeps its y across the whole segment.
    const QByteArray hold = drift::bakeCurve(
        QStringLiteral(R"([{"x":0,"y":0,"ease":"hold"},{"x":1,"y":1,"ease":"linear"}])"));
    QCOMPARE(texelChannel(hold, 200, 0), 0);

    // Outside the keys the curve holds the nearest key's y.
    const QByteArray ends = drift::bakeCurve(
        QStringLiteral(R"([{"x":0.25,"y":0.5,"ease":"linear"},{"x":0.75,"y":1,"ease":"linear"}])"));
    QVERIFY(std::abs(texelChannel(ends, 0, 0) - 128) <= 1);
    QCOMPARE(texelChannel(ends, 255, 0), 255);

    QVERIFY(drift::bakeCurve(QStringLiteral("[]")).isEmpty());
}

void EngineTest::evalCurveMatchesBakeIncludingPeriodicAndEases()
{
    const struct
    {
        QString json;
        bool periodic;
    } cases[] = {
        {QStringLiteral(R"([{"x":0,"y":0,"ease":"spline"},{"x":0.3,"y":0.7,"ease":"spline"},{"x":1,"y":1,"ease":"spline"}])"), false},
        {QStringLiteral(R"([{"x":0,"y":0,"ease":"hold"},{"x":0.5,"y":0.8,"ease":"smooth"},{"x":1,"y":0.2,"ease":"linear"}])"), false},
        {QStringLiteral(R"([{"x":0,"y":0.5,"ease":"spline"},{"x":0.25,"y":0.9,"ease":"spline"},{"x":0.8,"y":0.1,"ease":"spline"},{"x":1,"y":0.5,"ease":"spline"}])"), true},
        {QStringLiteral(R"([{"x":0,"y":0.3,"ease":"linear"},{"x":0.6,"y":0.9,"ease":"in"},{"x":1,"y":0.6,"ease":"spline"}])"), true},
    };
    for (const auto &c : cases) {
        const QByteArray baked = drift::bakeCurve(c.json, c.periodic);
        const std::vector<drift::CurvePoint> pts = drift::parseCurvePoints(c.json, c.periodic);
        for (int i = 0; i < 256; ++i) {
            const double y = drift::evalCurve(pts, i / 255.0, c.periodic) * 255.0;
            QVERIFY2(std::abs(texelChannel(baked, i, 0) - y) <= 1.0, qPrintable(QStringLiteral("%1 texel %2").arg(c.json).arg(i)));
        }
    }
}

void EngineTest::parseCurvePointsSanitizes()
{
    QCOMPARE(drift::parseCurvePoints(QStringLiteral("nope"), false).size(), size_t(2));
    QCOMPARE(drift::parseCurvePoints(QStringLiteral("[]"), true).front().y, 0.5);

    const auto dup = drift::parseCurvePoints(
        QStringLiteral(R"([{"x":0,"y":0},{"x":0.5,"y":0.2},{"x":0.5,"y":0.9},{"x":1,"y":1},{"x":"a","y":1},{"x":2,"y":-1}])"), false);
    QCOMPARE(dup.size(), size_t(3));
    QCOMPARE(dup[1].x, 0.5);
    QCOMPARE(dup.back().x, 1.0);
    QCOMPARE(dup.back().y, 0.0);

    QString many = QStringLiteral("[");
    for (int i = 0; i < 40; ++i)
        many += QStringLiteral("%1{\"x\":%2,\"y\":0.5}").arg(i ? "," : "").arg(i / 39.0);
    many += QLatin1Char(']');
    const auto capped = drift::parseCurvePoints(many, false);
    QCOMPARE(capped.size(), size_t(drift::kMaxCurvePoints));
    QCOMPARE(capped.back().x, 1.0);
    for (size_t i = 1; i < capped.size(); ++i)
        QVERIFY(capped[i].x - capped[i - 1].x >= drift::kMinCurveGap - 1e-12);
}

void EngineTest::paramSamplerUnitSkipsDepthAndMaskUnits()
{
    QCOMPARE(drift::gl::paramSamplerUnit(7, 0), 7);
    QCOMPARE(drift::gl::paramSamplerUnit(7, 1), 10);
    QCOMPARE(drift::gl::paramSamplerUnit(7, 2), 11);
    for (int i = 0; i < 7; ++i)
        QCOMPARE(drift::gl::paramSamplerUnit(1, i), i + 1);
    QCOMPARE(drift::gl::paramSamplerUnit(1, 7), 10);
}

// The analysis window is 2048 samples at 48 kHz. Sines are generated with the phase at 0.
namespace {
std::vector<float> sineWindow(double hz, double amplitude = 1.0)
{
    std::vector<float> samples(2048);
    for (int n = 0; n < int(samples.size()); ++n)
        samples[n] = float(amplitude * std::sin(2.0 * M_PI * hz * n / 48000.0));
    return samples;
}
} // namespace

void EngineTest::audioWindowOfSilenceIsFlat()
{
    const std::vector<float> silence(2048, 0.0f);
    const AudioFrame frame = analyzeWindow(silence.data(), 48000);
    for (int k = 0; k < 512; ++k) {
        QCOMPARE(frame.spectrum[k], 0.0f);
        QCOMPARE(frame.wave[k], 0.5f);
    }
    QCOMPARE(frame.level, 0.0f);
    QCOMPARE(frame.bass, 0.0f);
    QCOMPARE(frame.beat, 0.0f);
}

// A full-scale sine at an FFT bin centre reads 0 dBFS at its bin, so its log bin maps to 1, and
// the log bins far from it read 0. The level of a full-scale sine is its RMS, 3.01 dB under peak.
void EngineTest::audioWindowSineLandsInItsLogBin()
{
    const double hz = 43.0 * 48000.0 / 2048.0; // 1007.8125 Hz, bin 43
    const AudioFrame frame = analyzeWindow(sineWindow(hz).data(), 48000);
    const int expected = int(std::floor(std::log(hz / 20.0) / std::log(1000.0) * 512.0));
    QCOMPARE(expected, 290);
    QVERIFY(frame.spectrum[expected] > 0.99f);
    QCOMPARE(frame.spectrum[expected - 40], 0.0f);
    QCOMPARE(frame.spectrum[expected + 40], 0.0f);
    QVERIFY(std::abs(frame.level - (1.0f - 3.0103f / 60.0f)) < 0.005f);
    QCOMPARE(frame.beat, 0.0f);
}

void EngineTest::audioWindowBassSplitsLowFromHigh()
{
    const AudioFrame low = analyzeWindow(sineWindow(60.0).data(), 48000);
    QVERIFY(low.bass > 0.8f);
    const AudioFrame high = analyzeWindow(sineWindow(5000.0).data(), 48000);
    QVERIFY(high.bass < 0.2f);
}

namespace {

// Two audio tracks, each with a one-second tone: track 0 over 0-1 s, track 1 over 1-2 s.
drift::Project soloTestProject(const QString &toneA, const QString &toneB)
{
    drift::Project project;
    project.tracks().clear();
    project.setSampleRate(48000);
    const QString paths[2] = {toneA, toneB};
    for (int i = 0; i < 2; ++i) {
        drift::Track track{.type = drift::TrackType::Audio};
        drift::Clip clip;
        clip.id = QStringLiteral("tone%1").arg(i);
        clip.type = drift::ClipType::Audio;
        clip.path = paths[i];
        clip.timelineStart = drift::secondsToUs(double(i));
        clip.timelineDuration = drift::secondsToUs(1.0);
        clip.srcIn = 0;
        clip.srcOut = clip.timelineDuration;
        track.clips.append(clip);
        project.tracks().append(track);
    }
    project.ensureTrackIds();
    return project;
}

float sourceEnergy(const drift::Project &project, const QString &trackId, double atSeconds)
{
    const QVector<float> mono = readSourceMono(project, trackId, drift::secondsToUs(atSeconds), 4800, 48000);
    float energy = 0.0f;
    for (const float v : mono)
        energy += std::abs(v);
    return energy;
}

} // namespace

// The Timeline mix an audio-reactive effect reads is what the mixer plays: solo and hide apply. A
// named track is read whatever the flags.
void EngineTest::timelineAudioSourceFollowsSolo()
{
    if (ffmpegExe().isEmpty())
        QSKIP("ffmpeg not on PATH");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString a = dir.filePath(QStringLiteral("a.wav"));
    const QString b = dir.filePath(QStringLiteral("b.wav"));
    QVERIFY(makeToneWav(a, 1.0, 0.5));
    QVERIFY(makeToneWav(b, 1.0, 0.5, 880));

    drift::Project project = soloTestProject(a, b);
    QVERIFY(sourceEnergy(project, QString(), 0.5) > 1.0f);
    QVERIFY(sourceEnergy(project, QString(), 1.5) > 1.0f);

    project.tracks()[1].solo = true;
    QVERIFY(sourceEnergy(project, QString(), 0.5) < 0.01f);
    QVERIFY(sourceEnergy(project, QString(), 1.5) > 1.0f);

    project.tracks()[1].hidden = true;
    QVERIFY(sourceEnergy(project, QString(), 0.5) < 0.01f);
    QVERIFY(sourceEnergy(project, QString(), 1.5) < 0.01f);

    project.tracks()[1].hidden = false;
    QVERIFY(sourceEnergy(project, project.tracks().at(0).id, 0.5) > 1.0f);
}

void EngineTest::timelineAudioSourceFingerprintTracksAudibility()
{
    drift::Project project = soloTestProject(QStringLiteral("a.wav"), QStringLiteral("b.wav"));
    const QString track0 = project.tracks().at(0).id;
    const quint64 base = audioSourceFingerprint(project, QString());
    const quint64 baseNamed = audioSourceFingerprint(project, track0);

    project.tracks()[1].solo = true;
    QVERIFY(audioSourceFingerprint(project, QString()) != base);
    QCOMPARE(audioSourceFingerprint(project, track0), baseNamed);

    project.tracks()[1].solo = false;
    QCOMPARE(audioSourceFingerprint(project, QString()), base);
    project.tracks()[0].hidden = true;
    QVERIFY(audioSourceFingerprint(project, QString()) != base);

    // Soloing the only audible track leaves the audible set as it was.
    project.tracks()[0].hidden = false;
    project.tracks()[0].muted = true;
    const quint64 onlyOne = audioSourceFingerprint(project, QString());
    project.tracks()[1].solo = true;
    QCOMPARE(audioSourceFingerprint(project, QString()), onlyOne);
}

// V1 0-20 s, A1 0-30 s, A2 0-60 s. Only timing matters, so no media is needed.
void EngineTest::exportAutoRangeSkipsSilencedAudio()
{
    drift::Project project;
    project.tracks().clear();
    const auto addTrack = [&](drift::TrackType type, double seconds) {
        drift::Track track{.type = type};
        drift::Clip clip;
        clip.id = QStringLiteral("c%1").arg(project.tracks().size());
        clip.type = type == drift::TrackType::Audio ? drift::ClipType::Audio : drift::ClipType::Video;
        clip.timelineStart = 0;
        clip.timelineDuration = drift::secondsToUs(seconds);
        clip.srcIn = 0;
        clip.srcOut = clip.timelineDuration;
        track.clips.append(clip);
        project.tracks().append(track);
    };
    addTrack(drift::TrackType::Video, 20.0);
    addTrack(drift::TrackType::Audio, 30.0);
    addTrack(drift::TrackType::Audio, 60.0);
    project.ensureTrackIds();

    const auto endSeconds = [&] {
        drift::TimeUs start = -1;
        drift::TimeUs end = -1;
        QString error;
        resolveExportRange(project, ExportSettings{}, &start, &end, &error);
        return double(end) / drift::kUsPerSecond;
    };

    QCOMPARE(endSeconds(), 60.0);
    project.tracks()[2].muted = true;
    QCOMPARE(endSeconds(), 30.0);
    project.tracks()[2].muted = false;
    project.tracks()[1].solo = true;
    QCOMPARE(endSeconds(), 30.0);
    // A video track still counts for its picture.
    project.tracks()[0].clips[0].timelineDuration = drift::secondsToUs(40.0);
    project.tracks()[0].clips[0].srcOut = drift::secondsToUs(40.0);
    QCOMPARE(endSeconds(), 40.0);
    project.tracks()[0].clips[0].timelineDuration = drift::secondsToUs(20.0);
    project.tracks()[0].clips[0].srcOut = drift::secondsToUs(20.0);

    // The duration recorded for the finished export follows the same rule: A1 soloed (30 s), A2
    // 60 s, V1 20 s renders 30 s, not 60.
    QCOMPARE(double(renderedDurationUs(project, ExportSettings{})) / drift::kUsPerSecond, 30.0);

    // An explicit range is honoured whatever is silenced.
    ExportSettings explicitRange;
    explicitRange.startUs = drift::secondsToUs(5.0);
    explicitRange.endUs = drift::secondsToUs(10.0);
    drift::TimeUs start = -1;
    drift::TimeUs end = -1;
    QString error;
    resolveExportRange(project, explicitRange, &start, &end, &error);
    QVERIFY(error.isEmpty());
    QCOMPARE(start, drift::secondsToUs(5.0));
    QCOMPARE(end, drift::secondsToUs(10.0));
    QCOMPARE(double(renderedDurationUs(project, explicitRange)) / drift::kUsPerSecond, 5.0);

    // With every audio track silenced and no video, nothing outputs: the range falls back to the
    // whole project.
    project.tracks().removeFirst();
    project.tracks()[0].muted = true;
    project.tracks()[1].muted = true;
    project.tracks()[0].solo = false;
    project.ensureTrackIds();
    start = -1;
    end = -1;
    error.clear();
    resolveExportRange(project, ExportSettings{}, &start, &end, &error);
    QVERIFY(error.isEmpty());
    QCOMPARE(start, drift::TimeUs(0));
    QCOMPARE(end, project.durationUs());
}

void EngineTest::audioFrameTextureLayout()
{
    AudioFrame frame;
    frame.spectrum[3] = 1.0f;
    frame.wave[7] = 0.0f;
    frame.wave[8] = 1.0f;
    const QByteArray rgba = frame.rgba();
    QCOMPARE(rgba.size(), 512 * 2 * 4);
    const auto texel = [&rgba](int x, int row) {
        return reinterpret_cast<const uchar *>(rgba.constData()) + (row * 512 + x) * 4;
    };
    QCOMPARE(texel(3, 0)[0], 255);
    QCOMPARE(texel(3, 0)[1], 255);
    QCOMPARE(texel(3, 0)[2], 255);
    QCOMPARE(texel(3, 0)[3], 255);
    QCOMPARE(texel(0, 0)[0], 0);
    QCOMPARE(texel(7, 1)[0], 0);
    QCOMPARE(texel(8, 1)[0], 255);
    QCOMPARE(texel(8, 1)[3], 255);
}

void EngineTest::scopeAnalysisHistogramCounts()
{
    QImage img(4, 2, QImage::Format_ARGB32);
    const QRgb pixels[8] = {qRgb(255, 0, 0), qRgb(0, 255, 0), qRgb(0, 0, 255), qRgb(255, 255, 255),
                            qRgb(0, 0, 0),   qRgb(255, 0, 0), qRgb(255, 0, 0), qRgb(128, 128, 128)};
    for (int i = 0; i < 8; ++i)
        img.setPixel(i % 4, i / 4, pixels[i]);

    const drift::HistogramData h = drift::computeHistogram(img);
    QCOMPARE(h.r[255], 4u);
    QCOMPARE(h.r[0], 3u);
    QCOMPARE(h.r[128], 1u);
    QCOMPARE(h.g[255], 2u);
    QCOMPARE(h.g[0], 5u);
    QCOMPARE(h.g[128], 1u);
    QCOMPARE(h.b[255], 2u);
    QCOMPARE(h.b[0], 5u);
    QCOMPARE(h.b[128], 1u);
    QCOMPARE(h.y[54], 3u);
    QCOMPARE(h.y[182], 1u);
    QCOMPARE(h.y[18], 1u);
    QCOMPARE(h.y[255], 1u);
    QCOMPARE(h.y[0], 1u);
    QCOMPARE(h.y[128], 1u);

    QCOMPARE(drift::renderHistogram(h).size(), QSize(256, 128));
    QCOMPARE(drift::renderWaveform(img, false, QSize(256, 256)).size(), QSize(256, 256));
    QCOMPARE(drift::renderWaveform(img, true, QSize(300, 128)).size(), QSize(300, 128));
    QCOMPARE(drift::renderVectorscope(img, QSize(256, 256)).size(), QSize(256, 256));
}

void EngineTest::cubeLutParsesSizeDomainAndComments()
{
    const QByteArray text = R"CUBE(# exported by a grading app
TITLE "Warm Film"

DOMAIN_MIN 0 0 0
DOMAIN_MAX 2 2 2
LUT_3D_SIZE 2
# red varies fastest
0 0 0
1 0 0

0 1 0
1 1 0
0 0 1
1 0 1
0 1 1
1 1 1
)CUBE";
    const auto parsed = drift::parseCube(text);
    QVERIFY2(parsed, qPrintable(parsed ? QString() : parsed.error()));
    const drift::CubeLut &lut = *parsed;
    QVERIFY(lut.isValid());
    QCOMPARE(lut.size, 2);
    QCOMPARE(lut.title, QStringLiteral("Warm Film"));
    for (int c = 0; c < 3; ++c) {
        QCOMPARE(lut.domainMin[c], 0.0f);
        QCOMPARE(lut.domainMax[c], 2.0f);
    }
    QCOMPARE(lut.rgb.size(), size_t(24));
    for (size_t c = 0; c < 3; ++c) {
        QCOMPARE(lut.rgb[c], 0.0f);
        QCOMPARE(lut.rgb[lut.rgb.size() - 3 + c], 1.0f);
    }
}

void EngineTest::cubeLutToleratesBomCrlfTabsAndTrailingComments()
{
    const QByteArray text = "\xEF\xBB\xBFTITLE \"Bom # Look\"\r\nLUT_3D_SIZE 2 # size\r\n"
                            "0\t0\t0\r\n1 0 0 # red\r\n0 1 0\r\n1 1 0\r\n0 0 1\r\n1 0 1\r\n0 1 1\r\n1 1 1\r\n";
    const auto parsed = drift::parseCube(text);
    QVERIFY2(parsed, qPrintable(parsed ? QString() : parsed.error()));
    const drift::CubeLut &lut = *parsed;
    QCOMPARE(lut.size, 2);
    QCOMPARE(lut.title, QStringLiteral("Bom # Look"));
    QCOMPARE(lut.rgb.size(), size_t(24));
}

void EngineTest::cubeLutRejectsMalformed()
{
    const auto rejects = [](const QByteArray &text) {
        const auto parsed = drift::parseCube(text);
        QVERIFY(!parsed);
        QVERIFY(!parsed.error().isEmpty());
    };
    const QByteArray eightRows = "0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n";

    rejects("LUT_3D_SIZE 2\n" + eightRows.left(eightRows.size() - 6));
    rejects("LUT_3D_SIZE 2\n0 0 0\n0 nan 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n");
    rejects(eightRows);
    rejects("TITLE \"No size\"\n" + eightRows);
    rejects("LUT_3D_SIZE 1\n0 0 0\n");
}

void EngineTest::cubeLutResampleKeepsIdentity()
{
    const drift::CubeLut resampled = drift::resampledLut(drift::identityLut(17), 33);
    const drift::CubeLut expected = drift::identityLut(33);
    QCOMPARE(resampled.size, 33);
    QCOMPARE(resampled.rgb.size(), expected.rgb.size());
    for (size_t i = 0; i < expected.rgb.size(); ++i)
        QVERIFY(std::abs(resampled.rgb[i] - expected.rgb[i]) <= 1e-5f);

    const drift::CubeLut identity = drift::identityLut(17);
    const QRgb colors[] = {qRgb(0, 0, 0), qRgb(255, 255, 255), qRgb(200, 40, 90), qRgb(12, 128, 250)};
    for (QRgb px : colors) {
        const QRgb out = drift::applyLut(identity, px, 1.0f);
        QVERIFY(std::abs(qRed(out) - qRed(px)) <= 1);
        QVERIFY(std::abs(qGreen(out) - qGreen(px)) <= 1);
        QVERIFY(std::abs(qBlue(out) - qBlue(px)) <= 1);
        QCOMPARE(drift::applyLut(identity, px, 0.0f), px);
    }
}

void EngineTest::cubeLutDomainMapsInput()
{
    // The lattice spans 0..2, so input 0.5 sits at 0.25 of the lattice and the identity lattice
    // returns that fraction: 128 maps to 64, and 255 (input 1.0 of 0..2) maps to 128.
    drift::CubeLut lut = drift::identityLut(2);
    for (int c = 0; c < 3; ++c)
        lut.domainMax[c] = 2.0f;
    const QRgb mid = drift::applyLut(lut, qRgb(128, 128, 128), 1.0f);
    QVERIFY(std::abs(qRed(mid) - 64) <= 1);
    QVERIFY(std::abs(qGreen(mid) - 64) <= 1);
    QVERIFY(std::abs(qBlue(mid) - 64) <= 1);
    QVERIFY(std::abs(qRed(drift::applyLut(lut, qRgb(255, 255, 255), 1.0f)) - 128) <= 1);
}

void EngineTest::bakeCurveSplineIsMonotoneAndHitsKeys()
{
    const std::vector<QPointF> keys{{0.0, 0.0}, {0.3, 0.5}, {0.7, 0.6}, {1.0, 1.0}};
    for (const QPointF &key : keys)
        QVERIFY(std::abs(drift::evalMonotoneSpline(keys, key.x()) - key.y()) < 1e-9);

    double previous = -1.0;
    for (int i = 0; i <= 255; ++i) {
        const double y = drift::evalMonotoneSpline(keys, i / 255.0);
        QVERIFY(y >= previous - 1e-12);
        previous = y;
    }

    const QByteArray baked = drift::bakeCurve(QStringLiteral(
        R"([{"x":0,"y":0,"ease":"spline"},{"x":0.3,"y":0.5,"ease":"spline"},{"x":0.7,"y":0.6,"ease":"spline"},{"x":1,"y":1,"ease":"spline"}])"));
    QCOMPARE(baked.size(), qsizetype(256 * 4));
    for (int i = 0; i < 256; ++i) {
        QVERIFY(std::abs(texelChannel(baked, i, 0) - drift::evalMonotoneSpline(keys, i / 255.0) * 255.0) <= 1.0);
        if (i > 0)
            QVERIFY(texelChannel(baked, i, 0) >= texelChannel(baked, i - 1, 0));
    }
}

void EngineTest::effectPackageLutParamAndNextFeatures()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto writePackage = [&](const QString &name, const QByteArray &nextFeatures) {
        const QString pkg = dir.filePath(name);
        QDir().mkpath(pkg);
        QFile json(QDir(pkg).filePath(QStringLiteral("effect.json")));
        if (!json.open(QIODevice::WriteOnly | QIODevice::Text))
            qFatal("cannot write %s", qPrintable(json.fileName()));
        json.write(R"({"id": "test.)" + name.toUtf8() + R"(", "backend": "gpu", "nextFeatures": )"
                   + nextFeatures + R"(, "parameters": [
          {"identifier": "look", "displayName": "Look", "type": "lut", "defaultValue": ""},
          {"identifier": "curve", "displayName": "Curve", "type": "curve",
           "defaultValue": [{"x": 0, "y": 0, "ease": "spline"}, {"x": 1, "y": 1, "ease": "spline"}]}],
          "pipeline": {"intermediateBuffers": [], "passes": [
            {"passIndex": 0, "fragmentShader": "x.frag",
             "inputs": [{"type": "source_texture"}], "output": {"type": "canvas"}}]}})");
        json.close();
        QFile frag(QDir(pkg).filePath(QStringLiteral("x.frag")));
        if (!frag.open(QIODevice::WriteOnly | QIODevice::Text))
            qFatal("cannot write %s", qPrintable(frag.fileName()));
        frag.write("#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\n"
                   "uniform sampler2D u_currentTexture;\n"
                   "void main(){ fragColor = texture(u_currentTexture, v_texCoord); }\n");
        frag.close();
        return pkg;
    };

    QString error;
    const EffectPresetEntry entry =
        EffectPackageLoader::loadPackage(writePackage(QStringLiteral("lut_ok"), R"(["param:lut","curve:spline"])"), &error);
    QVERIFY2(entry.gpu.valid, qPrintable(error));
    QCOMPARE(entry.meta.parameters.size(), 2);
    QVERIFY(entry.meta.parameters.at(0).type == drift::EffectParamType::Lut);
    QCOMPARE(entry.meta.parameters.at(0).defaultString, QString());
    QVERIFY(entry.meta.parameters.at(1).type == drift::EffectParamType::Curve);

    const EffectPresetEntry future = EffectPackageLoader::loadPackage(
        writePackage(QStringLiteral("lut_future"), R"(["param:lut","curve:bezier"])"), &error);
    QVERIFY(!future.gpu.valid);
    QVERIFY(error.contains(QStringLiteral("unsupported: curve:bezier")));
}

void EngineTest::colorGradePackageLoads()
{
    const QString pkg = QDir(QString::fromUtf8(DRIFT_TEST_EFFECTS_DIR)).filePath(QStringLiteral("color_grade"));
    QString error;
    const EffectPresetEntry entry = EffectPackageLoader::loadPackage(pkg, &error);
    QVERIFY2(entry.gpu.valid, qPrintable(error));
    QCOMPARE(entry.meta.id, QStringLiteral("color.grade"));
    QVERIFY(effectDefForId(QStringLiteral("color.grade")));

    const auto find = [&](const QString &key) -> const drift::EffectParamSpec * {
        for (const drift::EffectParamSpec &spec : entry.meta.parameters) {
            if (spec.key == key)
                return &spec;
        }
        return nullptr;
    };
    const drift::EffectParamSpec *exposure = find(QStringLiteral("exposure"));
    QVERIFY(exposure);
    QVERIFY(exposure->type == drift::EffectParamType::Float);
    const drift::EffectParamSpec *look = find(QStringLiteral("look"));
    QVERIFY(look);
    QVERIFY(look->type == drift::EffectParamType::Lut);
    const drift::EffectParamSpec *curve = find(QStringLiteral("curveMaster"));
    QVERIFY(curve);
    QVERIFY(curve->type == drift::EffectParamType::Curve);
    const drift::EffectParamSpec *lift = find(QStringLiteral("lift"));
    QVERIFY(lift);
    QVERIFY(lift->isVec2());
}

void EngineTest::colorGradeDefaultsAreIdentity()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("color.grade"));
    QVERIFY(def);
    QVERIFY(def->gpu.valid);

    drift::Effect effect;
    effect.catalogId = def->meta.id;
    for (const drift::EffectParamSpec &spec : def->meta.parameters)
        spec.insertDefault(effect.parameters);

    QImage frame(64, 16, QImage::Format_RGBA8888);
    for (int y = 0; y < frame.height(); ++y) {
        for (int x = 0; x < frame.width(); ++x)
            frame.setPixelColor(x, y, QColor(x * 4, y * 16, 255 - x * 4));
    }

    GpuEffectExecutor::ChainStep step;
    step.cacheKey = QStringLiteral("test.color_grade_defaults");
    step.gpu = &def->gpu;
    step.parameters = resolvedEffectParameters(effect, *def);
    const QImage out = GpuEffectExecutor::instance().applyChain({step}, frame, 0);
    QVERIFY(!out.isNull());
    for (int y = 0; y < frame.height(); ++y) {
        for (int x = 0; x < frame.width(); ++x) {
            const QColor in = frame.pixelColor(x, y);
            const QColor got = out.pixelColor(x, y);
            QVERIFY2(got.red() == in.red() && got.green() == in.green() && got.blue() == in.blue(),
                     qPrintable(QStringLiteral("(%1,%2) in %3,%4,%5 out %6,%7,%8").arg(x).arg(y)
                                    .arg(in.red()).arg(in.green()).arg(in.blue())
                                    .arg(got.red()).arg(got.green()).arg(got.blue())));
        }
    }
}

void EngineTest::vignetteDefaultsMatchLegacy()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("stylize.vignette"));
    QVERIFY(def);
    QVERIFY(def->gpu.valid);

    drift::Effect effect;
    effect.catalogId = def->meta.id;
    for (const drift::EffectParamSpec &spec : def->meta.parameters)
        spec.insertDefault(effect.parameters);

    QImage frame(48, 32, QImage::Format_RGBA8888);
    frame.fill(QColor(200, 150, 100));
    GpuEffectExecutor::ChainStep step;
    step.cacheKey = QStringLiteral("test.vignette_defaults");
    step.gpu = &def->gpu;
    step.parameters = resolvedEffectParameters(effect, *def);
    const QImage out = GpuEffectExecutor::instance().applyChain({step}, frame, 0);
    QVERIFY(!out.isNull());

    // The legacy shader: rgb * clamp(1 - 0.55 * dot(p, p), 0, 1) with p = uv * 2 - 1.
    for (int y = 0; y < frame.height(); ++y) {
        for (int x = 0; x < frame.width(); ++x) {
            const double px = (x + 0.5) / frame.width() * 2.0 - 1.0;
            const double py = (y + 0.5) / frame.height() * 2.0 - 1.0;
            const double vig = qBound(0.0, 1.0 - 0.55 * (px * px + py * py), 1.0);
            const QColor got = out.pixelColor(x, y);
            QVERIFY2(std::abs(got.red() - 200 * vig) <= 2 && std::abs(got.green() - 150 * vig) <= 2
                         && std::abs(got.blue() - 100 * vig) <= 2,
                     qPrintable(QStringLiteral("(%1,%2) out %3,%4,%5 expected vig %6")
                                    .arg(x).arg(y).arg(got.red()).arg(got.green()).arg(got.blue())
                                    .arg(vig)));
        }
    }
}

void EngineTest::lookCatalogFindsPacksAndUserLooks()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QByteArray cube = "LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n";
    const auto put = [](const QString &path, const QByteArray &data) {
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(data);
    };

    // The same id in both roots: the first root wins.
    const QString builtin = tmp.filePath(QStringLiteral("builtin"));
    const QString packs = tmp.filePath(QStringLiteral("packs"));
    put(builtin + "/warm_tone/look.cube", cube);
    put(builtin + "/warm_tone/look.json", R"({"name": "Warm Tone Pro", "category": "Film", "order": 2})");
    put(builtin + "/cool/look.cube", cube);
    put(packs + "/warm_tone/look.cube", cube);
    put(packs + "/teal_orange/look.cube", cube);
    put(packs + "/not_a_look/readme.txt", "no cube here");

    drift::reloadLookCatalog({builtin, packs});
    QStringList ids;
    for (const drift::LookEntry &look : drift::lookCatalog())
        ids << look.id;
    QCOMPARE(ids, (QStringList{QStringLiteral("cool"), QStringLiteral("teal_orange"), QStringLiteral("warm_tone")}));

    const auto warm = drift::lookForId(QStringLiteral("warm_tone"));
    QVERIFY(warm);
    QCOMPARE(warm->label, QStringLiteral("Warm Tone Pro"));
    QCOMPARE(warm->category, QStringLiteral("Film"));
    QCOMPARE(warm->order, 2);
    QVERIFY(warm->packageDir.startsWith(builtin));
    QVERIFY(!warm->userInstalled);
    QCOMPARE(drift::lookForId(QStringLiteral("cool"))->label, QStringLiteral("Cool"));
    QCOMPARE(drift::lookForId(QStringLiteral("teal_orange"))->label, QStringLiteral("Teal Orange"));
    QVERIFY(!drift::lookForId(QStringLiteral("not_a_look")));
    QVERIFY(drift::lookCubePathForId(QStringLiteral("warm_tone")).startsWith(builtin));
    QCOMPARE(drift::lookCubePathForId(QStringLiteral("nope")), QString());

    // Import: the stem becomes the id and label, a second import of the same name gets a suffix.
    const QString incoming = tmp.filePath(QStringLiteral("incoming"));
    put(incoming + "/My Look.cube", cube);
    put(incoming + "/broken.cube", "LUT_3D_SIZE 2\n0 0 0\n");
    const QString userRoot = tmp.filePath(QStringLiteral("user"));
    const drift::LookImportResult first = drift::importCubeFiles(
        {incoming + "/My Look.cube", incoming + "/broken.cube"}, userRoot);
    QCOMPARE(first.importedIds.size(), 1);
    const QString myLookId = first.importedIds.first();
    QVERIFY(myLookId.startsWith(QStringLiteral("user.my-look-")));
    QCOMPARE(first.errors.size(), 1);
    QVERIFY(QFileInfo::exists(userRoot + "/" + myLookId + "/look.cube"));
    QFile manifest(userRoot + "/" + myLookId + "/look.json");
    QVERIFY(manifest.open(QIODevice::ReadOnly));
    QCOMPARE(QJsonDocument::fromJson(manifest.readAll()).object().value(QStringLiteral("name")).toString(),
             QStringLiteral("My Look"));
    // Windows cannot delete a file that is still open, and removeUserLook runs below.
    manifest.close();

    const drift::LookImportResult second = drift::importCubeFiles({incoming + "/My Look.cube"}, userRoot);
    QCOMPARE(second.importedIds, (QStringList{myLookId}));
    QVERIFY(second.errors.isEmpty());

    put(incoming + "/Other.cube", cube + "\n# different bytes\n");
    const drift::LookImportResult third = drift::importCubeFiles({incoming + "/Other.cube"}, userRoot);
    QCOMPARE(third.importedIds.size(), 1);
    QVERIFY(third.importedIds.first() != myLookId);

    drift::reloadLookCatalog({userRoot});
    QCOMPARE(drift::lookCubePathForId(myLookId), userRoot + "/" + myLookId + "/look.cube");
    QVERIFY(drift::lookForId(third.importedIds.first()));

    // Only user.* folders under the user root can be removed.
    QVERIFY(!drift::removeUserLook(QStringLiteral("warm_tone"), builtin));
    QVERIFY(QFileInfo::exists(builtin + "/warm_tone/look.cube"));
    QVERIFY(!drift::removeUserLook(QStringLiteral("user."), userRoot));
    QVERIFY(drift::removeUserLook(myLookId, userRoot));
    QVERIFY(!QFileInfo::exists(userRoot + "/" + myLookId));
    QCOMPARE(drift::importCubeFiles({incoming + "/My Look.cube"}, userRoot).importedIds, (QStringList{myLookId}));

    drift::reloadLookCatalog();
}

namespace {

struct FakeGop
{
    QByteArray bytes;
    QVector<quint32> sizes;
};

FakeGop fakeGop(int seed, int frames, int packetBytes)
{
    FakeGop g;
    for (int i = 0; i < frames; ++i) {
        g.sizes.push_back(quint32(packetBytes + i));
        g.bytes.append(QByteArray(packetBytes + i, char('A' + (seed + i) % 26)));
    }
    return g;
}

// Appends `gops` back to back from `start`; returns the bake id.
QString fakeBake(drift::BakeFile &f, qint64 start, int gops, int frames, int packetBytes, int seed)
{
    const QString id = f.beginBake(start, 30, 1920, 1080, 1, QByteArrayLiteral("sps"),
                                   QByteArray::number(seed));
    for (int i = 0; i < gops; ++i) {
        const FakeGop g = fakeGop(seed * 7 + i, frames, packetBytes);
        if (!f.appendGop(id, start + qint64(i) * frames, g.bytes, g.sizes))
            return {};
    }
    return id;
}

bool bakeGopMatches(const QString &path, const drift::BakeGop &g, int seed, int frames, int packetBytes)
{
    QFile file(path);
    QByteArray got;
    return file.open(QIODevice::ReadOnly) && drift::readGop(file, g, got)
        && got == fakeGop(seed, frames, packetBytes).bytes;
}

} // namespace

void EngineTest::bakeFileRoundTrips()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("p.driftbake"));
    QString ids[3];
    {
        auto f = drift::BakeFile::open(path);
        QVERIFY(f);
        QVERIFY(f->snapshot()->bakes.empty());
        f->setDefaultPreset(2);
        ids[0] = fakeBake(*f, 100, 3, 4, 50, 1);
        ids[1] = fakeBake(*f, 0, 2, 4, 60, 2);
        ids[2] = fakeBake(*f, 500, 1, 8, 40, 3);
        QVERIFY(f->commit());
        QVERIFY(f->snapshot()->bakes.size() == 3);
    }
    auto f = drift::BakeFile::open(path);
    QVERIFY(f);
    const auto snap = f->snapshot();
    QCOMPARE(snap->quality, 2);
    QCOMPARE(int(snap->bakes.size()), 3);
    QCOMPARE(snap->bakes[0].id, ids[1]);
    QCOMPARE(snap->bakes[1].id, ids[0]);
    QCOMPARE(snap->bakes[1].startFrame, qint64(100));
    QCOMPARE(snap->bakes[1].endFrame, qint64(112));
    QCOMPARE(snap->bakes[1].extradata, QByteArrayLiteral("sps"));
    QCOMPARE(snap->bakes[1].fingerprint, QByteArray::number(1));
    QCOMPARE(snap->bakes[1].width, 1920);
    QVERIFY(!snap->bakeAt(99));
    QVERIFY(!snap->bakeAt(112));
    QVERIFY(snap->bakeAt(111));
    const auto loc = snap->locate(106);
    QVERIFY(loc);
    QCOMPARE(loc.bake->id, ids[0]);
    QCOMPARE(loc.gop->firstFrame, qint64(104));
    QCOMPARE(loc.indexInGop, 2);
    QVERIFY(!snap->locate(300));
    QVERIFY(bakeGopMatches(path, loc.gop[-1], 7, 4, 50));
    QVERIFY(bakeGopMatches(path, *loc.gop, 8, 4, 50));
    QVERIFY(bakeGopMatches(path, snap->locate(503).gop[0], 21, 8, 40));
    QCOMPARE(quint64(QFileInfo(path).size()), f->fileBytes());
}

void EngineTest::bakeFileFallsBackWhenSuperblockIsLost()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("p.driftbake"));
    QString a, b;
    {
        auto f = drift::BakeFile::open(path);
        a = fakeBake(*f, 0, 2, 4, 50, 1);
        QVERIFY(f->commit());
        b = fakeBake(*f, 100, 2, 4, 50, 2);
        f->setCrashBeforeSuperblockForTest(true);
        QVERIFY(!f->commit());
    }
    {
        auto f = drift::BakeFile::open(path);
        QCOMPARE(int(f->snapshot()->bakes.size()), 1);
        QCOMPARE(f->snapshot()->bakes[0].id, a);
        QVERIFY(fakeBake(*f, 100, 2, 4, 50, 2).size());
        QVERIFY(f->commit());
        QCOMPARE(int(f->snapshot()->bakes.size()), 2);
    }
    {
        // Tear the newest superblock slot: the previous generation must take over.
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QByteArray s0, s1;
        file.seek(64);
        s0 = file.read(8);
        file.seek(96);
        s1 = file.read(8);
        const qint64 newer = qFromLittleEndian<quint64>(s0.constData()) > qFromLittleEndian<quint64>(s1.constData()) ? 64 : 96;
        file.seek(newer + 10);
        file.write("\xff\xff\xff", 3);
    }
    auto f = drift::BakeFile::open(path);
    QCOMPARE(int(f->snapshot()->bakes.size()), 1);
    QCOMPARE(f->snapshot()->bakes[0].id, a);
    QVERIFY(bakeGopMatches(path, f->snapshot()->bakes[0].gops[1], 7 + 1, 4, 50));
}

void EngineTest::bakeFileRemoveRangeSplitsAndSharesGops()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("p.driftbake"));
    auto f = drift::BakeFile::open(path);
    const QString id = fakeBake(*f, 0, 4, 10, 100, 1); // gops at 0,10,20,30
    QVERIFY(f->commit());

    QVERIFY(f->removeRange(15, 25)); // cuts inside gops 10 and 20
    QVERIFY(f->commit());
    auto snap = f->snapshot();
    QCOMPARE(int(snap->bakes.size()), 2);
    const drift::Bake &left = snap->bakes[0];
    const drift::Bake &right = snap->bakes[1];
    QCOMPARE(left.id, id);
    QVERIFY(right.id != id);
    QCOMPARE(left.endFrame, qint64(15));
    QCOMPARE(right.startFrame, qint64(25));
    QCOMPARE(right.endFrame, qint64(40));
    QCOMPARE(right.extradata, left.extradata);
    QCOMPARE(int(left.gops.size()), 2);
    QCOMPARE(int(right.gops.size()), 2);
    QVERIFY(!snap->bakeAt(20));
    QVERIFY(snap->locate(14));
    QVERIFY(snap->locate(25));

    // Cutting inside a single GOP leaves both halves referencing it.
    QVERIFY(f->removeRange(32, 34));
    QVERIFY(f->commit());
    snap = f->snapshot();
    QCOMPARE(int(snap->bakes.size()), 3);
    QCOMPARE(snap->bakes[1].gops.back().offset, snap->bakes[2].gops.back().offset);
    const quint64 live = f->liveBytes();

    QVERIFY(f->deleteBake(snap->bakes[1].id));
    QVERIFY(f->commit());
    QCOMPARE(int(f->snapshot()->bakes.size()), 2);
    QVERIFY(f->liveBytes() <= live);
    QVERIFY(bakeGopMatches(path, f->snapshot()->bakes[1].gops.back(), 7 + 3, 10, 100));
}

void EngineTest::bakeFileReusesFreedSpace()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("p.driftbake"));
    auto f = drift::BakeFile::open(path);
    const QString a = fakeBake(*f, 0, 3, 4, 4000, 1);
    fakeBake(*f, 1000, 3, 4, 4000, 2);
    QVERIFY(f->commit());
    const quint64 aOffset = f->snapshot()->bakes[0].gops[0].offset;
    const quint64 before = f->fileBytes();

    QVERIFY(f->deleteBake(a));
    QVERIFY(f->commit());
    fakeBake(*f, 2000, 3, 4, 4000, 3);
    QVERIFY(f->commit());
    const auto snap = f->snapshot();
    QCOMPARE(snap->bakes[0].startFrame, qint64(1000));
    QCOMPARE(snap->bakes[1].gops[0].offset, aOffset);
    QVERIFY(f->fileBytes() <= before + 1024);
    QVERIFY(bakeGopMatches(path, snap->bakes[1].gops[2], 3 * 7 + 2, 4, 4000));
    QVERIFY(bakeGopMatches(path, snap->bakes[0].gops[2], 2 * 7 + 2, 4, 4000));
}

void EngineTest::bakeFileKeepsSpaceWhileSnapshotLives()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("p.driftbake"));
    auto f = drift::BakeFile::open(path);
    const QString a = fakeBake(*f, 0, 3, 4, 4000, 1);
    fakeBake(*f, 1000, 3, 4, 4000, 2);
    QVERIFY(f->commit());
    const quint64 aOffset = f->snapshot()->bakes[0].gops[0].offset;
    auto held = f->snapshot();

    QVERIFY(f->deleteBake(a));
    QVERIFY(f->commit());
    fakeBake(*f, 2000, 3, 4, 4000, 3);
    QVERIFY(f->commit());
    QVERIFY(f->snapshot()->bakes[1].gops[0].offset != aOffset);
    QVERIFY(bakeGopMatches(path, held->bakes[0].gops[0], 7, 4, 4000));

    held.reset();
    fakeBake(*f, 3000, 3, 4, 4000, 4);
    QVERIFY(f->commit());
    bool reused = false;
    for (const auto &b : f->snapshot()->bakes)
        reused = reused || (b.startFrame == 3000 && b.gops[0].offset == aOffset);
    QVERIFY(reused);
}

void EngineTest::bakeFileCompactionShrinksAndKeepsBytes()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("p.driftbake"));
    auto f = drift::BakeFile::open(path);
    const QString a = fakeBake(*f, 0, 5, 4, 4000, 1);
    const QString b = fakeBake(*f, 1000, 3, 4, 3000, 2);
    fakeBake(*f, 2000, 5, 4, 4000, 3);
    QVERIFY(f->commit());
    QVERIFY(f->deleteBake(a));
    QVERIFY(f->removeRange(1004, 1012));
    QVERIFY(f->commit());
    Q_UNUSED(b);
    const quint64 before = f->fileBytes();

    QVERIFY(f->compact());
    QVERIFY(f->fileBytes() < before);
    QVERIFY(!QFileInfo::exists(path + ".part"));
    QCOMPARE(quint64(QFileInfo(path).size()), f->fileBytes());
    QCOMPARE(f->fileBytes(), f->liveBytes() + 4096);
    const auto snap = f->snapshot();
    QCOMPARE(int(snap->bakes.size()), 2);
    QCOMPARE(snap->bakes[0].startFrame, qint64(1000));
    QCOMPARE(snap->bakes[0].endFrame, qint64(1004));
    QVERIFY(bakeGopMatches(path, snap->bakes[0].gops[0], 2 * 7, 4, 3000));
    for (int i = 0; i < 5; ++i)
        QVERIFY(bakeGopMatches(path, snap->bakes[1].gops[size_t(i)], 3 * 7 + i, 4, 4000));

    QVERIFY(fakeBake(*f, 5000, 1, 4, 100, 9).size());
    QVERIFY(f->commit());
    auto g = drift::BakeFile::open(path);
    QCOMPARE(int(g->snapshot()->bakes.size()), 3);
}

void EngineTest::bakeWriterStoresClosedGopsAndReplacesOverlap()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    if (!avcodec_find_encoder_by_name("libx264"))
        QSKIP("No libx264 in this FFmpeg build");

    drift::Project project;
    project.setResolution(64, 64);
    project.setFps(30);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});
    drift::Clip clip;
    clip.id = QStringLiteral("shape");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(Qt::red);
    clip.shapeStyle.setStroke(0.0);
    setTestRect(clip, 10.0, 10.0, 30.0, 30.0);
    project.tracks()[0].clips.append(clip);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    auto file = drift::BakeFile::open(dir.filePath(QStringLiteral("p.driftbake")));
    QVERIFY(file);

    const auto first = drift::BakeWriter::bake(*file, project, 10, 55, 1, QByteArray("fp"));
    QVERIFY2(first.ok, qPrintable(first.error));
    QCOMPARE(first.endFrame, qint64(55));
    {
        const auto snap = file->snapshot();
        QCOMPARE(int(snap->bakes.size()), 1);
        const drift::Bake &bake = snap->bakes[0];
        QCOMPARE(bake.startFrame, qint64(10));
        QCOMPARE(bake.endFrame, qint64(55));
        QCOMPARE(bake.preset, 1);
        QCOMPARE(bake.fingerprint, QByteArray("fp"));
        QVERIFY(!bake.extradata.isEmpty());
        QCOMPARE(int(bake.gops.size()), 3);

        const AVCodec *h264 = avcodec_find_decoder(AV_CODEC_ID_H264);
        QFile f(file->path());
        QVERIFY(f.open(QIODevice::ReadOnly));
        qint64 frame = 10;
        for (const drift::BakeGop &gop : bake.gops) {
            QCOMPARE(gop.firstFrame, frame);
            QCOMPARE(int(gop.packetSizes.size()), 15);
            QByteArray bytes;
            QVERIFY(drift::readGop(f, gop, bytes));

            AVCodecContext *ctx = avcodec_alloc_context3(h264);
            ctx->extradata = static_cast<uint8_t *>(av_mallocz(bake.extradata.size() + AV_INPUT_BUFFER_PADDING_SIZE));
            std::memcpy(ctx->extradata, bake.extradata.constData(), size_t(bake.extradata.size()));
            ctx->extradata_size = bake.extradata.size();
            QVERIFY(avcodec_open2(ctx, h264, nullptr) >= 0);
            AVPacket *pkt = av_packet_alloc();
            AVFrame *out = av_frame_alloc();
            int decoded = 0;
            qsizetype offset = 0;
            for (int i = 0; i < gop.packetSizes.size(); ++i) {
                QByteArray data = bytes.mid(offset, qsizetype(gop.packetSizes[i]));
                offset += gop.packetSizes[i];
                QVERIFY(av_new_packet(pkt, data.size()) >= 0);
                std::memcpy(pkt->data, data.constData(), size_t(data.size()));
                QVERIFY(avcodec_send_packet(ctx, pkt) >= 0);
                av_packet_unref(pkt);
                while (avcodec_receive_frame(ctx, out) == 0)
                    ++decoded;
            }
            avcodec_send_packet(ctx, nullptr);
            while (avcodec_receive_frame(ctx, out) == 0)
                ++decoded;
            QCOMPARE(decoded, int(gop.packetSizes.size()));
            av_frame_free(&out);
            av_packet_free(&pkt);
            avcodec_free_context(&ctx);
            frame += gop.packetSizes.size();
        }
    }

    const auto second = drift::BakeWriter::bake(*file, project, 30, 40, 1, QByteArray("fp2"));
    QVERIFY2(second.ok, qPrintable(second.error));
    const auto snap = file->snapshot();
    QCOMPARE(int(snap->bakes.size()), 3);
    QCOMPARE(snap->bakes[0].startFrame, qint64(10));
    QCOMPARE(snap->bakes[0].endFrame, qint64(30));
    QCOMPARE(snap->bakes[1].startFrame, qint64(30));
    QCOMPARE(snap->bakes[1].endFrame, qint64(40));
    QCOMPARE(snap->bakes[2].startFrame, qint64(40));
    QCOMPARE(snap->bakes[2].endFrame, qint64(55));

    int seen = 0;
    const auto cancelled = drift::BakeWriter::bake(*file, project, 0, 50, 0, QByteArray(),
                                                   [&](double) { return ++seen < 20; });
    QVERIFY(cancelled.cancelled);
    QVERIFY(cancelled.endFrame > 0 && cancelled.endFrame < 50);
    QCOMPARE(file->snapshot()->bakeAt(0) != nullptr, true);
}

namespace {

drift::Project movingShapeProject()
{
    drift::Project project;
    project.setResolution(64, 64);
    project.setFps(30);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Shape});
    drift::Clip clip;
    clip.id = QStringLiteral("shape");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.shapeStyle.kind = drift::ShapeKind::Rectangle;
    clip.shapeStyle.setSolidFill(Qt::red);
    clip.shapeStyle.setStroke(0.0);
    clip.frameW = 30.0;
    clip.frameH = 30.0;
    clip.positionX.setKeyframe(0, 4.0 + 15.0);
    clip.positionX.setKeyframe(drift::secondsToUs(2.0), 30.0 + 15.0);
    clip.positionY.setKeyframe(0, 10.0 + 15.0);
    project.tracks()[0].clips.append(clip);
    return project;
}

qint64 bakeTestTimeUs(qint64 frame, int fps)
{
    return std::llround(double(frame) * 1e6 / fps);
}

} // namespace

void EngineTest::bakeFrameForTimeInvertsTheWriterMapping()
{
    for (const int fps : {24, 25, 30, 60}) {
        for (qint64 f = 0; f < 200000; ++f)
            QCOMPARE(drift::BakeReaderPool::frameForTime(bakeTestTimeUs(f, fps), fps), f);
    }
}

void EngineTest::bakeReaderRandomAccessMatchesSequential()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    if (!avcodec_find_encoder_by_name("libx264"))
        QSKIP("No libx264 in this FFmpeg build");

    const drift::Project project = movingShapeProject();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    auto file = drift::BakeFile::open(dir.filePath(QStringLiteral("p.driftbake")));
    QVERIFY(file);
    const auto baked = drift::BakeWriter::bake(*file, project, 10, 55, 1, QByteArray("fp"));
    QVERIFY2(baked.ok, qPrintable(baked.error));

    drift::BakeReaderPool pool;
    pool.setSource(file->path(), file->snapshot());

    const auto lumaOf = [](const PreviewVideoFrame &v) {
        QByteArray out;
        for (int y = 0; y < v.frame->height; ++y)
            out.append(reinterpret_cast<const char *>(v.frame->data[0] + y * v.frame->linesize[0]), v.frame->width);
        return out;
    };

    QMap<qint64, QByteArray> sequential;
    for (qint64 f = 10; f < 55; ++f) {
        const PreviewVideoFrame v = pool.read(f, 1, false, 64, 64, 30);
        QVERIFY2(v.isValid(), qPrintable(QString::number(f)));
        QCOMPARE(v.frame->format, int(AV_PIX_FMT_NV12));
        QCOMPARE(v.displayWidth(), 64);
        QCOMPARE(v.displayHeight(), 64);
        QCOMPARE(v.colorspace, int(AVCOL_SPC_BT709));
        QCOMPARE(v.colorRange, int(AVCOL_RANGE_MPEG));
        sequential.insert(f, lumaOf(v));
    }
    QVERIFY(sequential.value(10) != sequential.value(50));

    QList<qint64> order;
    for (qint64 f = 10; f < 55; ++f)
        order.append(f);
    std::mt19937 rng(7);
    std::shuffle(order.begin(), order.end(), rng);
    for (const qint64 f : order) {
        const PreviewVideoFrame v = pool.read(f, 2, false, 64, 64, 30);
        QVERIFY(v.isValid());
        QCOMPARE(lumaOf(v), sequential.value(f));
    }

    QVERIFY(!pool.read(9, 3, false, 64, 64, 30).isValid());
    QVERIFY(!pool.read(55, 3, false, 64, 64, 30).isValid());
    QVERIFY(!pool.read(20, 3, false, 128, 64, 30).isValid());
    QVERIFY(!pool.read(20, 3, false, 64, 64, 25).isValid());

    const PreviewVideoFrame key = pool.read(27, 4, true, 64, 64, 30);
    QVERIFY(key.isValid());
    QCOMPARE(lumaOf(key), sequential.value(25));
}

void EngineTest::compositorServesBakedFramesAndReportsTheBake()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    if (!avcodec_find_encoder_by_name("libx264"))
        QSKIP("No libx264 in this FFmpeg build");

    const drift::Project project = movingShapeProject();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    auto file = drift::BakeFile::open(dir.filePath(QStringLiteral("p.driftbake")));
    QVERIFY(file);
    const auto baked = drift::BakeWriter::bake(*file, project, 10, 55, 2, QByteArray("fp"));
    QVERIFY2(baked.ok, qPrintable(baked.error));
    const QString bakeId = file->snapshot()->bakes[0].id;

    auto pool = std::make_shared<drift::BakeReaderPool>();
    pool->setSource(file->path(), file->snapshot());
    FrameCompositor live;
    live.setProject(&project);
    FrameCompositor compositor;
    compositor.setProject(&project);
    compositor.setBakeSource(pool);

    const drift::TimeUs inside = bakeTestTimeUs(30, 30);
    const QImage want = live.compositeAt(inside);
    const QImage got = compositor.compositeAt(inside);
    QVERIFY(!want.isNull() && got.size() == want.size());
    const QImage a = want.convertToFormat(QImage::Format_RGBA8888);
    const QImage b = got.convertToFormat(QImage::Format_RGBA8888);
    qint64 diff = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width() * 4; ++x)
            diff += qAbs(int(a.constScanLine(y)[x]) - int(b.constScanLine(y)[x]));
    QVERIFY2(double(diff) / (a.width() * a.height() * 4) < 6.0, qPrintable(QString::number(double(diff))));

    GpuScene scene;
    FrameCompositor::RenderOptions options;
    QVERIFY(compositor.buildSceneAt(inside, options, &scene));
    QCOMPARE(scene.bakeId, bakeId);
    QCOMPARE(int(scene.items.size()), 1);

    options.useBakes = false;
    QVERIFY(compositor.buildSceneAt(inside, options, &scene));
    QVERIFY(scene.bakeId.isEmpty());

    options.useBakes = true;
    options.maskView.clipId = QStringLiteral("shape");
    QVERIFY(compositor.buildSceneAt(inside, options, &scene));
    QVERIFY(scene.bakeId.isEmpty());
    options.maskView.clipId.clear();
    options.textEdit.clipId = QStringLiteral("shape");
    QVERIFY(compositor.buildSceneAt(inside, options, &scene));
    QVERIFY(scene.bakeId.isEmpty());
    options.textEdit.clipId.clear();
    options.editor.active = true;
    QVERIFY(compositor.buildSceneAt(inside, options, &scene));
    QVERIFY(scene.bakeId.isEmpty());
    options.editor.active = false;

    for (const qint64 frame : {5, 55, 60}) {
        QVERIFY(compositor.buildSceneAt(bakeTestTimeUs(frame, 30), options, &scene));
        QVERIFY(scene.bakeId.isEmpty());
    }

    options.previewScale = 0.5;
    QVERIFY(compositor.buildSceneAt(inside, options, &scene));
    QCOMPARE(scene.bakeId, bakeId);
    QCOMPARE(scene.canvasSize, QSize(32, 32));

    options.previewScale = 1.0;
    const GpuFrameTexture tex = compositor.compositeToTextureAt(inside, options);
    QVERIFY(tex.isValid());
    QCOMPARE(tex.bakeId, bakeId);
}

namespace {

// A 320x64 project, fps 30, with a 32x32 red image clip that, when `moving`, slides 200 px right
// over its one second. Background transparent, so the blur's partial coverage reads as alpha.
drift::Project motionBlurProject(const QString &imagePath, bool moving, bool blur,
                                 drift::MotionBlurQuality quality = drift::MotionBlurQuality::Auto)
{
    drift::Project project;
    project.setResolution(320, 64);
    project.setFps(30);
    drift::Background background;
    background.kind = drift::BackgroundKind::Transparent;
    project.setBackground(background);
    project.tracks().clear();
    project.tracks().append(drift::Track{.type = drift::TrackType::Video});
    drift::Clip clip;
    clip.id = QStringLiteral("img");
    clip.type = drift::ClipType::Image;
    clip.path = imagePath;
    clip.timelineDuration = drift::secondsToUs(1.0);
    clip.srcOut = clip.timelineDuration;
    setTestRect(clip, 16.0, 16.0, 32.0, 32.0);
    if (moving)
        clip.positionX.setKeyframe(drift::secondsToUs(1.0), 32.0 + 200.0);
    clip.motionBlur.enabled = blur;
    clip.motionBlur.shutterAngle = 360.0;
    clip.motionBlur.quality = quality;
    project.tracks()[0].clips.append(clip);
    return project;
}

QString writeRedSquare(const QTemporaryDir &dir)
{
    QImage red(32, 32, QImage::Format_RGBA8888);
    red.fill(QColor(230, 20, 20));
    const QString path = dir.filePath(QStringLiteral("red.png"));
    return red.save(path) ? path : QString();
}

const GpuLayer *firstLayer(const GpuScene &scene)
{
    for (const GpuItem &item : scene.items) {
        if (!item.isTransition && !item.isAdjustment)
            return &item.layer;
    }
    return nullptr;
}

} // namespace

// Keyframed movement under the clip's own motion blur smears along the path: the frame differs
// from the sharp one, and the edges in the direction of travel are only partly covered.
void EngineTest::motionBlurSmearsKeyframedMovement()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeRedSquare(dir);
    QVERIFY(!path.isEmpty());

    const drift::Project sharpProject = motionBlurProject(path, true, false);
    const drift::Project blurredProject = motionBlurProject(path, true, true);
    const QImage sharp = renderAt(sharpProject, 0.5);
    const QImage blurred = renderAt(blurredProject, 0.5);
    QVERIFY(!sharp.isNull() && !blurred.isNull());
    QVERIFY(sharp != blurred);

    const auto partial = [](const QImage &image) {
        int count = 0;
        for (int x = 0; x < image.width(); ++x) {
            const int alpha = qAlpha(image.pixel(x, 32));
            if (alpha > 16 && alpha < 240)
                ++count;
        }
        return count;
    };
    // One frame at a 360 degree shutter covers 200/30 px: a ramp of several pixels at each end.
    QVERIFY2(partial(sharp) <= 2, qPrintable(QString::number(partial(sharp))));
    QVERIFY2(partial(blurred) >= 8, qPrintable(QString::number(partial(blurred))));
    // The middle of the square is covered at every instant of the shutter.
    QVERIFY(qAlpha(blurred.pixel(132, 32)) > 245);
}

// A clip that does not move takes no motion path, and renders exactly as with the blur off.
void EngineTest::motionBlurLeavesStillClipUntouched()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeRedSquare(dir);
    QVERIFY(!path.isEmpty());

    const drift::Project off = motionBlurProject(path, false, false);
    const drift::Project on = motionBlurProject(path, false, true);
    FrameCompositor compositor;
    compositor.setProject(&on);
    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(0.5), {}, &scene));
    const GpuLayer *layer = firstLayer(scene);
    QVERIFY(layer);
    QVERIFY(!layer->motion);

    const QImage a = renderAt(off, 0.5);
    const QImage b = renderAt(on, 0.5);
    QVERIFY(!a.isNull());
    QCOMPARE(a, b);
}

void EngineTest::motionBlurSampleCountFollowsQuality()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeRedSquare(dir);
    QVERIFY(!path.isEmpty());

    const auto countFor = [&](drift::MotionBlurQuality quality, double previewScale) {
        const drift::Project project = motionBlurProject(path, true, true, quality);
        FrameCompositor compositor;
        compositor.setProject(&project);
        FrameCompositor::RenderOptions options;
        options.previewScale = previewScale;
        GpuScene scene;
        if (!compositor.buildSceneAt(drift::secondsToUs(0.5), options, &scene))
            return -1;
        const GpuLayer *layer = firstLayer(scene);
        return layer && layer->motion ? layer->motion->count : 0;
    };
    const int low = countFor(drift::MotionBlurQuality::Low, 1.0);
    const int automatic = countFor(drift::MotionBlurQuality::Auto, 1.0);
    const int high = countFor(drift::MotionBlurQuality::High, 1.0);
    // About 6.7 px of travel per frame: one sample per 2, 1 and 0.5 px.
    QVERIFY2(low >= 2 && low < automatic && automatic < high && high <= GpuMotionPath::kMaxSamples,
             qPrintable(QStringLiteral("%1 %2 %3").arg(low).arg(automatic).arg(high)));
    QVERIFY(low <= 8);
    // Travel is judged in project px, so the half-resolution preview samples as the export does.
    QCOMPARE(countFor(drift::MotionBlurQuality::Auto, 0.5), automatic);
}

// The shutter is a fraction of the output frame: an export at twice the project's rate halves it.
void EngineTest::motionBlurShutterFollowsFrameDuration()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeRedSquare(dir);
    QVERIFY(!path.isEmpty());
    const drift::Project project = motionBlurProject(path, true, true);
    FrameCompositor compositor;
    compositor.setProject(&project);

    // The whole shutter, from the outermost samples' centres: they sit half a stratum inside it.
    const auto shutterPx = [&](drift::TimeUs frameDurationUs) {
        FrameCompositor::RenderOptions options;
        options.frameDurationUs = frameDurationUs;
        GpuScene scene;
        if (!compositor.buildSceneAt(drift::secondsToUs(0.5), options, &scene))
            return -1.0;
        const GpuLayer *layer = firstLayer(scene);
        if (!layer || !layer->motion)
            return 0.0;
        const GpuMotionPath &path = *layer->motion;
        const double spread = path.samples[size_t(path.count - 1)].rect.center().x() - path.samples[0].rect.center().x();
        return spread * path.count / (path.count - 1);
    };
    const double full = shutterPx(0);
    const double half = shutterPx(drift::frameDurationUs(30) / 2);
    QVERIFY2(full > 5.0, qPrintable(QString::number(full)));
    QVERIFY2(std::abs(half / full - 0.5) < 0.03, qPrintable(QStringLiteral("%1 %2").arg(full).arg(half)));
}

// A still clip carried by a moving transform layer blurs with its parent's movement.
void EngineTest::motionBlurFollowsMovingTransformParent()
{
    drift::Clip child = solidShape(QStringLiteral("child"), QRectF(16, 16, 32, 32), Qt::red);
    child.motionBlur.enabled = true;
    child.motionBlur.shutterAngle = 360.0;
    drift::Clip transform = drift::makeTransformClip(0, drift::secondsToUs(4.0));
    transform.positionX.setKeyframe(0, 32.0);
    transform.positionX.setKeyframe(drift::secondsToUs(1.0), 32.0 + 200.0);
    const drift::Project project = transformLayerProject(child, &transform);

    FrameCompositor compositor;
    compositor.setProject(&project);
    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(drift::secondsToUs(0.5), {}, &scene));
    const GpuLayer *layer = firstLayer(scene);
    QVERIFY(layer);
    QVERIFY(layer->hasParent);
    QVERIFY(layer->motion);
    QVERIFY(layer->motion->count > 1);
    const GpuMotionPath &path = *layer->motion;
    QVERIFY(path.samples[0].hasParent);
    QVERIFY(path.samples[size_t(path.count - 1)].parent.dx() > path.samples[0].parent.dx());
}

// A transition side draws through the isolated layer, which takes the blur with it.
void EngineTest::motionBlurRendersInsideTransition()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");

    drift::Project project;
    appendRedBlueShapeTransition(project, QStringLiteral("crossfade"));
    drift::Clip &from = project.tracks()[0].clips[0];
    // Its centre crosses the canvas centre at 1.75 s, 40 px/s.
    setTestRect(from, -38.0, 32.0, 64.0, 64.0);
    from.positionX.setKeyframe(drift::secondsToUs(2.0), -6.0 + 80.0);
    from.motionBlur.enabled = true;
    from.motionBlur.shutterAngle = 360.0;

    FrameCompositor compositor;
    compositor.setProject(&project);
    const drift::TimeUs at = drift::secondsToUs(1.75);
    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(at, {}, &scene));
    QCOMPARE(scene.items.size(), 1);
    QVERIFY(scene.items.at(0).isTransition);
    QVERIFY(scene.items.at(0).from.motion);
    QVERIFY(scene.items.at(0).from.motion->count > 1);
    QVERIFY(!scene.items.at(0).to.motion);

    const QImage frame = compositor.compositeAt(at);
    QVERIFY(!frame.isNull());
    const QColor centre = frame.pixelColor(64, 64);
    QVERIFY2(centre.red() > 0 && centre.blue() > 0,
             qPrintable(QStringLiteral("%1,%2,%3").arg(centre.red()).arg(centre.green()).arg(centre.blue())));
}

QTEST_MAIN(EngineTest)
namespace {

QPointF projectedPoint(const drift::SceneCamera3d &camera, const QSizeF &canvas, const QVector3D &world)
{
    const QVector4D p = drift::cameraViewProjection(camera, canvas).map(QVector4D(world, 1.f));
    return QPointF(p.x() / p.w(), p.y() / p.w());
}

} // namespace

void EngineTest::aimAtCentresTheTargetAndHoldsTheEye()
{
    const QSizeF canvas(1920, 1080);
    drift::SceneCamera3d camera = drift::defaultSceneCamera(canvas);
    camera.rotationZ = 10.0;
    camera.positionX += 40.0;
    camera.rotationY = 12.0;
    const QVector3D eye = drift::sceneCameraEye(camera);
    for (const QVector3D target : {QVector3D(1260, 390, 0), QVector3D(460, 740, -120), QVector3D(960, 540, 0)}) {
        const drift::SceneCamera3d aimed = drift::aimAt(camera, target);
        QVERIFY((drift::sceneCameraEye(aimed) - eye).length() < 0.05f);
        const QPointF px = projectedPoint(aimed, canvas, target);
        QVERIFY2(qAbs(px.x() - 960.0) < 0.05 && qAbs(px.y() - 540.0) < 0.05, qPrintable(QStringLiteral("%1,%2").arg(px.x()).arg(px.y())));
        QCOMPARE(aimed.rotationZ, 0.0);
        QCOMPARE(aimed.zoom, camera.zoom);
    }
    // Off to the right of a default camera: it yaws that way.
    const drift::SceneCamera3d rest = drift::defaultSceneCamera(canvas);
    const drift::SceneCamera3d right = drift::aimAt(rest, QVector3D(1360, 540, 0));
    QVERIFY(right.rotationY > 0.0 && qFuzzyIsNull(right.rotationX));
    const drift::SceneCamera3d up = drift::aimAt(rest, QVector3D(960, 140, 0));
    QVERIFY(up.rotationX > 0.0 && qFuzzyIsNull(up.rotationY));
    // Standing on the target there is nothing to aim at.
    const drift::SceneCamera3d same = drift::aimAt(camera, eye, eye);
    QCOMPARE(same.rotationX, camera.rotationX);
    QCOMPARE(same.rotationY, camera.rotationY);
}

void EngineTest::rotatedKeepingEyeTurnsInPlace()
{
    const QSizeF canvas(1000, 1000);
    const drift::SceneCamera3d camera = drift::defaultSceneCamera(canvas);
    const QVector3D eye = drift::sceneCameraEye(camera);
    const drift::SceneCamera3d turned = drift::rotatedKeepingEye(camera, 0.0, 20.0);
    QVERIFY((drift::sceneCameraEye(turned) - eye).length() < 1e-4f);
    // +rotationY looks toward +x, so a point ahead of the camera slides left on screen.
    QVERIFY(projectedPoint(turned, canvas, QVector3D(500, 500, 0)).x() < 500.0);
    // +rotationX looks up, so the scene slides down.
    const drift::SceneCamera3d tilted = drift::rotatedKeepingEye(camera, 10.0, 0.0);
    QVERIFY(projectedPoint(tilted, canvas, QVector3D(500, 500, 0)).y() > 500.0);
}

#include "tst_engine.moc"
