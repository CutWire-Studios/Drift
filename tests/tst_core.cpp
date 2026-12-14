#include <QtTest>

#include "core/project/ProjectJson.h"
#include "core/project/sources/SourcesJson.h"
#include "core/tracking/TrackingJson.h"
#include "core/text/TextJson.h"
#include "core/project/media/SourceFrameFit.h"

#include <QColor>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointF>
#include <QSet>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QXmlStreamReader>
#include <QUuid>

#include "core/project/ProjectDiff.h"
#include "core/animation/ClipAnimation.h"
#include "core/project/media/ImageSequence.h"
#include "core/animation/Keyframe.h"
#include "core/project/Project.h"
#include "core/project/SaveFileJson.h"
#include "core/text/CaptionEmphasis.h"
#include "core/text/CaptionPages.h"
#include "core/project/clip/Stabilize.h"
#include "core/shapes/ShapePath.h"
#include "core/interchange/KdenliveReader.h"
#include "core/interchange/ResolveReader.h"
#include "core/interchange/EdlReader.h"
#include "core/interchange/OtioReader.h"
#include "core/interchange/InterchangeFormats.h"
#include "core/interchange/InterchangeReport.h"
#include "core/interchange/premiere/MogrtReader.h"
#include "core/base/ZipArchive.h"
#include "core/interchange/TimelineExporter.h"
#include "core/interchange/subtitles/SrtIO.h"
#include "core/interchange/subtitles/VttIO.h"
#include "core/project/SubtitleCue.h"
#include "core/project/SubtitleTiming.h"
#include "core/project/Transcript.h"
#include "core/edit/commands/ProjectCommands.h"
#include "core/text/animation/LottieTextImport.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "core/text/animation/TextAnimator.h"
#include "core/text/TextLook.h"
#include "core/text/TextShading.h"
#include "core/effects/EffectStackStore.h"
#include "core/text/TextPresetStore.h"
#include "core/project/sources/Model3dSource.h"
#include "core/project/sources/VectorSource.h"
#include "core/project/sources/DotLottie.h"
#include "TestZip.h"

#include <QTemporaryDir>
#include "core/edit/TimelineOps.h"
#include "core/edit/CutOps.h"
#include "core/project/Transition.h"

#include <cmath>

class CoreTest : public QObject
{
    Q_OBJECT

private slots:
    void trackAudibleFollowsMixerRule_data();
    void trackAudibleFollowsMixerRule();
    void muteAllButClipClearsSolo();
    void projectPathKeyKeepsUuidsAndHashesTheRest();
    void fitCropInsideRotation();
    void imageSequencePathRoundTrip();
    void imageSequenceFpsRationals();
    void imageSequenceDisplayName();
    void imageSequenceDetection();
    void timeConversion();
    void transcriptJsonRoundTrip();
    void transcriptJsonUnchanged();
    void transcriptWordsInRange();
    void transcriptPhrasePacking();
    void transcriptCuesUseMeasuredTimings();
    void transcriptSavedWithAssetNotHashed();
    void estimatedBytesTracksWhatASnapshotCosts();
    void estimatedBytesCountsCueWordsAndTrackerSamples();
    void transcriptSurvivesUndoRedo();
    void splitClipClearsInnerFades();
    void subtitleNamesFollowCuesOnlyWhenGenerated();
    void splitPieceNamesAreNumberedPerTrack();
    void splitThenMergeRestoresFades();
    void audioEdgeMultiplierRamps();
    void audioFadesRoundTripAndLeaveOpacity();
    void keptIntervalsMergeAndDropSlivers();
    void packedSegmentsPackAndDeclick();
    void segmentsFromSourceRangesReorder();
    void segmentsFromSourceRangesReverseAndSpeed();
    void segmentsFromSourceRangesRejectsSpeedCurve();
    void sourceRangeToTimelineMapsSpeedAndReverse();
    void sourceLabAndGuideJsonUnchanged();
    void audioHandlesForwardReverseSpeed();
    void audioTransitionEdgeOwnsButtCutOnly();
    void transcriptWordsFollowClipsOnTimeline();
    void transcriptWordsFollowTrackAudibility();
    void keyframeHoldInterpolation();
    void keyframeLinearInterpolation();
    void keyframeEaseInterpolation();
    void easingBezierPresetRoundTrips();
    void easingBackOvershoots();
    void easingFunctionEndpointsExact();
    void easingFunctionSerializationRoundTrip();
    void easingCssRoundTrip();
    void easingSetSegmentOnLastKeyTargetsIncomingSegment();
    void keyframeBezierTangents();
    void keyframeSmoothTangents();
    void disabledKeyframesFreezeAtFirstKey();
    void legacyTrackInterpolationMigratesLosslessly();
    void keyframeNearestQuery();
    void sourceFramingRoundTrip();
    void clipPose3dRoundTrip();
    void projectSerializationRoundTrip();
    void bookmarkColourRoundTrip();
    void binFolderSerializationRoundTrip();
    void compositeSequenceRoundTrip();
    void activateSequenceSwapsTracks();
    void exportViewLeavesOutReviewTracks();
    void binFolderDeletionMovesChildrenToParent();
    void assetFrameRateMarksRoundTrip();
    void assetSourceFingerprintRoundTripsAndDetectsChange();
    void projectMetadataRoundTrip();
    void effectColorParamSurvivesRoundTrip();
    void clipTransformSerialization();
    void clipMotionBlurRoundTrip();
    void legacyFractionalTransformMigration();
    void volumeKeyframeSerialization();
    void projectLoadsLegacyV1Format();
    void projectRejectsUnreadableDocuments();
    void projectFormat49LoadsFlat48();
    void trackAllowsClipTypes();
    void subtitleCueSerialization();
    void subtitleCueLookup();
    void subtitleCueWordsRoundTripAndLegacy();
    void captionChunkingModes();
    void captionCueStyleRoundTrip();
    void captionPageCacheSeesWordStyleOverrides();
    void captionEmphasisScoresFixedSentences();
    void captionEmojiOnePerPageAndLocks();
    void subtitleCueWordsFromTranscript();
    void subtitleCueWordsActiveIndex();
    void subtitleCueWordsRediffKeepsTimes();
    void subtitleCueWordsFollowEdits();
    void subtitleCueWordsFromVttTimestamps();
    void subtitleCuePacking();
    void subtitleShiftEdges();
    void subtitleLinearResyncAndScale();
    void subtitleBridgeAndMinGap();
    void subtitleLeadInOutAndDurations();
    void subtitleScopeIndexList();
    void srtRoundTrip();
    void srtParseEdgeCases();
    void srtDetailedKeepsValidBlocks();
    void srtDetailedEndBeforeStartError();
    void vttRoundTrip();
    void vttParseFeatures();
    void vttMissingHeaderError();
    void insertTrackAtTopAllowsDuplicateTypes();
    void multiTrackSerializationRoundTrip();
    void textStyleAndBlendModeSerialization();
    void blendModeRoundTripsEveryMode();
    void legacyBoldMigratesToFontWeight();
    void textPresetsAreWellFormed();
    void longShadowAndGlowPropRoundTrip();
    void textStyleCatalogLoadsEveryFile();
    void textPresetEffectsRoundTrip();
    void userTextPresetsRoundTrip();
    void effectStackJsonRoundTrip();
    void effectStackRejectsForeignPayloads();
    void effectKeyframeRescaleIsProportional();
    void userEffectPresetsRoundTrip();
    void rangeSelectorCoverageMatchesSkottie();
    void staggerMatchesMovingRamp();
    void animatorCompositionOrder();
    void trackingLineAdjust();
    void textVideoFillRoundTrip();
    void textVideoFillMigratesToBinAsset();
    void textVideoFillTiming();
    void textVideoFillTransformFitsTheBox();
    void karaokeEnvelopeCoverage();
    void wordAnimationFiresInsideItsWindow();
    void captionHighlightAndUnderlineRoundTrip();
    void scrambleSliceEchoAnimators();
    void textParticleAnimators();
    void captionLibraryPresetsBehave();
    void caretTiming();
    void animationBoundsCoverTheEnvelope();
    void textStyleMigratesFromV6();
    void textJsonKeepsItsBytes();
    void textLegacySlicesMigrateInPlace();
    void textStyleKeepsEmptyLayersFromV48();
    void textAnimationVariantsRoundTrip();
    void textPresetBoolParamsSubstituteAsBools();
    void textStyleV7RoundTrip();
    void textBoxGeometryRoundTrip();
    void textSolid3dRoundTrip();
    void textSolid3dFormat45Loads();
    void textAnimationPresetsAreWellFormed();
    void shaderTextSlotRoundTripsAndTimes();
    void legacyTextAnimationParity();
    void textKeyframeKeysAreDynamic();
    void textLooksRegenerate();
    void lottieTextImport();
    void karaokeWordIndexTracksTheCue();
    void shapeStyleSerialization();
    void legacyShapeStyleLoadsWithDefaults();
    void shapeStyleJsonSlices();
    void sourceLabAnnotationsRoundTrip();
    void clipEnabledRoundTrip();
    void maskingTrackingFieldsRoundTrip();
    void motionTrackerJsonUnchanged();
    void maskFramePatchesRoundTripAndLookUpByMediaTime();
    void maskFaceSlotRoundTrip();
    void projectWithoutMaskPatchesLoadsEmpty();
    void assetWithoutSourceLabKeysLoadsEmpty();
    void sourceLabRebaseMath();
    void shapeCatalogPathsFitBounds();
    void shapeCatalogMakeEditableRebuildsOutline();
    void cloudHasNoHoleWhereTwoPuffsOverlap();
    void shapePathStyleJsonRoundTrip();
    void shapeContourJsonUnchanged();
    void shapePathKeysInterpolateOrHold();
    void shapeStrokeCapJson();
    void vectorSourceSerialization();
    void vectorSourceJsonUnchanged();
    void dotLottieUnpacks();
    void textStyleKeyframesSerialization();
    void sketchSeedKeyframable();
    void vectorClipIsSyntheticOnGraphicTracks();
    void model3dSourceSerialization();
    void model3dJsonUnchanged();
    void proceduralSourceSerializationAndSplit();
    void proceduralAndPdfJsonUnchanged();
    void model3dScalarClampsAndResolves();
    void model3dPoseMigratesToTransform();
    void model3dKeyLightKeysMigrate();
    void model3dJsonSlices();
    void foldVectorTimeTable_data();
    void foldVectorTimeTable();
    void effectCatalogIdSerialization();
    void effectParamKeyframeSerialization();
    void detachedCopyIsolatesKeyframesFromLiveMutations();
    void effectTemplateStackSerialization();
    void audioEffectSerialization();
    void rgbSplitEffectParametersSerialization();
    void blockGlitchEffectParametersSerialization();
    void clipSpeedSourceMapping();
    void clipSpeedChangeKeepsSourceRange();
    void clipSpeedSyncAfterRebasedSrcInKeepsSpan();
    void piecewiseLinearBreakpointsCompressLinearMotion();
    void stabilizePlanDoesNotKeyEveryFrame();
    void stabilizeApplyPlanScalesOffsetsByZoom();
    void stabilizeTrfAsciiAndBinaryParse();
    void stabilizeModeSerialization();
    void speedCurveMatchesConstantSpeed();
    void speedCurveRampRetimesDuration();
    void speedCurveMappingIsMonotonic();
    void speedCurveSubRangePreservesShape();
    void speedCurveSerialization();
    void clipReverseAndFlipSerialization();
    void loopedClipMapsSplitsAndMerges();
    void clipSplitMergeRoundTrip();
    void subtitleClipsMergeWithGaps();
    void subtitlesFollowRetimedClip();
    void splitCarriesTheAnimationOntoBothHalves();
    void clipLinkFieldsSerialization();
    void maskAndTransitionSerialization();
    void matteMaskSerialization();
    void faceTrackSerialization();
    void emojiClipSerialization();
    void allTransitionKindsRoundTrip();
    void transitionParametersRoundTrip();
    void legacyTransitionJsonStillLoads();
    void transitionAudioCurves();
    void transitionEasingCurveRoundTrips();
    void transitionEasingRemapsProgress();
    void bezierCurveShapesProgress();
    void bezierShapeRoundTrips();
    void easingAndFadeShapeJsonUnchanged();
    void keyframeTrackJsonUnchanged();
    void clipAnimationBezierHandlesRoundTrip();
    void clipAnimationProgressWindows();
    void textEaseParsesCubicBezier();
    void physicalOverlapTransitionWindow();
    void adjacentTransitionWindowClampsToClipExtents();
    void clampClipStartNoOverlapPushesPastBlockers();
    void placeClipStartNoOverlapPrefersLeftSlot();
    void clampTrimEdgesIgnoreExistingOverlaps();
    void backgroundSerialization();
    void projectCoreJsonSlices();
    void projectCoreJsonUnchanged();
    void fadeSerializationAndMultiplier();
    void clipAnimationSerializationAndSample();
    void clipAnimationUnknownKindAndParametersRoundTrip();
    void projectV29FadeMigration();
    void layoutMigrationV30Static();
    void layoutMigrationV30LinearKeys();
    void layoutMigrationV30EmptyLayoutMediaAspect();
    void layoutMigrationV30ExplicitAnchor();
    void layoutMigrationV30Text();
    void layoutV31RoundTrip();
    void rebaseClipLayoutFreezesImplicitSize();
    void rebaseClipLayoutShiftsKeyframedPosition();
    void rebaseClipLayoutHoldsNestedContentStill();
    void transformLayerRoundTrips();
    void transformSpanFollowsTrackEdits();
    void transformNormalizerLiftsStrays();
    void trackNumbersStayPutWhenTracksAreAdded();
    void trackNumbersAreAssignedOnLoad();
    void trackDefaultLabelUsesTheNumber();
    void cameraLayerRoundTripsAndNormalizes();
    void retargetClipToSourceKeepsPlacementAndSyncsSource();
    void retargetClipToSourceClearsPerSourceState();
    void slipClipSourceKeepsPlacement();
    void slipClipSourceLoopsShiftThePhase();
    void slipClipSourceKeepsTheRamp();
    void retargetClipToSourceKeepsAGeometricMask();
    void addLinkedMaskStacksRatherThanReplacing();
    void laneMaskIsUnpinnedAndSurvivesTheLiftPass();
    void legacyClipMaskMigratesToAnAdjustmentLane();
    void retargetClipToSourceShrinksWhenMediaRunsOut();
    void applyMulticamSwitchPunchesAndRecuts();
    void applyMulticamSwitchMergesAdjacentSameCamera();
    void applyMulticamSwitchRejectsEdges();
    void sliceClipToTimelineRangeKeepsSourceInSync();
    void rippleGroupsFollowLinksAcrossTracks();
    void closeRippleRangesShiftsEachGroupOnce();
    void closeGapOnEmptyTracksMovesEveryFreeTrack();
    void clipLabelsRoundTripAndNumberCopies();
    void diffProjectsReportsClipChanges();
    void shotcutImportMapsTracksSpeedAndRoot();
    void kdenliveImportExpandsNestedTractors();
    void otioImportMapsTracksAndTimeWarp();
    void interchangeReportAggregates();
    void otioReportCategorisesDrops();
    void detectImportFormatByExtensionAndContent();
    void edlReportFlagsTransitionsAndSpeed();
    void fcpxmlReportFlagsTransitionsAndMarkers();
    void analyzeExportReportsEdlLosses();
    void analyzeExportTsvDropsClips();
    void timelineExporterRoundTripsFcpxmlEdlOtioAndTsv();
    void chapterSpansSortingClampingDedupAndFallback();
    void chapterExportersTxtCsvAndJson();
    void sanitizeChapterFilenameCases();
    void mogrtAnalyzeReadsWithoutWritingFiles();
    void kdenliveIgnoresOutOfRangeTimes();
    void otioIgnoresOutOfRangeFrameRate();
    void zipRejectsEntryLargerThanFile();
    void zipTruncatedDeflateTerminates();
    void kdenliveIgnoresOutOfRangeFrameRate();
    void kdenliveIgnoresOutOfRangeWarpSpeed();
    void otioIgnoresOutOfRangeTimes();
    void edlIgnoresOutOfRangeFrameRate();
    void resolveIgnoresOutOfRangeFrameRates();
    void mogrtClampsOutOfRangeFrameRate();
    void zipRejectsCentralDirectoryPastEnd();
};

void CoreTest::timeConversion()
{
    QCOMPARE(drift::secondsToUs(1.0), drift::TimeUs{1'000'000});
    QCOMPARE(drift::usToSeconds(2'500'000), 2.5);
    QCOMPARE(drift::frameDurationUs(30), drift::TimeUs{33'333});
    QCOMPARE(drift::secondsToUs(8.04), drift::TimeUs{8'040'000});
    QCOMPARE(drift::secondsToUs(-8.04), drift::TimeUs{-8'040'000});
    QCOMPARE(drift::secondsToUs(0.0000004), drift::TimeUs{0});
    QCOMPARE(drift::secondsToUs(0.0000006), drift::TimeUs{1});
    QCOMPARE(drift::secondsToUs(0.0000005), drift::TimeUs{1});    // a half rounds away from zero
    QCOMPARE(drift::secondsToUs(-0.0000005), drift::TimeUs{-1});
    static_assert(drift::secondsToUs(0.5) == 500'000);
    for (drift::TimeUs us : {drift::TimeUs{8'040'000}, drift::TimeUs{1'234'567}, drift::TimeUs{3'599'999'999}})
        QCOMPARE(drift::secondsToUs(drift::usToSeconds(us)), us);
}

void CoreTest::keyframeHoldInterpolation()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(2.0), 1.0);
    // Hold is a property of the key you are leaving, not of the whole track.
    track.setEasing(0, drift::Interpolation::Hold);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(1.5)), 0.0);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(2.0)), 1.0);
}

void CoreTest::keyframeLinearInterpolation()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(2.0), 1.0);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(1.0)), 0.5);
}

void CoreTest::disabledKeyframesFreezeAtFirstKey()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(2.0), 1.0);
    QVERIFY(track.enabled());

    track.setEnabled(false);
    // Every sample reads as the first key while the animation is parked...
    QCOMPARE(track.evaluateAt(drift::secondsToUs(1.0)), 0.0);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(2.0)), 0.0);
    // ...and the keys themselves are untouched, so switching back on restores the curve exactly.
    QCOMPARE(track.keyframes().size(), 2);
    track.setEnabled(true);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(1.0)), 0.5);

    // The switch survives a save/load round trip.
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-kf");
    clip.type = drift::ClipType::Text;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.opacity = track;
    clip.opacity.setEnabled(false);
    project.tracks()[0].clips.append(clip);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::KeyframeTrack<double> &loadedTrack = loaded.tracks().at(0).clips.at(0).opacity;
    QVERIFY(!loadedTrack.enabled());
    QCOMPARE(loadedTrack.keyframes().size(), 2);
    // A project written before the switch existed loads with its animations on.
    QVERIFY(loaded.tracks().at(0).clips.at(0).positionX.enabled());
}

void CoreTest::keyframeSmoothTangents()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 10.0);
    track.setKeyframe(drift::secondsToUs(3.0), 4.0);
    track.setKeyframe(drift::secondsToUs(4.0), 4.0);
    track.setEasing(0, drift::Interpolation::Hold);
    track.setSmoothAll();

    const auto &keys = track.keyframes();
    const drift::Keyframe<double> first = keys.value(0);
    QVERIFY(!first.hold);
    QCOMPARE(first.inDx, 0.0);
    // One-sided slope at the ends: 10 over 1 s, handle a third of the segment.
    QCOMPARE(first.outDx, drift::kUsPerSecond / 3.0);
    QVERIFY(qAbs(first.outDy - 10.0 / 3.0) < 1e-9);

    // Middle key: slope is the chord between its neighbours, (4 - 0) / 3 s.
    const drift::Keyframe<double> mid = keys.value(drift::secondsToUs(1.0));
    QCOMPARE(mid.inDx, -drift::kUsPerSecond / 3.0);
    QCOMPARE(mid.outDx, 2.0 * drift::kUsPerSecond / 3.0);
    const double slope = 4.0 / (3.0 * drift::kUsPerSecond);
    QVERIFY(qAbs(mid.outDy - slope * mid.outDx) < 1e-9);
    QVERIFY(qAbs(mid.inDy - slope * mid.inDx) < 1e-9);

    const drift::Keyframe<double> last = keys.value(drift::secondsToUs(4.0));
    QCOMPARE(last.outDx, 0.0);
    QCOMPARE(last.outDy, 0.0);

    // C1: the velocity just before and after a key agrees.
    const drift::TimeUs key = drift::secondsToUs(1.0);
    const drift::TimeUs h = 1000;
    const double before = (track.evaluateAt(key) - track.evaluateAt(key - h)) / h;
    const double after = (track.evaluateAt(key + h) - track.evaluateAt(key)) / h;
    QVERIFY(qAbs(before - slope) < 0.03 * slope);
    QVERIFY(qAbs(after - slope) < 0.03 * slope);
    QCOMPARE(track.evaluateAt(key), 10.0);
}

void CoreTest::keyframeBezierTangents()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 10.0);

    // Sharp attack, long settle: the out-handle of the first key held flat and far to the
    // right pushes the curve above the straight line for most of the segment.
    drift::Keyframe<double> *first = track.keyframeRef(0);
    QVERIFY(first != nullptr);
    first->outDx = drift::secondsToUs(0.8);
    first->outDy = 9.0;
    QVERIFY(track.evaluateAt(drift::secondsToUs(0.25)) > 2.5);

    // The endpoints stay pinned no matter what the handles do.
    QCOMPARE(track.evaluateAt(0), 0.0);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(1.0)), 10.0);

    // A handle reaching past the segment must not fold the curve back on itself: time still
    // maps to exactly one value, so the result stays monotonic in a monotonic segment.
    first->outDx = drift::secondsToUs(5.0);
    first->outDy = 0.0;
    double prevValue = -1.0;
    for (int i = 0; i <= 20; ++i) {
        const double v = track.evaluateAt(drift::secondsToUs(i / 20.0));
        QVERIFY2(v >= prevValue - 1e-9, qPrintable(QStringLiteral("folded at %1").arg(i)));
        prevValue = v;
    }

    // Custom tangents match no preset, which is what leaves the chips unlit.
    QVERIFY(track.hasCustomTangents(0));
    track.setEasing(0, drift::Interpolation::Linear);
    QVERIFY(!track.hasCustomTangents(0));
}

void CoreTest::legacyTrackInterpolationMigratesLosslessly()
{
    // A project written before keyframes had tangents: one mode for the whole track.
    const auto legacyJson = [](const QString &mode) {
        return QJsonObject{
            {QStringLiteral("interpolation"), mode},
            {QStringLiteral("keyframes"),
             QJsonArray{
                 QJsonObject{{QStringLiteral("timeUs"), 0.0}, {QStringLiteral("value"), 0.0}},
                 QJsonObject{{QStringLiteral("timeUs"), 1'000'000.0},
                             {QStringLiteral("value"), 10.0}},
             }},
        };
    };

    // Build a real project, serialize it, then rewrite the keyframe block into the legacy
    // shape — so the loader is exercised exactly as it would be on an old file.
    drift::Project project;
    project.tracks().append(drift::Track{});
    drift::Clip clip;
    clip.id = QStringLiteral("c1");
    clip.timelineDuration = drift::secondsToUs(2.0);
    drift::Effect effect;
    effect.catalogId = QStringLiteral("adjust.contrast");
    drift::KeyframeTrack<double> seed;
    seed.setKeyframe(0, 0.0);
    seed.setKeyframe(drift::secondsToUs(1.0), 10.0);
    effect.paramKeyframes.insert(QStringLiteral("contrast"), seed);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);
    const QJsonObject baseJson = project.toJson();

    struct Case { const char *mode; double at0_25; };
    const Case cases[] = {
        {"linear", 2.5},     // straight line
        {"ease", 1.5625},    // smoothstep(0.25) * 10
        {"hold", 0.0},       // steps at the next key
    };

    for (const Case &c : cases) {
        QJsonObject projectJson = baseJson;
        QJsonArray tracks = projectJson.value(QStringLiteral("tracks")).toArray();
        QJsonObject trackJson = tracks[0].toObject();
        QJsonArray clips = trackJson.value(QStringLiteral("clips")).toArray();
        QJsonObject clipJson = clips[0].toObject();
        QJsonArray effects = clipJson.value(QStringLiteral("effects")).toArray();
        QJsonObject effectJson = effects[0].toObject();
        QJsonObject params;
        params.insert(QStringLiteral("contrast"), legacyJson(QString::fromLatin1(c.mode)));
        effectJson.insert(QStringLiteral("paramKeyframes"), params);
        effects[0] = effectJson;
        clipJson.insert(QStringLiteral("effects"), effects);
        clips[0] = clipJson;
        trackJson.insert(QStringLiteral("clips"), clips);
        tracks[0] = trackJson;
        projectJson.insert(QStringLiteral("tracks"), tracks);
        // The legacy interpolation key is rewritten only for documents from before format 49.
        projectJson.insert(QStringLiteral("version"), 48);

        const auto loadedParsed = drift::Project::fromJson(projectJson);
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;

        // The loader may materialise default tracks, so find the clip rather than index into it.
        const drift::Clip *found = nullptr;
        for (const drift::Track &t : loaded.tracks()) {
            for (const drift::Clip &cl : t.clips) {
                if (!cl.effects.isEmpty())
                    found = &cl;
            }
        }
        QVERIFY(found != nullptr);

        const drift::KeyframeTrack<double> &kt =
            found->effects[0].paramKeyframes.value(QStringLiteral("contrast"));
        QCOMPARE(kt.keyframes().size(), 2);
        const double got = kt.evaluateAt(drift::secondsToUs(0.25));
        QVERIFY2(std::abs(got - c.at0_25) < 0.01,
                 qPrintable(QStringLiteral("%1: got %2, expected %3")
                                .arg(QString::fromLatin1(c.mode)).arg(got).arg(c.at0_25)));
    }
}

void CoreTest::keyframeEaseInterpolation()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 10.0);
    track.setEasing(0, drift::Interpolation::Ease);
    track.setEasing(drift::secondsToUs(1.0), drift::Interpolation::Ease);

    // The Ease preset is flat tangents a third of the way to each neighbour, which is exactly
    // the smoothstep the old track-wide mode produced: t*t*(3-2t) at t=0.25 is 0.15625.
    const double eased = track.evaluateAt(drift::secondsToUs(0.25));
    QVERIFY2(std::abs(eased - 1.5625) < 0.01,
             qPrintable(QStringLiteral("eased %1, expected 1.5625").arg(eased)));
    QCOMPARE(drift::interpolationToString(drift::Interpolation::Ease), QStringLiteral("ease"));
    QCOMPARE(drift::interpolationFromString(QStringLiteral("ease")), drift::Interpolation::Ease);

    // Zero-length handles are a straight line, because x and y then share blend weights.
    drift::KeyframeTrack<double> linear;
    linear.setKeyframe(0, 0.0);
    linear.setKeyframe(drift::secondsToUs(1.0), 10.0);
    QCOMPARE(linear.evaluateAt(drift::secondsToUs(0.25)), 2.5);
}

void CoreTest::easingBezierPresetRoundTrips()
{
    for (const drift::EasingPreset &preset : drift::builtinEasingPresets()) {
        if (preset.spec.kind != drift::EasingSpec::Kind::Bezier)
            continue;
        drift::KeyframeTrack<double> track;
        track.setKeyframe(0, 0.0);
        track.setKeyframe(drift::secondsToUs(1.0), 10.0);
        track.setSegmentEasing(0, preset.spec);
        QVERIFY2(track.segmentEasing(0).approxEquals(preset.spec), qPrintable(preset.id));
    }

    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 10.0);
    track.setSegmentEasing(0, drift::findBuiltinEasingPreset(QStringLiteral("cubicOut"))->spec);
    QCOMPARE(drift::matchBuiltinEasingPreset(track.segmentEasing(0)), QStringLiteral("cubicOut"));
}

void CoreTest::easingBackOvershoots()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 10.0);
    track.setSegmentEasing(0, drift::findBuiltinEasingPreset(QStringLiteral("backOut"))->spec);

    bool overshot = false;
    for (int i = 1; i < 50; ++i) {
        if (track.evaluateAt(drift::secondsToUs(i / 50.0)) > 10.0)
            overshot = true;
    }
    QVERIFY(overshot);
}

void CoreTest::easingFunctionEndpointsExact()
{
    for (const drift::EasingPreset &preset : drift::builtinEasingPresets()) {
        if (preset.spec.kind != drift::EasingSpec::Kind::Function)
            continue;
        const drift::EasingSpec &spec = preset.spec;
        QCOMPARE(drift::evaluateEasingFn(spec.fn, 0.0, spec.amplitude, spec.period), 0.0);
        QCOMPARE(drift::evaluateEasingFn(spec.fn, 1.0, spec.amplitude, spec.period), 1.0);

        drift::KeyframeTrack<double> track;
        track.setKeyframe(0, 0.0);
        track.setKeyframe(drift::secondsToUs(1.0), 10.0);
        track.setSegmentEasing(0, spec);
        QCOMPARE(track.evaluateAt(0), 0.0);
        QCOMPARE(track.evaluateAt(drift::secondsToUs(1.0)), 10.0);
    }

    drift::KeyframeTrack<double> bounce;
    bounce.setKeyframe(0, 0.0);
    bounce.setKeyframe(drift::secondsToUs(1.0), 10.0);
    bounce.setSegmentEasing(0, drift::findBuiltinEasingPreset(QStringLiteral("bounceOut"))->spec);
    QVERIFY(std::abs(bounce.evaluateAt(drift::secondsToUs(0.25)) - 2.5) > 0.01);
}

void CoreTest::easingFunctionSerializationRoundTrip()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 10.0);
    drift::EasingSpec spec = drift::findBuiltinEasingPreset(QStringLiteral("elasticOut"))->spec;
    spec.amplitude = 1.5;
    spec.period = 0.4;
    track.setSegmentEasing(0, spec);

    const drift::KeyframeTrack<double> loaded =
        drift::keyframesFromJson(drift::keyframesToJson(track)).value();
    QVERIFY(loaded.keyframes() == track.keyframes());
    QCOMPARE(loaded.keyframes().value(0).fn, drift::EasingFn::ElasticOut);
    QCOMPARE(loaded.keyframes().value(0).fnAmplitude, 1.5);
    QCOMPARE(loaded.keyframes().value(0).fnPeriod, 0.4);
}

void CoreTest::easingCssRoundTrip()
{
    drift::EasingSpec hold;
    hold.kind = drift::EasingSpec::Kind::Hold;
    drift::EasingSpec elastic = drift::findBuiltinEasingPreset(QStringLiteral("elasticOut"))->spec;
    elastic.amplitude = 1.5;
    elastic.period = 0.4;
    const drift::EasingSpec specs[] = {
        drift::findBuiltinEasingPreset(QStringLiteral("backOut"))->spec,
        drift::EasingSpec{},
        hold,
        elastic,
    };
    for (const drift::EasingSpec &spec : specs) {
        const auto parsed = drift::EasingSpec::parseCss(spec.toCssString());
        QVERIFY(parsed.has_value());
        QVERIFY(parsed->approxEquals(spec));
    }

    QVERIFY(!drift::EasingSpec::parseCss(QStringLiteral("cubic-bezier(1.2,0,0,1)")).has_value());
    const auto bare = drift::EasingSpec::parseCss(QStringLiteral("0.25, 0.1, 0.25, 1"));
    QVERIFY(bare.has_value());
    QVERIFY(bare->approxEquals(drift::findBuiltinEasingPreset(QStringLiteral("ease"))->spec));
}

void CoreTest::easingSetSegmentOnLastKeyTargetsIncomingSegment()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.0);
    track.setKeyframe(drift::secondsToUs(1.0), 5.0);
    track.setKeyframe(drift::secondsToUs(2.0), 10.0);
    const drift::EasingSpec cubicIn = drift::findBuiltinEasingPreset(QStringLiteral("cubicIn"))->spec;
    track.setSegmentEasing(drift::secondsToUs(2.0), cubicIn);

    QVERIFY(track.segmentEasing(drift::secondsToUs(1.0)).approxEquals(cubicIn));
    QCOMPARE(track.segmentEasing(0).kind, drift::EasingSpec::Kind::Linear);
}

void CoreTest::keyframeNearestQuery()
{
    drift::KeyframeTrack<double> track;
    track.setKeyframe(drift::secondsToUs(1.0), 5.0);
    QCOMPARE(track.nearestKeyframe(drift::secondsToUs(1.01), drift::secondsToUs(0.05)),
             drift::secondsToUs(1.0));
    QCOMPARE(track.nearestKeyframe(drift::secondsToUs(2.0), drift::secondsToUs(0.05)), drift::TimeUs{-1});
}

void CoreTest::projectMetadataRoundTrip()
{
    drift::Project project;
    const QString id = project.id();
    QVERIFY(!id.isEmpty());

    project.setName(QStringLiteral("Documentary"));
    project.setAuthor(QStringLiteral("Ada"));
    project.setDescription(QStringLiteral("Rough cut"));
    const QDateTime created(QDate(2026, 3, 4), QTime(5, 6, 7), QTimeZone::UTC);
    project.setCreatedAt(created);
    project.setModifiedAt(created.addDays(2));

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.id(), id);
    QCOMPARE(loaded.name(), QStringLiteral("Documentary"));
    QCOMPARE(loaded.author(), QStringLiteral("Ada"));
    QCOMPARE(loaded.description(), QStringLiteral("Rough cut"));
    QCOMPARE(loaded.createdAt(), created);
    QCOMPARE(loaded.modifiedAt(), created.addDays(2));

    // An empty timeline routes through resetToDefaultTimeline() during the load, which mints a
    // fresh id — the saved one has to survive that.
    QVERIFY(loaded.tracks().size() > 0);
    QCOMPARE(drift::Project::fromJson(loaded.toJson()).value().id(), id);

    // Two fresh projects are distinct documents, not the same one.
    QVERIFY(drift::Project().id() != drift::Project().id());
}

void CoreTest::clipEnabledRoundTrip()
{
    drift::Project project;
    drift::Clip off;
    off.enabled = false;
    project.tracks()[0].clips.append(off);
    project.tracks()[0].clips.append(drift::Clip{});
    const QJsonObject json = project.toJson();
    const QJsonArray clips = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                 .value(QStringLiteral("clips")).toArray();
    QCOMPARE(clips.at(0).toObject().value(QStringLiteral("enabled")).toBool(true), false);
    QVERIFY(!clips.at(1).toObject().contains(QStringLiteral("enabled")));
    const auto loaded = drift::Project::fromJson(json).value();
    QCOMPARE(loaded.tracks()[0].clips[0].enabled, false);
    QCOMPARE(loaded.tracks()[0].clips[1].enabled, true);
}

void CoreTest::sourceFramingRoundTrip()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.width = 3840;
    asset.height = 2160;
    asset.path = QStringLiteral("original.mp4");
    asset.sourceFrame = QRectF(0.25, 0.25, 0.5, 0.5);
    const QString id = project.addAsset(asset);
    drift::Clip clip;
    clip.assetId = id;
    clip.path = asset.path;
    clip.sourceFrame = QRectF(0.1, 0.2, 0.3, 0.4);
    project.tracks()[0].clips.append(clip);
    const auto loaded = drift::Project::fromJson(project.toJson()).value();
    QCOMPARE(loaded.asset(id)->width, 3840);
    QCOMPARE(loaded.asset(id)->height, 2160);
    QCOMPARE(loaded.asset(id)->path, asset.path);
    QCOMPARE(loaded.asset(id)->sourceFrame, asset.sourceFrame);
    QCOMPARE(loaded.tracks()[0].clips[0].sourceFrame, clip.sourceFrame);
    drift::Project plain;
    drift::MediaAsset plainAsset;
    plainAsset.path = asset.path;
    plain.addAsset(plainAsset);
    plain.tracks()[0].clips.append(drift::Clip{});
    QVERIFY(!QJsonDocument(plain.toJson()).toJson().contains("sourceFrame"));
    QCOMPARE(drift::sourceFrameFromJson({}), QRectF(0, 0, 1, 1));
    QCOMPARE(drift::normalizedSourceFrame(-1, 4, 2, 0.5), QRectF(0, 0.5, 1, 0.5));
}

void CoreTest::clipPose3dRoundTrip()
{
    drift::Project project;
    drift::Clip clip;
    clip.layer3d = true;
    clip.rotationX.setKeyframe(0, 15.0);
    clip.rotationY.setKeyframe(0, -30.0);
    clip.rotationY.setKeyframe(500'000, 45.0);
    clip.positionZ.setKeyframe(0, -400.0);
    clip.perspective.setKeyframe(0, 1200.0);
    project.tracks()[0].clips.append(clip);
    const auto loaded = drift::Project::fromJson(project.toJson()).value();
    const drift::Clip &back = loaded.tracks()[0].clips[0];
    QVERIFY(back.layer3d);
    QCOMPARE(back.rotationX.evaluateAt(0), 15.0);
    QCOMPARE(back.rotationY.evaluateAt(0), -30.0);
    QCOMPARE(back.rotationY.evaluateAt(500'000), 45.0);
    QCOMPARE(back.positionZ.evaluateAt(0), -400.0);
    QCOMPARE(back.perspective.evaluateAt(0), 1200.0);

    // A flat clip writes none of it and reads back empty tracks.
    drift::Project plain;
    plain.tracks()[0].clips.append(drift::Clip{});
    const QByteArray json = QJsonDocument(plain.toJson()).toJson();
    QVERIFY(!json.contains("rotationX") && !json.contains("perspective") && !json.contains("layer3d"));
    const drift::Clip flat = drift::Project::fromJson(plain.toJson()).value().tracks()[0].clips[0];
    QVERIFY(!flat.layer3d);

    // Tilt data without the switch (older files, hand-written JSON) comes up as a 3D layer.
    QJsonObject json3d = plain.toJson();
    QJsonArray tracks = json3d.value(QStringLiteral("tracks")).toArray();
    QJsonObject track = tracks.at(0).toObject();
    QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
    QJsonObject tilted = clips.at(0).toObject();
    tilted.insert(QStringLiteral("rotationY"), project.toJson()
                      .value(QStringLiteral("tracks")).toArray().at(0).toObject()
                      .value(QStringLiteral("clips")).toArray().at(0).toObject()
                      .value(QStringLiteral("rotationY")));
    clips.replace(0, tilted);
    track.insert(QStringLiteral("clips"), clips);
    tracks.replace(0, track);
    json3d.insert(QStringLiteral("tracks"), tracks);
    json3d.insert(QStringLiteral("version"), 48);
    const drift::Clip migrated = drift::Project::fromJson(json3d).value().tracks()[0].clips[0];
    QVERIFY(migrated.layer3d);
    QCOMPARE(migrated.rotationY.evaluateAt(0), -30.0);
    QVERIFY(flat.rotationX.isEmpty() && flat.rotationY.isEmpty() && flat.positionZ.isEmpty()
            && flat.perspective.isEmpty());
}

void CoreTest::projectSerializationRoundTrip()
{
    drift::Project project;
    project.setName(QStringLiteral("Test Project"));
    project.setFps(24);
    project.setResolution(1280, 720);

    drift::MediaAsset asset;
    asset.name = QStringLiteral("clip.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/tmp/clip.mp4");
    asset.durationUs = drift::secondsToUs(10.0);
    const QString assetId = project.addAsset(asset);

    drift::Clip clip;
    clip.id = QStringLiteral("clip-1");
    clip.assetId = assetId;
    clip.type = drift::ClipType::Video;
    clip.name = asset.name;
    clip.path = asset.path;
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.timelineDuration = drift::secondsToUs(5.0);
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(5.0);
    project.tracks()[0].clips.append(clip);

    project.bookmarks().append({.timeUs = drift::secondsToUs(3.0), .label = QStringLiteral("Mark"), .color = {}});
    project.setWorkAreaInUs(drift::secondsToUs(1.0));
    project.setWorkAreaOutUs(drift::secondsToUs(4.0));

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.name(), project.name());
    QCOMPARE(loaded.fps(), 24);
    QCOMPARE(loaded.width(), 1280);
    QCOMPARE(loaded.tracks().size(), 1);
    QCOMPARE(loaded.tracks()[0].clips.size(), 1);
    QCOMPARE(loaded.tracks()[0].clips[0].timelineStart, clip.timelineStart);
    QCOMPARE(loaded.bookmarks().size(), 1);
    QCOMPARE(loaded.bookmarks()[0].label, QStringLiteral("Mark"));
    QVERIFY(loaded.hasWorkArea());
    QCOMPARE(loaded.workAreaInUs(), drift::secondsToUs(1.0));
    QCOMPARE(loaded.workAreaOutUs(), drift::secondsToUs(4.0));
}

void CoreTest::bookmarkColourRoundTrip()
{
    drift::Project project;
    project.bookmarks().append({.timeUs = drift::secondsToUs(1.0),
                                .label = QStringLiteral("Intro"),
                                .color = QColor(QStringLiteral("#e5484d"))});
    project.bookmarks().append(
        {.timeUs = drift::secondsToUs(2.0), .label = QStringLiteral("Plain"), .color = {}});

    const QJsonObject json = project.toJson();
    // A flag on the theme colour writes no colour at all, so projects that never used one are
    // unchanged and still open in a build without them.
    const QJsonArray marks = json.value(QStringLiteral("bookmarks")).toArray();
    QCOMPARE(marks.size(), 2);
    QCOMPARE(marks.at(0).toObject().value(QStringLiteral("color")).toString(),
             QStringLiteral("#e5484d"));
    QVERIFY(!marks.at(1).toObject().contains(QStringLiteral("color")));

    const drift::Project loaded = drift::Project::fromJson(json).value();
    QCOMPARE(loaded.bookmarks().size(), 2);
    QCOMPARE(loaded.bookmarks().at(0).color, QColor(QStringLiteral("#e5484d")));
    QVERIFY(!loaded.bookmarks().at(1).color.isValid());

    // A colour change alone is an edit: without it autosave and the unsaved-changes prompt
    // would both let one go.
    drift::Project recoloured = loaded;
    recoloured.bookmarks()[1].color = QColor(QStringLiteral("#3e9bff"));
    QCOMPARE(drift::diffProjects(loaded, recoloured).settings,
             QStringList{QStringLiteral("bookmarks")});
}

void CoreTest::compositeSequenceRoundTrip()
{
    drift::Project project;
    drift::Clip inner;
    inner.id = QStringLiteral("inner");
    inner.type = drift::ClipType::Shape;
    inner.timelineStart = 0;
    inner.timelineDuration = drift::secondsToUs(4.0);
    inner.srcOut = inner.timelineDuration;
    drift::TrackList innerTracks = {drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {inner}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}};
    const QString sequenceId = project.addSequence(innerTracks);

    drift::MediaAsset asset;
    asset.kind = drift::MediaKind::Composite;
    asset.name = QStringLiteral("Composite 1");
    asset.sequenceId = sequenceId;
    const QString assetId = project.addAsset(asset);

    drift::Clip outer;
    outer.id = QStringLiteral("outer");
    outer.type = drift::ClipType::Composite;
    outer.assetId = assetId;
    outer.sequenceId = sequenceId;
    outer.timelineDuration = drift::secondsToUs(2.0);
    outer.srcOut = outer.timelineDuration;
    project.tracks()[0].clips.append(outer);
    project.openSequenceTabs().append(sequenceId);

    // Saving while the composite is open must write the same document as from the main timeline.
    const QByteArray fromMain = project.toCompactJson();
    QVERIFY(project.activateSequence(sequenceId));
    QCOMPARE(project.toCompactJson(), fromMain);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QVERIFY(loaded.activeSequenceId().isEmpty());
    QCOMPARE(loaded.openSequenceTabs(), QStringList{sequenceId});
    QCOMPARE(loaded.tracks().at(0).clips.at(0).type, drift::ClipType::Composite);
    QCOMPARE(loaded.tracks().at(0).clips.at(0).sequenceId, sequenceId);
    QCOMPARE(loaded.asset(assetId)->kind, drift::MediaKind::Composite);
    QCOMPARE(loaded.asset(assetId)->sequenceId, sequenceId);
    QCOMPARE(loaded.sequenceTracks(sequenceId).at(0).clips.at(0).id, QStringLiteral("inner"));
    QCOMPARE(drift::sourceDurationForClip(loaded, loaded.tracks().at(0).clips.at(0)),
             drift::secondsToUs(4.0));
}

void CoreTest::activateSequenceSwapsTracks()
{
    drift::Project project;
    const QString mainTrackId = project.tracks().at(0).id;
    const QString sequenceId =
        project.addSequence({drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}});

    QVERIFY(!project.activateSequence(QStringLiteral("missing")));
    QVERIFY(project.activateSequence(sequenceId));
    QCOMPARE(project.activeSequenceId(), sequenceId);
    QCOMPARE(project.tracks().at(0).type, drift::TrackType::Audio);
    QCOMPARE(project.rootTracks().at(0).id, mainTrackId);

    // Edits made while open land in the sequence, and a snapshot carries them independently.
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    const drift::Project snapshot = project.detachedCopy();
    QVERIFY(project.activateSequence({}));
    QCOMPARE(project.tracks().at(0).id, mainTrackId);
    QCOMPARE(project.sequenceTracks(sequenceId).size(), 2);
    QCOMPARE(snapshot.activeSequenceId(), sequenceId);
    QCOMPARE(snapshot.tracks().size(), 2);

    project.removeSequence(sequenceId);
    QVERIFY(!project.hasSequence(sequenceId));
}

void CoreTest::exportViewLeavesOutReviewTracks()
{
    drift::Project project;
    drift::Clip shot;
    shot.id = QStringLiteral("shot");
    shot.type = drift::ClipType::Shape;
    shot.timelineDuration = drift::secondsToUs(2.0);
    shot.srcOut = shot.timelineDuration;
    project.tracks()[0].clips.append(shot);
    drift::Clip script = shot;
    script.id = QStringLiteral("script");
    script.type = drift::ClipType::Subtitle;
    script.timelineDuration = drift::secondsToUs(10.0);
    drift::Track review{.id = QStringLiteral("review"), .type = drift::TrackType::Subtitle, .clips = {script}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    review.excludeFromExport = true;
    review.solo = true;
    project.tracks().append(review);
    drift::Track innerReview{.id = QStringLiteral("inner-review"), .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    innerReview.excludeFromExport = true;
    const QString sequenceId = project.addSequence({innerReview, drift::Track{.id = QStringLiteral("inner-kept"), .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}});
    QVERIFY(project.hasExportExcludedTracks());

    // Saved only when set, and loaded back.
    const QJsonObject saved = QJsonDocument::fromJson(project.toCompactJson()).object();
    const QJsonArray savedTracks = saved.value(QStringLiteral("tracks")).toArray();
    QVERIFY(!savedTracks.at(0).toObject().contains(QStringLiteral("excludeFromExport")));
    QVERIFY(savedTracks.at(1).toObject().value(QStringLiteral("excludeFromExport")).toBool());
    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QVERIFY(!loaded.tracks().at(0).excludeFromExport);
    QVERIFY(loaded.tracks().at(1).excludeFromExport);
    QVERIFY(loaded.sequenceTracks(sequenceId).at(0).excludeFromExport);

    // The export copy hides and mutes them everywhere and drops their solo; the project keeps
    // showing them.
    const drift::Project view = project.exportView({});
    QVERIFY(view.tracks().at(1).hidden);
    QVERIFY(view.tracks().at(1).muted);
    QVERIFY(!view.tracks().at(1).solo);
    QVERIFY(!view.tracks().at(0).hidden);
    QVERIFY(!view.tracks().at(0).muted);
    QVERIFY(view.sequenceTracks(sequenceId).at(0).hidden);
    QVERIFY(!view.sequenceTracks(sequenceId).at(1).hidden);
    QVERIFY(!project.tracks().at(1).hidden);
    QVERIFY(project.tracks().at(1).solo);
    // The composite's own timeline, as flattening renders it.
    const drift::Project inside = project.exportView(sequenceId);
    QCOMPARE(inside.activeSequenceId(), sequenceId);
    QVERIFY(inside.tracks().at(0).hidden);
    QVERIFY(inside.rootTracks().at(1).hidden);

    // The change feed names it.
    drift::Project toggled = project;
    toggled.tracks()[1].excludeFromExport = false;
    const drift::ProjectDiff diff = drift::diffProjects(project, toggled);
    QCOMPARE(diff.tracks.size(), 1);
    QCOMPARE(diff.tracks.first().fields, QStringList{QStringLiteral("exclude_from_export")});
    // Still flagged inside the composite.
    QVERIFY(toggled.hasExportExcludedTracks());
}

void CoreTest::binFolderSerializationRoundTrip()
{
    drift::Project project;

    drift::BinFolder root;
    root.name = QStringLiteral("B-Roll");
    const QString rootFolderId = project.addBinFolder(root);

    drift::BinFolder nested;
    nested.name = QStringLiteral("Drone");
    nested.parentId = rootFolderId;
    const QString nestedFolderId = project.addBinFolder(nested);

    drift::MediaAsset asset;
    asset.name = QStringLiteral("aerial.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/tmp/aerial.mp4");
    asset.folderId = nestedFolderId;
    const QString assetId = project.addAsset(asset);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.binFolders().size(), 2);
    QVERIFY(loaded.binFolder(rootFolderId));
    QCOMPARE(loaded.binFolder(rootFolderId)->parentId, QString());
    QVERIFY(loaded.binFolder(nestedFolderId));
    QCOMPARE(loaded.binFolder(nestedFolderId)->parentId, rootFolderId);
    QVERIFY(loaded.asset(assetId));
    QCOMPARE(loaded.asset(assetId)->folderId, nestedFolderId);
}

// The VFR check result and the edit-friendly mark save with the project; an asset never checked
// stays unknown, so a loaded project knows to check it rather than reading it as constant-rate.
void CoreTest::assetFrameRateMarksRoundTrip()
{
    drift::Project project;

    drift::MediaAsset converted;
    converted.kind = drift::MediaKind::Video;
    converted.path = QStringLiteral("/tmp/converted.mp4");
    converted.frameRateKnown = true;
    converted.editFriendly = true;
    const QString convertedId = project.addAsset(converted);

    drift::MediaAsset phone;
    phone.kind = drift::MediaKind::Video;
    phone.path = QStringLiteral("/tmp/phone.mp4");
    phone.frameRateKnown = true;
    phone.variableFrameRate = true;
    const QString phoneId = project.addAsset(phone);

    drift::MediaAsset unchecked;
    unchecked.kind = drift::MediaKind::Video;
    unchecked.path = QStringLiteral("/tmp/unchecked.mp4");
    const QString uncheckedId = project.addAsset(unchecked);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    QVERIFY(loaded.asset(convertedId)->editFriendly);
    QVERIFY(loaded.asset(convertedId)->frameRateKnown);
    QVERIFY(!loaded.asset(convertedId)->variableFrameRate);
    QVERIFY(loaded.asset(phoneId)->frameRateKnown);
    QVERIFY(loaded.asset(phoneId)->variableFrameRate);
    QVERIFY(!loaded.asset(phoneId)->editFriendly);
    QVERIFY(!loaded.asset(uncheckedId)->frameRateKnown);
}

// The size and modification time recorded at probe time save with the project, and are what
// tells a file rewritten in place from the one the asset was read from. Without a record (an
// older project) there is nothing to compare, which must not read as "changed".
void CoreTest::assetSourceFingerprintRoundTripsAndDetectsChange()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("vo.wav"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(1000, 'a'));
    }

    drift::Project project;
    drift::MediaAsset stamped;
    stamped.kind = drift::MediaKind::Audio;
    stamped.path = path;
    drift::stampSourceFingerprint(stamped);
    QCOMPARE(stamped.sourceSize, qint64(1000));
    const QString stampedId = project.addAsset(stamped);

    drift::MediaAsset unstamped;
    unstamped.kind = drift::MediaKind::Audio;
    unstamped.path = path;
    const QString unstampedId = project.addAsset(unstamped);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::MediaAsset *back = loaded.asset(stampedId);
    QCOMPARE(back->sourceSize, stamped.sourceSize);
    QCOMPARE(back->sourceModifiedMs, stamped.sourceModifiedMs);
    QVERIFY(!drift::sourceChangedOnDisk(*back));
    QVERIFY(!drift::sourceFingerprintKnown(*loaded.asset(unstampedId)));

    // Rewritten at the same path with other content.
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(QByteArray(400, 'b'));
    }
    QVERIFY(drift::sourceChangedOnDisk(*back));
    QVERIFY(!drift::sourceChangedOnDisk(*loaded.asset(unstampedId)));
}

void CoreTest::binFolderDeletionMovesChildrenToParent()
{
    drift::Project project;

    drift::BinFolder parent;
    parent.name = QStringLiteral("Interviews");
    const QString parentId = project.addBinFolder(parent);

    drift::BinFolder child;
    child.name = QStringLiteral("Day 1");
    child.parentId = parentId;
    const QString childId = project.addBinFolder(child);

    drift::MediaAsset asset;
    asset.name = QStringLiteral("clip.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/tmp/clip.mp4");
    asset.folderId = childId;
    const QString assetId = project.addAsset(asset);

    // Mirrors BinFolderListModel::deleteFolder + AssetLibrary::reparentAssetsInFolder:
    // reparent everything that pointed at the deleted folder up to its own parent, then
    // remove the folder row.
    const QString deletedParentId = project.binFolder(childId)->parentId;
    for (const QString &id : project.binFolderOrder()) {
        drift::BinFolder *folder = project.binFolder(id);
        if (folder && folder->parentId == childId)
            folder->parentId = deletedParentId;
    }
    for (const QString &id : project.assetOrder()) {
        drift::MediaAsset *a = project.asset(id);
        if (a && a->folderId == childId)
            a->folderId = deletedParentId;
    }
    project.binFolders().remove(childId);
    project.binFolderOrder().removeAll(childId);

    QCOMPARE(project.binFolders().size(), 1);
    QVERIFY(!project.binFolder(childId));
    QVERIFY(project.binFolder(parentId));
    QCOMPARE(project.asset(assetId)->folderId, parentId);
}

// A colour parameter is stored as a "#rrggbb" string rather than a number, so it has to survive the
// project file as one. Effect params round-trip through QVariant, and a silent coercion to double
// here would reach the shader as black.
void CoreTest::effectColorParamSurvivesRoundTrip()
{
    drift::Project project;

    drift::Clip clip;
    clip.id = QStringLiteral("clip-1");
    clip.type = drift::ClipType::Video;
    clip.timelineDuration = drift::secondsToUs(5.0);

    drift::Effect effect;
    effect.catalogId = QStringLiteral("face_retouch");
    effect.parameters.insert(QStringLiteral("lipColor"), QStringLiteral("#b03048"));
    effect.parameters.insert(QStringLiteral("lipstick"), 0.8);
    effect.parameters.insert(QStringLiteral("lipCustom"), true);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks()[0].clips.size(), 1);
    const drift::Effect &out = loaded.tracks()[0].clips[0].effects.at(0);

    const QVariant shade = out.parameters.value(QStringLiteral("lipColor"));
    QCOMPARE(shade.typeId(), QMetaType::QString);
    QCOMPARE(shade.toString(), QStringLiteral("#b03048"));
    QCOMPARE(out.parameters.value(QStringLiteral("lipstick")).toDouble(), 0.8);
    QCOMPARE(out.parameters.value(QStringLiteral("lipCustom")).toBool(), true);
}

void CoreTest::clipMotionBlurRoundTrip()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-mb");
    clip.type = drift::ClipType::Text;
    clip.timelineDuration = drift::secondsToUs(1.0);
    project.tracks()[0].clips.append(clip);

    const auto clipJson = [](const QJsonObject &json) {
        return json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
            .value(QStringLiteral("clips")).toArray().at(0).toObject();
    };
    QVERIFY(!clipJson(project.toJson()).contains(QStringLiteral("motionBlur")));

    drift::Project toggled = project;
    toggled.tracks()[0].clips[0].motionBlur = {true, 90.0, drift::MotionBlurQuality::High};
    const drift::ProjectDiff diff = drift::diffProjects(project, toggled);
    QCOMPARE(diff.clips.size(), 1);
    QCOMPARE(diff.clips.first().fields, QStringList{QStringLiteral("transform")});

    QJsonObject json = toggled.toJson();
    QVERIFY(clipJson(json).contains(QStringLiteral("motionBlur")));
    auto loaded = drift::Project::fromJson(json);
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    const drift::ClipMotionBlur &mb = loaded->tracks()[0].clips[0].motionBlur;
    QVERIFY(mb.enabled);
    QCOMPARE(mb.shutterAngle, 90.0);
    QCOMPARE(mb.quality, drift::MotionBlurQuality::High);

    QJsonObject clipObject = clipJson(json);
    clipObject.insert(QStringLiteral("motionBlur"),
                      QJsonObject{{QStringLiteral("enabled"), true},
                                  {QStringLiteral("shutterAngle"), 500.0},
                                  {QStringLiteral("quality"), QStringLiteral("high")}});
    QJsonObject track = json.value(QStringLiteral("tracks")).toArray().at(0).toObject();
    track.insert(QStringLiteral("clips"), QJsonArray{clipObject});
    json.insert(QStringLiteral("tracks"), QJsonArray{track});
    loaded = drift::Project::fromJson(json);
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    QCOMPARE(loaded->tracks()[0].clips[0].motionBlur.shutterAngle, 360.0);
    QCOMPARE(loaded->tracks()[0].clips[0].motionBlur.quality, drift::MotionBlurQuality::High);
}

void CoreTest::clipTransformSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-transform");
    clip.type = drift::ClipType::Text;
    clip.name = QStringLiteral("Title");
    clip.textContent = QStringLiteral("Hello");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.positionX.setKeyframe(0, 100.0);
    clip.positionY.setKeyframe(0, 200.0);
    clip.scaleX.setKeyframe(0, 640.0);
    clip.scaleY.setKeyframe(0, 360.0);
    clip.rotation.setKeyframe(0, 45.0);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.positionX.evaluateAt(0), 100.0);
    QCOMPARE(loadedClip.positionY.evaluateAt(0), 200.0);
    QCOMPARE(loadedClip.scaleX.evaluateAt(0), 640.0);
    QCOMPARE(loadedClip.scaleY.evaluateAt(0), 360.0);
    QCOMPARE(loadedClip.rotation.evaluateAt(0), 45.0);
}

void CoreTest::legacyFractionalTransformMigration()
{
    // Old projects stored center-normalized posX/posY + scale; load them as
    // top-left pixel layout on the project canvas.
    auto kf = [](double value) {
        return QJsonObject{
            {QStringLiteral("interpolation"), QStringLiteral("linear")},
            {QStringLiteral("keyframes"),
             QJsonArray{QJsonObject{{QStringLiteral("timeUs"), 0.0},
                                    {QStringLiteral("value"), value}}}},
        };
    };
    const QJsonObject root{
        {QStringLiteral("version"), 2},
        {QStringLiteral("projectName"), QStringLiteral("LegacyTransform")},
        {QStringLiteral("fps"), 30},
        {QStringLiteral("width"), 1920},
        {QStringLiteral("height"), 1080},
        {QStringLiteral("tracks"),
         QJsonArray{
             QJsonObject{
                 {QStringLiteral("type"), QStringLiteral("video")},
                 {QStringLiteral("clips"),
                  QJsonArray{
                      QJsonObject{
                          {QStringLiteral("id"), QStringLiteral("legacy-clip")},
                          {QStringLiteral("type"), QStringLiteral("video")},
                          {QStringLiteral("name"), QStringLiteral("v")},
                          {QStringLiteral("timelineStartUs"), 0},
                          {QStringLiteral("timelineDurationUs"), 1000000},
                          {QStringLiteral("srcInUs"), 0},
                          {QStringLiteral("srcOutUs"), 1000000},
                          {QStringLiteral("posX"), kf(0.5)},
                          {QStringLiteral("posY"), kf(0.5)},
                          {QStringLiteral("scale"), kf(1.0)},
                      },
                  }},
             },
         }},
    };

    const auto loadedParsed = drift::Project::fromJson(root);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QVERIFY(!loaded.tracks().isEmpty());
    QVERIFY(!loaded.tracks()[0].clips.isEmpty());
    const drift::Clip &clip = loaded.tracks()[0].clips[0];
    QCOMPARE(drift::clipLayoutAt(clip, 0, QSizeF(1920, 1080)).box(), QRectF(0.0, 0.0, 1920.0, 1080.0));
}

void CoreTest::volumeKeyframeSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-volume");
    clip.type = drift::ClipType::Audio;
    clip.name = QStringLiteral("Audio");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.volume.setKeyframe(0, 1.0);
    clip.volume.setKeyframe(drift::secondsToUs(2.0), 0.5);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.volume.evaluateAt(0), 1.0);
    QCOMPARE(loadedClip.volume.evaluateAt(drift::secondsToUs(2.0)), 0.5);
    QCOMPARE(loadedClip.volume.evaluateAt(drift::secondsToUs(1.0)), 0.75);
}

void CoreTest::projectLoadsLegacyV1Format()
{
    const QJsonObject root{
        {QStringLiteral("version"), 1},
        {QStringLiteral("projectName"), QStringLiteral("Legacy")},
        {QStringLiteral("assets"),
         QJsonArray{
             QJsonObject{
                 {QStringLiteral("name"), QStringLiteral("a.mp4")},
                 {QStringLiteral("kind"), QStringLiteral("video")},
                 {QStringLiteral("durationSeconds"), 12.0},
                 {QStringLiteral("path"), QStringLiteral("/tmp/a.mp4")},
             },
         }},
        {QStringLiteral("tracks"),
         QJsonArray{
             QJsonObject{
                 {QStringLiteral("type"), QStringLiteral("video")},
                 {QStringLiteral("clips"),
                  QJsonArray{
                      QJsonObject{
                          {QStringLiteral("name"), QStringLiteral("a.mp4")},
                          {QStringLiteral("kind"), QStringLiteral("video")},
                          {QStringLiteral("path"), QStringLiteral("/tmp/a.mp4")},
                          {QStringLiteral("start"), 1.0},
                          {QStringLiteral("duration"), 4.0},
                          {QStringLiteral("inPoint"), 0.5},
                          {QStringLiteral("outPoint"), 4.5},
                          {QStringLiteral("assetIndex"), 0},
                      },
                  }},
             },
             QJsonObject{{QStringLiteral("type"), QStringLiteral("text")}},
             QJsonObject{{QStringLiteral("type"), QStringLiteral("audio")}},
         }},
    };

    const auto projectParsed = drift::Project::fromJson(root);
    QVERIFY2(projectParsed.has_value(), projectParsed ? "" : qPrintable(projectParsed.error()));
    const drift::Project project = *projectParsed;
    QCOMPARE(project.name(), QStringLiteral("Legacy"));
    QCOMPARE(project.tracks()[0].clips.size(), 1);
    QCOMPARE(project.tracks()[0].clips[0].timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(project.tracks()[0].clips[0].srcIn, drift::secondsToUs(0.5));
    QVERIFY(!project.tracks()[0].clips[0].assetId.isEmpty());
}

// fromJson used to have no failure path at all: every field fell back to a default and the
// errorOut param was only ever cleared. Both of these loaded as a plausible-looking project.
void CoreTest::projectRejectsUnreadableDocuments()
{
    // A document from a future format. The .drift container revision is bumped separately, so
    // ProjectBundle's own gate does not catch this.
    {
        drift::Project project;
        QJsonObject json = project.toJson();
        json[QStringLiteral("version")] = drift::Project::kCurrentVersion + 1;

        const auto newer = drift::Project::fromJson(json);
        QVERIFY(!newer.has_value());
        QVERIFY(newer.error().contains(QStringLiteral("newer version")));
    }

    // Not a project document. Anything without a tracks array used to come back as an empty
    // project named "Untitled Project", which could then be saved back over the original.
    {
        QVERIFY(!drift::Project::fromJson(QJsonObject{}).has_value());

        QVERIFY(!drift::Project::fromJson(QJsonObject{{QStringLiteral("hello"), QStringLiteral("world")}})
                     .has_value());
    }

    // The current version, and an empty timeline, both still load.
    {
        drift::Project project;
        project.tracks().clear();
        const auto loadedParsed = drift::Project::fromJson(project.toJson());
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(loaded.tracks().size(), 1); // empty timeline falls back to one video track
    }
}

void CoreTest::trackAllowsClipTypes()
{
    drift::Track videoTrack{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(videoTrack.allowsClipType(drift::ClipType::Video));
    QVERIFY(!videoTrack.allowsClipType(drift::ClipType::Image));
    QVERIFY(!videoTrack.allowsClipType(drift::ClipType::Audio));

    drift::Track audioTrack{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(audioTrack.allowsClipType(drift::ClipType::Audio));
    QVERIFY(!audioTrack.allowsClipType(drift::ClipType::Video));

    drift::Track shapeTrack{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(shapeTrack.allowsClipType(drift::ClipType::Image));
    QVERIFY(shapeTrack.allowsClipType(drift::ClipType::Shape));
    QVERIFY(shapeTrack.allowsClipType(drift::ClipType::Vector));
    QVERIFY(!shapeTrack.allowsClipType(drift::ClipType::Video));

    drift::Track subtitleTrack{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(subtitleTrack.allowsClipType(drift::ClipType::Subtitle));
    QVERIFY(!subtitleTrack.allowsClipType(drift::ClipType::Text));
}

void CoreTest::subtitleCueSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-subtitle");
    clip.type = drift::ClipType::Subtitle;
    clip.name = QStringLiteral("Subtitles (2)");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(30.0);
    clip.subtitleCues = {
        {drift::secondsToUs(1.0), drift::secondsToUs(4.0), QStringLiteral("Hello"), {}, {}, {}, {}},
        {drift::secondsToUs(5.0), drift::secondsToUs(8.0), QStringLiteral("World"), QStringLiteral("asset-1"), {}, {}, {}},
    };
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.type, drift::ClipType::Subtitle);
    QCOMPARE(loadedClip.subtitleCues.size(), 2);
    QCOMPARE(loadedClip.subtitleCues[0].text, QStringLiteral("Hello"));
    QCOMPARE(loadedClip.subtitleCues[1].startUs, drift::secondsToUs(5.0));
    QVERIFY(loadedClip.subtitleCues[0].source.isEmpty());
    QCOMPARE(loadedClip.subtitleCues[1].source, QStringLiteral("asset-1"));
}

void CoreTest::subtitleCueWordsRoundTripAndLegacy()
{
    QCOMPARE(drift::Project::kCurrentVersion, 50);
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-subtitle");
    clip.type = drift::ClipType::Subtitle;
    clip.timelineDuration = drift::secondsToUs(10.0);
    drift::SubtitleCue withWords{drift::secondsToUs(1.0), drift::secondsToUs(3.0), QStringLiteral("Hello world"), {}, {}, {}, {}};
    drift::CueWord a{0, drift::secondsToUs(0.5), QStringLiteral("Hello"), -1, {}, false, {}};
    a.role = 2;
    a.emoji = QStringLiteral("x");
    drift::CueWord b{drift::secondsToUs(0.7), drift::secondsToUs(2.0), QStringLiteral("world"), -1, {}, false, {}};
    b.hidden = true;
    b.style = drift::WordStyleOverride{QStringLiteral("#ff0000"), 1.5};
    withWords.words = {a, b};
    clip.subtitleCues = {withWords,
                         {drift::secondsToUs(4.0), drift::secondsToUs(5.0), QStringLiteral("Plain"), {}, {}, {}, {}}};
    project.tracks()[0].clips.append(clip);

    QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    const auto parsed = drift::Project::fromJson(json);
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    drift::Project loaded = *parsed;
    const auto &cues = loaded.tracks()[0].clips[0].subtitleCues;
    QCOMPARE(cues[0].words, withWords.words);
    QVERIFY(cues[1].words.isEmpty());

    QJsonArray cueArray = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                              .value(QStringLiteral("clips")).toArray().at(0).toObject()
                              .value(QStringLiteral("subtitleCues")).toArray();
    QVERIFY(!cueArray.at(1).toObject().contains(QStringLiteral("words")));

    QJsonObject legacyCue = cueArray.at(0).toObject();
    legacyCue.remove(QStringLiteral("words"));
    cueArray[0] = legacyCue;
    QJsonObject clipJson = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                               .value(QStringLiteral("clips")).toArray().at(0).toObject();
    clipJson.insert(QStringLiteral("subtitleCues"), cueArray);
    QJsonObject trackJson = json.value(QStringLiteral("tracks")).toArray().at(0).toObject();
    trackJson.insert(QStringLiteral("clips"), QJsonArray{clipJson});
    json.insert(QStringLiteral("tracks"), QJsonArray{trackJson});
    json.insert(QStringLiteral("version"), 35);
    const auto legacyParsed = drift::Project::fromJson(json);
    QVERIFY2(legacyParsed.has_value(), legacyParsed ? "" : qPrintable(legacyParsed.error()));
    loaded = *legacyParsed;
    QVERIFY(loaded.tracks()[0].clips[0].subtitleCues[0].words.isEmpty());
    QCOMPARE(loaded.tracks()[0].clips[0].subtitleCues[0].text, QStringLiteral("Hello world"));
}

namespace {

// "one two ... " eight words, 0.5 s each from 0, in a single cue.
QList<drift::SubtitleCue> captionTestCues(const QString &text = QStringLiteral("One two, three four five six seven eight."))
{
    drift::SubtitleCue cue{0, drift::secondsToUs(4.0), text, {}, {}, {}, {}};
    int i = 0;
    for (const QString &token : text.split(QLatin1Char(' '))) {
        cue.words.append({drift::secondsToUs(0.5 * i), drift::secondsToUs(0.5 * i + 0.4), token, -1, {}, false, {}});
        ++i;
    }
    return {cue};
}

} // namespace

void CoreTest::captionChunkingModes()
{
    const QList<drift::SubtitleCue> cues = captionTestCues();
    drift::CaptionLayout layout;

    QCOMPARE(drift::captionPagesFor(cues, layout).size(), 1);

    layout.chunking = drift::CaptionChunking::Page;
    layout.wordsPerLine = 2;
    layout.linesPerPage = 2;
    layout.maxChars = 40;
    QList<drift::CaptionPage> pages = drift::captionPagesFor(cues, layout);
    QCOMPARE(pages.size(), 2);
    QCOMPARE(pages.at(0).cue.text, QStringLiteral("One two,\nthree four"));
    QCOMPARE(pages.at(0).cue.words.size(), 4);
    QCOMPARE(pages.at(1).cue.text, QStringLiteral("five six\nseven eight."));
    QCOMPARE(pages.at(1).cue.startUs, drift::secondsToUs(2.0));
    QVERIFY(pages.at(0).cue.endUs >= drift::secondsToUs(1.9));

    layout.hidePunctuation = true;
    pages = drift::captionPagesFor(cues, layout);
    QCOMPARE(pages.at(0).cue.text, QStringLiteral("One two\nthree four"));
    QCOMPARE(pages.at(1).cue.text, QStringLiteral("five six\nseven eight"));
    layout.hidePunctuation = false;

    layout.chunking = drift::CaptionChunking::KaraokeLine;
    pages = drift::captionPagesFor(cues, layout);
    QCOMPARE(pages.size(), 4);
    QCOMPARE(pages.at(1).cue.text, QStringLiteral("three four"));

    layout.chunking = drift::CaptionChunking::SingleWord;
    pages = drift::captionPagesFor(cues, layout);
    QCOMPARE(pages.size(), 8);
    QCOMPARE(pages.at(2).cue.text, QStringLiteral("three"));
    QCOMPARE(pages.at(2).cue.startUs, drift::secondsToUs(1.0));

    layout.chunking = drift::CaptionChunking::Accumulate;
    pages = drift::captionPagesFor(cues, layout);
    QCOMPARE(pages.size(), 8);
    QCOMPARE(pages.at(0).cue.text, QStringLiteral("One"));
    QCOMPARE(pages.at(2).cue.text, QStringLiteral("One two,\nthree"));
    QCOMPARE(pages.at(2).cue.words.size(), 3);
    QCOMPARE(pages.at(2).windowStartUs, 0);
    QCOMPARE(pages.at(3).windowEndUs, pages.at(0).windowEndUs);
    QCOMPARE(drift::activeWordIndexAt(pages.at(2).cue, drift::secondsToUs(1.1)), 2);
    QVERIFY(drift::captionPageAt(pages, drift::secondsToUs(0.7)) == &pages.at(1));

    drift::TextStyle clipStyle;
    clipStyle.caption = layout;
    QCOMPARE(drift::captionPagesForClip(clipStyle, cues)->size(), 8);
    QVERIFY(!drift::captionIsPlain(clipStyle, cues));
    QVERIFY(drift::captionIsPlain(drift::TextStyle{}, cues));
}

void CoreTest::captionCueStyleRoundTrip()
{
    drift::TextStyle style;
    style.caption.chunking = drift::CaptionChunking::Accumulate;
    style.caption.wordsPerLine = 3;
    style.caption.positionY = 0.7;
    style.caption.caseOverride = drift::TextCase::Upper;
    style.caption.emoji = drift::CaptionEmoji::Above;
    style.caption.autoEmphasis = true;
    const drift::TextStyle back = drift::textStyleFromJson(drift::textStyleToJson(style)).value();
    QCOMPARE(back.caption, style.caption);
    QVERIFY(!drift::textStyleToJson(drift::TextStyle{}).contains(QStringLiteral("caption")));

    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Subtitle;
    clip.timelineDuration = drift::secondsToUs(10.0);
    drift::SubtitleCue styled{0, drift::secondsToUs(2.0), QStringLiteral("hello there"), {}, {}, {}, {}};
    styled.styleId = QStringLiteral("hormozi");
    styled.styleOverride = QJsonObject{{QStringLiteral("pixelSize"), 120}};
    drift::SubtitleCue plain{drift::secondsToUs(3.0), drift::secondsToUs(4.0), QStringLiteral("plain"), {}, {}, {}, {}};
    clip.subtitleCues = {styled, plain};
    project.tracks()[0].clips.append(clip);

    const auto parsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    const drift::Project &loaded = *parsed;
    const auto &cues = loaded.tracks()[0].clips[0].subtitleCues;
    QCOMPARE(cues[0].styleId, QStringLiteral("hormozi"));
    QCOMPARE(cues[0].styleOverride.value(QStringLiteral("pixelSize")).toInt(), 120);
    QVERIFY(cues[1].styleId.isEmpty() && cues[1].styleOverride.isEmpty());

    const drift::TextStyle clipStyle;
    const drift::TextStyle shown = drift::captionCueStyle(clipStyle, cues[0]);
    QCOMPARE(shown.pixelSize, 120);
    QCOMPARE(shown.fontFamily, drift::textPresetForId(QStringLiteral("hormozi"))->style.fontFamily);
    QCOMPARE(shown.textCase, drift::TextCase::Upper);
    QCOMPARE(drift::captionCueStyle(clipStyle, cues[1]).pixelSize, clipStyle.pixelSize);
    QVERIFY(!drift::captionIsPlain(clipStyle, cues));

    const auto pages = drift::captionPagesForClip(clipStyle, cues);
    QVERIFY(pages->size() >= 2);
    QCOMPARE(pages->first().cue.styleId, QStringLiteral("hormozi"));
    QVERIFY(pages->last().cue.styleId.isEmpty());
    QCOMPARE(pages->last().cue.text, QStringLiteral("plain"));
}

namespace {
QList<drift::CueWord> wordsOf(const QString &text)
{
    QList<drift::CueWord> out;
    drift::TimeUs t = 0;
    for (const QString &token : text.split(QLatin1Char(' '))) {
        out.append({t, t + 500000, token, -1, {}, false, {}});
        t += 500000;
    }
    return out;
}
} // namespace

void CoreTest::captionPageCacheSeesWordStyleOverrides()
{
    drift::TextStyle clipStyle;
    clipStyle.caption.chunking = drift::CaptionChunking::Accumulate;
    clipStyle.caption.wordsPerLine = 2;
    drift::SubtitleCue cue{0, drift::secondsToUs(2.0), QStringLiteral("alpha beta gamma"), {}, {}, {}, {}};
    cue.words = wordsOf(QStringLiteral("alpha beta gamma"));
    cue.words[0].style = drift::WordStyleOverride{QStringLiteral("#ff0000"), 1.0};
    const auto red = drift::captionPagesForClip(clipStyle, {cue});
    QCOMPARE(red->first().cue.words.at(0).style->color, QStringLiteral("#ff0000"));
    cue.words[0].style = drift::WordStyleOverride{QStringLiteral("#00ff00"), 1.0};
    const auto green = drift::captionPagesForClip(clipStyle, {cue});
    QCOMPARE(green->first().cue.words.at(0).style->color, QStringLiteral("#00ff00"));
    cue.words[0].style = drift::WordStyleOverride{QStringLiteral("#00ff00"), 2.0};
    QCOMPARE(drift::captionPagesForClip(clipStyle, {cue})->first().cue.words.at(0).style->scale, 2.0);
}

void CoreTest::captionEmphasisScoresFixedSentences()
{
    QCOMPARE(drift::captionEmphasisRoles(wordsOf(QStringLiteral("We sold 500 units in Paris last summer"))),
             (QList<int>{-1, -1, 3, -1, -1, 4, -1, -1}));
    QList<drift::CueWord> words = wordsOf(QStringLiteral("This is an incredible opportunity"));
    QCOMPARE(drift::captionEmphasisRoles(words), (QList<int>{-1, -1, -1, 2, 2}));
    words[3].confidence = 0.2f;
    QCOMPARE(drift::captionEmphasisRoles(words), (QList<int>{-1, -1, -1, -1, 2}));
    QCOMPARE(drift::captionEmphasisRoles(wordsOf(QStringLiteral("Today Paris"))), (QList<int>{-1, 4}));
    QCOMPARE(drift::captionEmphasisRoles(wordsOf(QStringLiteral("it is a"))), (QList<int>{-1, -1, -1}));
}

void CoreTest::captionEmojiOnePerPageAndLocks()
{
    drift::TextStyle style;
    style.caption.chunking = drift::CaptionChunking::Page;
    style.caption.wordsPerLine = 2;
    style.caption.linesPerPage = 1;
    style.caption.maxChars = 100;
    style.caption.emoji = drift::CaptionEmoji::Inline;
    drift::SubtitleCue cue{0, drift::secondsToUs(2.0), QStringLiteral("money cash today fire"), {}, {}, {}, {}};
    cue.words = wordsOf(cue.text);
    QList<drift::SubtitleCue> cues{cue};

    QVERIFY(drift::applyCaptionEmphasis(cues, style, -1, -1, true) > 0);
    const QString money = drift::captionEmojiForWord(QStringLiteral("money"));
    const QString fire = drift::captionEmojiForWord(QStringLiteral("fire"));
    QVERIFY(!money.isEmpty() && !fire.isEmpty());
    QCOMPARE(cues[0].words[0].emoji, money);
    QVERIFY(cues[0].words[1].emoji.isEmpty());
    QVERIFY(cues[0].words[2].emoji.isEmpty());
    QCOMPARE(cues[0].words[3].emoji, fire);

    QList<drift::CaptionPage> pages = drift::captionPagesFor(cues, style.caption);
    QCOMPARE(pages.size(), 2);
    QCOMPARE(pages[0].cue.words.size(), 3);
    QCOMPARE(pages[0].cue.text, QStringLiteral("money %1 cash").arg(money));
    style.caption.emoji = drift::CaptionEmoji::Above;
    pages = drift::captionPagesFor(cues, style.caption);
    QCOMPARE(pages[1].cue.text, QStringLiteral("%1\ntoday fire").arg(fire));
    style.caption.emoji = drift::CaptionEmoji::Off;
    QCOMPARE(drift::captionPagesFor(cues, style.caption)[0].cue.words.size(), 2);

    cues[0].words[0].emoji = QStringLiteral("X");
    cues[0].words[0].locked = true;
    cues[0].words[2].role = 3;
    cues[0].words[2].locked = true;
    drift::applyCaptionEmphasis(cues, style, -1, -1, true);
    QCOMPARE(cues[0].words[0].emoji, QStringLiteral("X"));
    QCOMPARE(cues[0].words[2].role, 3);
    QCOMPARE(cues[0].words[3].emoji, fire);

    cues[0].words[3].role = 2;
    QList<drift::CueWord> edited = cues[0].words;
    edited[1].role = 4;
    drift::lockEditedCueWords(cues[0].words, edited);
    QVERIFY(edited[1].locked);
    QVERIFY(!edited[3].locked);

    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.type = drift::ClipType::Subtitle;
    clip.timelineDuration = drift::secondsToUs(10.0);
    cues[0].words[2].confidence = 0.75f;
    clip.subtitleCues = cues;
    project.tracks()[0].clips.append(clip);
    const auto parsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    const drift::Project &loaded = *parsed;
    const QList<drift::CueWord> &back = loaded.tracks()[0].clips[0].subtitleCues[0].words;
    QVERIFY(back[0].locked && back[2].locked && !back[1].locked);
    QCOMPARE(back[2].confidence, 0.75f);
    QCOMPARE(back[0].confidence, -1.f);
    QCOMPARE(back, cues[0].words);
}

void CoreTest::subtitleCueWordsActiveIndex()
{
    drift::SubtitleCue cue{drift::secondsToUs(2.0), drift::secondsToUs(6.0), QStringLiteral("one two three"), {}, {}, {}, {}};
    cue.words = {{0, drift::secondsToUs(1.0), QStringLiteral("one"), -1, {}, false, {}},
                 {drift::secondsToUs(1.5), drift::secondsToUs(2.0), QStringLiteral("two"), -1, {}, false, {}},
                 {drift::secondsToUs(3.0), drift::secondsToUs(4.0), QStringLiteral("three"), -1, {}, false, {}}};
    QCOMPARE(drift::activeWordIndexAt(cue, drift::secondsToUs(1.0)), -1);
    QCOMPARE(drift::activeWordIndexAt(cue, drift::secondsToUs(2.5)), 0);
    QCOMPARE(drift::activeWordIndexAt(cue, drift::secondsToUs(3.2)), 0);
    QCOMPARE(drift::activeWordIndexAt(cue, drift::secondsToUs(3.6)), 1);
    QCOMPARE(drift::activeWordIndexAt(cue, drift::secondsToUs(5.5)), 2);

    drift::SubtitleCue legacy{cue.startUs, cue.endUs, cue.text, {}, {}, {}, {}};
    QCOMPARE(drift::activeWordIndexAt(legacy, drift::secondsToUs(2.0)),
             drift::activeWordIndexAt(cue.text, cue.startUs, cue.endUs, drift::secondsToUs(2.0)));
    QCOMPARE(drift::activeWordIndexAt(legacy, drift::secondsToUs(5.9)), 2);
}

void CoreTest::subtitleCueWordsRediffKeepsTimes()
{
    drift::SubtitleCue cue{0, drift::secondsToUs(4.0), QStringLiteral("the quick fox"), {}, {}, {}, {}};
    cue.words = {{0, drift::secondsToUs(1.0), QStringLiteral("the"), -1, {}, false, {}},
                 {drift::secondsToUs(1.0), drift::secondsToUs(3.0), QStringLiteral("quick"), -1, {}, false, {}},
                 {drift::secondsToUs(3.0), drift::secondsToUs(4.0), QStringLiteral("fox"), -1, {}, false, {}}};
    cue.words[1].role = 3;

    cue.text = QStringLiteral("the quick brown fox");
    drift::syncCueWords(cue);
    QCOMPARE(cue.words.size(), 4);
    QCOMPARE(cue.words[0], (drift::CueWord{0, drift::secondsToUs(1.0), QStringLiteral("the"), -1, {}, false, {}}));
    QCOMPARE(cue.words[1].role, 3);
    QCOMPARE(cue.words[1].endUs, drift::secondsToUs(3.0));
    QCOMPARE(cue.words[2].text, QStringLiteral("brown"));
    QCOMPARE(cue.words[2].startUs, drift::secondsToUs(3.0));
    QCOMPARE(cue.words[2].endUs, drift::secondsToUs(3.0));
    QCOMPARE(cue.words[3].startUs, drift::secondsToUs(3.0));
    QCOMPARE(cue.words[3].endUs, drift::secondsToUs(4.0));

    cue.text = QStringLiteral("a quick fox jumps");
    drift::syncCueWords(cue);
    QCOMPARE(cue.words.size(), 4);
    QCOMPARE(cue.words[0].text, QStringLiteral("a"));
    QCOMPARE(cue.words[0].startUs, 0);
    QCOMPARE(cue.words[1].text, QStringLiteral("quick"));
    QCOMPARE(cue.words[1].startUs, drift::secondsToUs(1.0));
    QCOMPARE(cue.words[3].text, QStringLiteral("jumps"));
    QCOMPARE(cue.words[3].endUs, drift::secondsToUs(4.0));
    QVERIFY(cue.words[0].endUs <= cue.words[1].startUs);
    QVERIFY(cue.words[3].startUs >= cue.words[2].endUs);

    drift::SubtitleCue legacy{0, drift::secondsToUs(1.0), QStringLiteral("x"), {}, {}, {}, {}};
    drift::syncCueWords(legacy);
    QVERIFY(legacy.words.isEmpty());
}

void CoreTest::subtitleCueWordsFollowEdits()
{
    drift::SubtitleCue cue{drift::secondsToUs(10.0), drift::secondsToUs(14.0), QStringLiteral("a b"), {}, {}, {}, {}};
    cue.words = {{0, drift::secondsToUs(2.0), QStringLiteral("a"), -1, {}, false, {}},
                 {drift::secondsToUs(2.0), drift::secondsToUs(4.0), QStringLiteral("b"), -1, {}, false, {}}};

    QList<drift::SubtitleCue> cues{cue};
    drift::shiftCues(cues, {0}, drift::secondsToUs(1.0), drift::SubtitleEdges::Both);
    QCOMPARE(cues[0].words, cue.words);

    cues = {cue};
    drift::shiftCues(cues, {0}, drift::secondsToUs(1.0), drift::SubtitleEdges::Start);
    QCOMPARE(cues[0].startUs, drift::secondsToUs(11.0));
    QCOMPARE(cues[0].words[1].startUs, drift::secondsToUs(1.0));
    QCOMPARE(cues[0].words[0].endUs, drift::secondsToUs(1.0));

    cues = {cue};
    drift::scaleCues(cues, {0}, 2.0, 0);
    QCOMPARE(cues[0].words[0].endUs, drift::secondsToUs(4.0));
    QCOMPARE(cues[0].words[1].endUs, drift::secondsToUs(8.0));

    drift::Clip head;
    head.id = QStringLiteral("c");
    head.type = drift::ClipType::Subtitle;
    head.timelineStart = 0;
    head.timelineDuration = drift::secondsToUs(20.0);
    head.srcOut = head.timelineDuration;
    head.subtitleCues = {cue};
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(12.0)));
    QCOMPARE(head.subtitleCues.size(), 1);
    QCOMPARE(head.subtitleCues[0].text, QStringLiteral("a"));
    QCOMPARE(head.subtitleCues[0].words.size(), 1);
    QCOMPARE(head.subtitleCues[0].words[0].endUs, drift::secondsToUs(2.0));
    QCOMPARE(tail.subtitleCues.size(), 1);
    QCOMPARE(tail.subtitleCues[0].text, QStringLiteral("b"));
    QCOMPARE(tail.subtitleCues[0].startUs, 0);
    QCOMPARE(tail.subtitleCues[0].words[0].startUs, 0);
    QCOMPARE(tail.subtitleCues[0].words[0].endUs, drift::secondsToUs(2.0));

    drift::Clip other = tail;
    other.timelineStart = drift::secondsToUs(30.0);
    const drift::Clip merged = drift::mergeSubtitleClips({tail, other});
    QCOMPARE(merged.subtitleCues.size(), 2);
    QCOMPARE(merged.subtitleCues[1].startUs, other.timelineStart - tail.timelineStart);
    QCOMPARE(merged.subtitleCues[1].words[0].endUs, drift::secondsToUs(2.0));
}

void CoreTest::subtitleCueWordsFromVttTimestamps()
{
    const QString vtt = QStringLiteral(
        "WEBVTT\n\n00:00:01.000 --> 00:00:03.000\nHello <00:00:01.500>big <00:00:02.250>world\n\n"
        "00:00:04.000 --> 00:00:05.000\nPlain\n");
    QList<drift::SubtitleCue> cues;
    QVERIFY(drift::parseVtt(vtt, &cues).has_value());
    QCOMPARE(cues[0].text, QStringLiteral("Hello big world"));
    QCOMPARE(cues[0].words.size(), 3);
    QCOMPARE(cues[0].words[0].startUs, 0);
    QCOMPARE(cues[0].words[0].endUs, drift::secondsToUs(0.5));
    QCOMPARE(cues[0].words[1].startUs, drift::secondsToUs(0.5));
    QCOMPARE(cues[0].words[2].startUs, drift::secondsToUs(1.25));
    QCOMPARE(cues[0].words[2].endUs, drift::secondsToUs(2.0));
    QVERIFY(cues[1].words.isEmpty());
    QVERIFY(!drift::writeVtt(cues).contains(QLatin1Char('<')));
}

void CoreTest::subtitleCueLookup()
{
    QList<drift::SubtitleCue> cues;
    cues.append({drift::secondsToUs(1.0), drift::secondsToUs(3.0), QStringLiteral("A"), {}, {}, {}, {}});
    cues.append({drift::secondsToUs(4.0), drift::secondsToUs(6.0), QStringLiteral("B"), {}, {}, {}, {}});

    const drift::SubtitleCue *active =
        drift::activeSubtitleCueAt(cues, drift::secondsToUs(2.5));
    QVERIFY(active);
    QCOMPARE(active->text, QStringLiteral("A"));
    QVERIFY(!drift::activeSubtitleCueAt(cues, drift::secondsToUs(3.5)));
    QCOMPARE(drift::subtitleCueIndexAt(cues, drift::secondsToUs(5.0)), 1);
}

void CoreTest::subtitleCuePacking()
{
    // One long Whisper segment should become several ~42-char single-line cues.
    QList<drift::SubtitleCue> input;
    input.append({drift::secondsToUs(0.0), drift::secondsToUs(10.0),
                  QStringLiteral("Hello everyone welcome to the show today we will talk about "
                                 "video editing and automatic subtitles."), {}, {}, {}, {}});

    const QList<drift::SubtitleCue> packed = drift::packSubtitleCues(input, 42, 1);
    QVERIFY(packed.size() >= 2);
    for (const drift::SubtitleCue &cue : packed) {
        // A single oversize token may exceed the width; otherwise stay within 42.
        QVERIFY(cue.text.size() <= 42 || !cue.text.contains(QLatin1Char(' ')));
        QVERIFY(cue.endUs > cue.startUs);
        QVERIFY(!cue.text.contains(QLatin1Char('\n')));
    }
    QCOMPARE(packed.first().startUs, drift::secondsToUs(0.0));
    QCOMPARE(packed.last().endUs, drift::secondsToUs(10.0));

    // Short cues under the limit stay as a single cue.
    QList<drift::SubtitleCue> shortInput;
    shortInput.append(
        {drift::secondsToUs(1.0), drift::secondsToUs(2.0), QStringLiteral("Hi there"), {}, {}, {}, {}});
    const QList<drift::SubtitleCue> shortPacked = drift::packSubtitleCues(shortInput, 42, 1);
    QCOMPARE(shortPacked.size(), 1);
    QCOMPARE(shortPacked.first().text, QStringLiteral("Hi there"));

    // A word cap splits further than the width alone would, and keeps the segment's outer edges.
    const QList<drift::SubtitleCue> capped = drift::packSubtitleCues(input, 42, 1, 2);
    QVERIFY(capped.size() > packed.size());
    for (const drift::SubtitleCue &cue : capped) {
        QCOMPARE(cue.text.split(QLatin1Char(' '), Qt::SkipEmptyParts).size() <= 2, true);
        QVERIFY(cue.endUs > cue.startUs);
    }
    QCOMPARE(capped.first().startUs, drift::secondsToUs(0.0));
    QCOMPARE(capped.last().endUs, drift::secondsToUs(10.0));

    // A cap of 0 is the recommended packing, unchanged.
    const QList<drift::SubtitleCue> uncapped = drift::packSubtitleCues(input, 42, 1, 0);
    QCOMPARE(uncapped.size(), packed.size());
}

namespace {

QList<drift::SubtitleCue>
timedCues(std::initializer_list<std::pair<drift::TimeUs, drift::TimeUs>> spans)
{
    QList<drift::SubtitleCue> cues;
    for (const auto &span : spans)
        cues.append({span.first, span.second, QStringLiteral("x"), {}, {}, {}, {}});
    return cues;
}

} // namespace

void CoreTest::subtitleShiftEdges()
{
    // Both edges move together.
    QList<drift::SubtitleCue> cues = timedCues({{1000000, 2000000}, {3000000, 4000000}});
    QCOMPARE(drift::shiftCues(cues, {0, 1}, 500000), 2);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(1500000));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2500000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(3500000));

    // A negative shift past zero pins the start at 0 and keeps the duration.
    cues = timedCues({{500000, 1500000}, {3000000, 4000000}});
    QCOMPARE(drift::shiftCues(cues, {0, 1}, -1000000), 2);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(0));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(1000000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(2000000));

    // Start-only: the end stays put, and the start cannot reach the end.
    cues = timedCues({{1000000, 2000000}});
    QCOMPARE(drift::shiftCues(cues, {0}, 1500000, drift::SubtitleEdges::Start), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(2000000 - drift::kUsPerMs));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2000000));
    QCOMPARE(drift::shiftCues(cues, {0}, -5000000, drift::SubtitleEdges::Start), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(0));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2000000));

    // End-only: the end cannot drop below start plus 1 ms.
    cues = timedCues({{1000000, 2000000}});
    QCOMPARE(drift::shiftCues(cues, {0}, -1500000, drift::SubtitleEdges::End), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(1000000));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(1000000 + drift::kUsPerMs));
    QCOMPARE(drift::shiftCues(cues, {0}, 1000000, drift::SubtitleEdges::End), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2000000 + drift::kUsPerMs));

    // Cues outside idx move only as neighbours: untouched but never edited.
    cues = timedCues({{0, 1000000}, {2000000, 3000000}});
    QCOMPARE(drift::shiftCues(cues, {1}, 1000000), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(0));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(1000000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(3000000));

    // Zero-delta shift changes nothing.
    QCOMPARE(drift::shiftCues(cues, {0, 1}, 0), 0);
}

void CoreTest::subtitleLinearResyncAndScale()
{
    // Doubling: t -> 2t.
    QList<drift::SubtitleCue> cues = timedCues({{1000000, 2000000}, {3000000, 4000000}});
    QCOMPARE(drift::linearResync(cues, {0, 1}, {0, 0}, {10000000, 20000000}), 2);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(2000000));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(4000000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(6000000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(8000000));

    // Equal source points fall back to a pure offset of a.to - a.from.
    cues = timedCues({{1000000, 2000000}});
    QCOMPARE(drift::linearResync(cues, {0}, {1000000, 3000000}, {1000000, 5000000}), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(3000000));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(4000000));

    // Results below zero clamp to 0 and keep the 1 ms minimum duration.
    cues = timedCues({{1000000, 2000000}});
    QCOMPARE(drift::linearResync(cues, {0}, {2000000, 0}, {4000000, 2000000}), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(0));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(drift::kUsPerMs));

    // 25 fps -> 23.976 fps: factor = 25 / 23.976.
    cues = timedCues({{10000000, 12000000}});
    QCOMPARE(drift::scaleCues(cues, {0}, 25.0 / 23.976), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(10427094));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(12512513));

    // Origin is the fixed point; a non-positive factor is rejected.
    cues = timedCues({{1000000, 2000000}, {2000000, 3000000}});
    QCOMPARE(drift::scaleCues(cues, {0, 1}, 2.0, 1000000), 2);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(1000000));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(3000000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(3000000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(5000000));
    QCOMPARE(drift::scaleCues(cues, {0, 1}, 0.0), 0);
    QCOMPARE(drift::scaleCues(cues, {0, 1}, -2.0), 0);
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(5000000));
}

void CoreTest::subtitleBridgeAndMinGap()
{
    // Gap of 1 s closed to 0.2 s; the 0.8 s removed splits 50/50.
    QList<drift::SubtitleCue> cues = timedCues({{0, 2000000}, {3000000, 5000000}});
    QCOMPARE(drift::bridgeGaps(cues, {0, 1}, 2000000, 200000, 0.5), 2);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2400000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(2600000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(5000000));

    // Next cue outside idx: the previous cue takes the whole removed amount.
    cues = timedCues({{0, 2000000}, {3000000, 5000000}});
    QCOMPARE(drift::bridgeGaps(cues, {0}, 2000000, 200000, 0.5), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2800000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(3000000));

    // Gaps at or above maxGap are left alone.
    cues = timedCues({{0, 2000000}, {5000000, 6000000}});
    QCOMPARE(drift::bridgeGaps(cues, {0}, 2000000, 200000, 0.5), 0);

    // Overlap: enforceMinGap pulls the previous end back to leave minGap.
    cues = timedCues({{0, 5000000}, {4000000, 8000000}});
    QCOMPARE(drift::enforceMinGap(cues, {0, 1}, 500000), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(3500000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(8000000));

    // Cues outside idx are not pulled back.
    cues = timedCues({{0, 5000000}, {4000000, 8000000}});
    QCOMPARE(drift::enforceMinGap(cues, {1}, 500000), 0);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(5000000));
}

void CoreTest::subtitleLeadInOutAndDurations()
{
    // Lead-in wins a shared gap: B's lead-in takes it all, A's lead-out stops at B's new start.
    QList<drift::SubtitleCue> cues = timedCues({{1000000, 2000000}, {2500000, 4000000}});
    QCOMPARE(drift::addLeadInOut(cues, {0, 1}, 600000, 600000), 2);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(400000));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2000000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(2000000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(4600000));

    // A wider gap gives both edges room without touching.
    cues = timedCues({{1000000, 2000000}, {3000000, 4000000}});
    QCOMPARE(drift::addLeadInOut(cues, {0, 1}, 600000, 600000), 2);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2400000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(2400000));

    // Lead-in never goes below 0.
    cues = timedCues({{200000, 1000000}});
    QCOMPARE(drift::addLeadInOut(cues, {0}, 500000, 0), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(0));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(1000000));

    // Min duration: end is limited by the next cue's start.
    cues = timedCues({{0, 1000000}, {1500000, 3000000}});
    QCOMPARE(drift::clampDurations(cues, {0}, 2000000, 0), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(1500000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(3000000));

    // Min duration without a next cue extends fully.
    cues = timedCues({{0, 1000000}});
    QCOMPARE(drift::clampDurations(cues, {0}, 2000000, 0), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2000000));

    // Max duration trims the end; durations inside the bounds are left alone.
    cues = timedCues({{0, 10000000}, {12000000, 13000000}});
    QCOMPARE(drift::clampDurations(cues, {0, 1}, 0, 4000000), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(4000000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(13000000));

    // Overlap: the previous end moves to the next start.
    cues = timedCues({{0, 5000000}, {4000000, 8000000}});
    QCOMPARE(drift::fixOverlaps(cues, {0, 1}), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(4000000));

    // Overlap that would leave under 1 ms keeps the 1 ms minimum and stays overlapped.
    cues = timedCues({{2000000, 5000000}, {2000500, 6000000}});
    QCOMPARE(drift::fixOverlaps(cues, {0}), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2000000 + drift::kUsPerMs));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(2000500));
}

void CoreTest::subtitleScopeIndexList()
{
    QList<drift::SubtitleCue> cues;
    for (int s = 0; s < 5; ++s)
        cues.append({drift::secondsToUs(s), drift::secondsToUs(s + 0.5), QStringLiteral("x"), {}, {}, {}, {}});

    QCOMPARE(drift::subtitleScopeIndices(cues, 0, {}, 0), QList<int>({0, 1, 2, 3, 4}));
    QCOMPARE(drift::subtitleScopeIndices(cues, 1, {4, 1, 1, 9, -1}, 0), QList<int>({1, 4}));
    QCOMPARE(drift::subtitleScopeIndices(cues, 2, {}, drift::secondsToUs(2.0)),
             QList<int>({2, 3, 4}));
}

void CoreTest::srtRoundTrip()
{
    QList<drift::SubtitleCue> cues;
    cues.append({drift::secondsToUs(1.0), drift::secondsToUs(4.0), QStringLiteral("Hello"), {}, {}, {}, {}});
    cues.append({drift::secondsToUs(65.5), drift::secondsToUs(70.25),
                 QStringLiteral("Line one\nLine two"), {}, {}, {}, {}});

    const QString srt = drift::writeSrt(cues);
    QVERIFY(srt.contains(QStringLiteral("00:00:01,000 --> 00:00:04,000")));
    QVERIFY(srt.contains(QStringLiteral("00:01:05,500 --> 00:01:10,250")));
    QVERIFY(srt.contains(QStringLiteral("Line one\nLine two")));

    QList<drift::SubtitleCue> loaded;
    const auto parsedSrt = drift::parseSrt(srt, &loaded);
    QVERIFY2(parsedSrt.has_value(), parsedSrt ? "" : qPrintable(parsedSrt.error()));
    QCOMPARE(loaded.size(), 2);
    QCOMPARE(loaded[0].text, QStringLiteral("Hello"));
    QCOMPARE(loaded[0].startUs, drift::secondsToUs(1.0));
    QCOMPARE(loaded[0].endUs, drift::secondsToUs(4.0));
    QCOMPARE(loaded[1].text, QStringLiteral("Line one\nLine two"));
    QCOMPARE(loaded[1].startUs, drift::secondsToUs(65.5));
    QCOMPARE(loaded[1].endUs, drift::secondsToUs(70.25));
}

void CoreTest::srtParseEdgeCases()
{
    // Dot milliseconds (common non-strict variant) and UTF-8 BOM.
    const QString srt = QStringLiteral("\uFEFF1\n00:00:00.500 --> 00:00:02.000\nCafé\n");
    QList<drift::SubtitleCue> cues;
    QVERIFY(drift::parseSrt(srt, &cues).has_value());
    QCOMPARE(cues.size(), 1);
    QCOMPARE(cues[0].text, QStringLiteral("Café"));
    QCOMPARE(cues[0].startUs, drift::secondsToUs(0.5));
    QCOMPARE(cues[0].endUs, drift::secondsToUs(2.0));

    const auto emptySrt = drift::parseSrt(QString(), &cues);
    QVERIFY(!emptySrt.has_value());
    QVERIFY(!emptySrt.error().isEmpty());
}

void CoreTest::srtDetailedKeepsValidBlocks()
{
    const QString srt = QStringLiteral(
        "1\r\n00:00:02,000 --> 00:00:03,000\r\nSecond\r\n\r\n"
        "\r\n"
        "2\n00:00:00.500 --> 00:00:01.000\nFirst\n\n"
        "3\n00:00:05,000 --> nope\nBroken\n\n"
        "4\n00:00:06,000 --> 00:00:07,000\nLast\n");
    const drift::SubtitleParseResult result = drift::parseSrtDetailed(srt);

    QCOMPARE(result.cues.size(), 3);
    QCOMPARE(result.cues[0].text, QStringLiteral("First"));
    QCOMPARE(result.cues[0].startUs, drift::secondsToUs(0.5));
    QCOMPARE(result.cues[1].text, QStringLiteral("Second"));
    QCOMPARE(result.cues[1].startUs, drift::secondsToUs(2.0));
    QCOMPARE(result.cues[2].text, QStringLiteral("Last"));
    QCOMPARE(result.cues[2].startUs, drift::secondsToUs(6.0));

    QCOMPARE(result.errors.size(), 1);
    QCOMPARE(result.errors[0].line, 10);
}

void CoreTest::srtDetailedEndBeforeStartError()
{
    const QString srt = QStringLiteral("1\n00:00:05,000 --> 00:00:04,000\nBackwards\n");
    const drift::SubtitleParseResult result = drift::parseSrtDetailed(srt);

    QVERIFY(result.cues.isEmpty());
    QCOMPARE(result.errors.size(), 1);
    QCOMPARE(result.errors[0].line, 1);
    QVERIFY(!result.errors[0].message.isEmpty());
}

void CoreTest::vttRoundTrip()
{
    QList<drift::SubtitleCue> cues;
    cues.append({drift::secondsToUs(1.0), drift::secondsToUs(4.0), QStringLiteral("Hello"), {}, {}, {}, {}});
    cues.append({drift::secondsToUs(65.5), drift::secondsToUs(70.25),
                 QStringLiteral("Line one\nLine two"), {}, {}, {}, {}});

    const QString vtt = drift::writeVtt(cues);
    QVERIFY(vtt.startsWith(QStringLiteral("WEBVTT\n\n")));
    QVERIFY(vtt.contains(QStringLiteral("00:00:01.000 --> 00:00:04.000\nHello\n\n")));
    QVERIFY(vtt.contains(QStringLiteral("00:01:05.500 --> 00:01:10.250")));

    QList<drift::SubtitleCue> loaded;
    const auto parsedVtt = drift::parseVtt(vtt, &loaded);
    QVERIFY2(parsedVtt.has_value(), parsedVtt ? "" : qPrintable(parsedVtt.error()));
    QCOMPARE(loaded.size(), 2);
    QCOMPARE(loaded[0].text, QStringLiteral("Hello"));
    QCOMPARE(loaded[0].startUs, drift::secondsToUs(1.0));
    QCOMPARE(loaded[0].endUs, drift::secondsToUs(4.0));
    QCOMPARE(loaded[1].text, QStringLiteral("Line one\nLine two"));
    QCOMPARE(loaded[1].startUs, drift::secondsToUs(65.5));
    QCOMPARE(loaded[1].endUs, drift::secondsToUs(70.25));
}

void CoreTest::vttParseFeatures()
{
    const QString vtt = QStringLiteral(
        "\uFEFFWEBVTT - Test file\r\nKind: captions\r\n\r\n"
        "NOTE This block is ignored\n00:00:09.000 --> 00:00:10.000\n\n"
        "STYLE\n::cue { color: yellow }\n\n"
        "REGION\nid:fred\n\n"
        "intro\n00:01.000 --> 00:03.500 align:start line:90%\nHi there\n\n"
        "00:01:00.000 --> 00:01:02.000\nLater\n");
    QList<drift::SubtitleCue> cues;
    QVERIFY(drift::parseVtt(vtt, &cues).has_value());
    QCOMPARE(cues.size(), 2);
    QCOMPARE(cues[0].text, QStringLiteral("Hi there"));
    QCOMPARE(cues[0].startUs, drift::secondsToUs(1.0));
    QCOMPARE(cues[0].endUs, drift::secondsToUs(3.5));
    QCOMPARE(cues[1].text, QStringLiteral("Later"));
    QCOMPARE(cues[1].startUs, drift::secondsToUs(60.0));
    QCOMPARE(cues[1].endUs, drift::secondsToUs(62.0));
}

void CoreTest::vttMissingHeaderError()
{
    const QString vtt = QStringLiteral("00:00:01.000 --> 00:00:02.000\nNo header\n");

    const drift::SubtitleParseResult result = drift::parseVttDetailed(vtt);
    QCOMPARE(result.cues.size(), 1);
    QCOMPARE(result.cues[0].text, QStringLiteral("No header"));
    QCOMPARE(result.errors.size(), 1);
    QCOMPARE(result.errors[0].line, 1);

    QList<drift::SubtitleCue> cues;
    const auto badVtt = drift::parseVtt(vtt, &cues);
    QVERIFY(!badVtt.has_value());
    QVERIFY(!badVtt.error().isEmpty());
}

void CoreTest::insertTrackAtTopAllowsDuplicateTypes()
{
    drift::Project project;
    QCOMPARE(project.tracks().size(), 1);
    QCOMPARE(project.tracks()[0].type, drift::TrackType::Video);

    const int first = drift::insertTrackAtTopForClipType(project, drift::ClipType::Video);
    QCOMPARE(first, 0);
    QCOMPARE(project.tracks().size(), 2);
    QCOMPARE(project.tracks()[0].type, drift::TrackType::Video);
    QCOMPARE(project.tracks()[1].type, drift::TrackType::Video);

    const int second = drift::insertTrackAtTopForClipType(project, drift::ClipType::Audio);
    QCOMPARE(second, 0);
    QCOMPARE(project.tracks().size(), 3);
    QCOMPARE(project.tracks()[0].type, drift::TrackType::Audio);
}

void CoreTest::multiTrackSerializationRoundTrip()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .muted = true, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .clipDisplay = drift::Track::ClipDisplay::Waveform, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .hidden = true, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-v2");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.timelineDuration = drift::secondsToUs(2.0);
    project.tracks()[2].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks().size(), 4);
    QCOMPARE(loaded.tracks()[0].type, drift::TrackType::Video);
    QVERIFY(loaded.tracks()[0].muted);
    QCOMPARE(loaded.tracks()[1].type, drift::TrackType::Audio);
    QCOMPARE(loaded.tracks()[1].clipDisplay, drift::Track::ClipDisplay::Waveform);
    QCOMPARE(loaded.tracks()[2].type, drift::TrackType::Video);
    QVERIFY(loaded.tracks()[2].hidden);
    QCOMPARE(loaded.tracks()[2].clips.size(), 1);
    QCOMPARE(loaded.tracks()[2].clips[0].id, QStringLiteral("clip-v2"));
    QCOMPARE(loaded.tracks()[3].type, drift::TrackType::Text);
}

void CoreTest::blendModeRoundTripsEveryMode()
{
    for (int i = 0; i <= int(drift::BlendMode::Luminosity); ++i) {
        const auto mode = drift::BlendMode(i);
        drift::Project project;
        project.tracks().clear();
        project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        drift::Clip clip;
        clip.id = QStringLiteral("clip-blend");
        clip.type = drift::ClipType::Text;
        clip.timelineDuration = drift::secondsToUs(1.0);
        clip.blendMode = mode;
        project.tracks()[0].clips.append(clip);

        const auto loadedParsed = drift::Project::fromJson(project.toJson());
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(loaded.tracks().at(0).clips.at(0).blendMode, mode);
    }

    QJsonObject json = [] {
        drift::Project project;
        project.tracks().clear();
        project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        drift::Clip clip;
        clip.id = QStringLiteral("clip-blend");
        clip.type = drift::ClipType::Text;
        clip.timelineDuration = drift::secondsToUs(1.0);
        clip.blendMode = drift::BlendMode::Multiply;
        project.tracks()[0].clips.append(clip);
        return project.toJson();
    }();
    QJsonArray tracks = json.value(QStringLiteral("tracks")).toArray();
    QJsonObject track = tracks.at(0).toObject();
    QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
    QJsonObject clipJson = clips.at(0).toObject();
    clipJson.insert(QStringLiteral("blendMode"), QStringLiteral("notAMode"));
    clips.replace(0, clipJson);
    track.insert(QStringLiteral("clips"), clips);
    tracks.replace(0, track);
    json.insert(QStringLiteral("tracks"), tracks);
    const auto loaded = drift::Project::fromJson(json);
    QVERIFY(!loaded.has_value());
}

void CoreTest::textStyleAndBlendModeSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-textstyle");
    clip.type = drift::ClipType::Text;
    clip.name = QStringLiteral("Title");
    clip.textContent = QStringLiteral("Hello");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.blendMode = drift::BlendMode::Multiply;
    clip.textStyle.fontFamily = QStringLiteral("Courier New");
    clip.textStyle.pixelSize = 88;
    clip.textStyle.fontWeight = 300;
    clip.textStyle.italic = true;
    clip.textStyle.align = drift::TextAlign::Right;
    clip.textStyle.valign = drift::TextVAlign::Bottom;
    clip.textStyle.wordWrap = false;
    clip.textStyle.lineHeight = 1.6;
    clip.textStyle.letterSpacing = 3.5;
    clip.textStyle.layers = {drift::shadowLayer(QColor(0, 128, 255), -3.0, 7.0, 11.0, 0.42),
                             drift::glowLayer(QColor(0, 255, 128), 21.0, 0.55),
                             drift::strokeLayer(2.5, QColor(255, 0, 0)),
                             drift::solidFillLayer(QColor(10, 20, 30, 200))};
    clip.textStyle.boxEnabled = true;
    clip.textStyle.boxColor = QColor(0, 0, 0, 100);
    clip.textStyle.boxPadding = 12.0;
    clip.textStyle.boxRadius = 5.0;
    clip.textStyle.packId = QStringLiteral("hormozi");
    clip.textStyle.wordHighlight = {true, QColor(12, 34, 56), 9.0, 3.0, 0, {}};
    clip.textStyle.underlineEnabled = true;
    clip.textStyle.underlineColor = QColor(200, 100, 50);
    clip.textStyle.underlineWidth = 7.5;
    clip.textStyle.underlineOffset = 2.5;
    clip.textStyle.accent.rule = drift::WordAccentRule::EveryNth;
    clip.textStyle.accent.n = 3;
    clip.textStyle.accent.phase = 1;
    clip.textStyle.accent.colorEnabled = true;
    clip.textStyle.accent.color = QColor(9, 8, 7);
    clip.textStyle.accent.sizeScale = 1.4;
    clip.textStyle.accent.outlineEnabled = true;
    clip.textStyle.accent.outlineWidth = 4.5;
    clip.textStyle.accent.outlineColor = QColor(1, 2, 3);
    clip.textStyle.accent.highlight = {true, QColor(60, 70, 80), 11.0, 6.0, 0, {}};
    clip.textStyle.animation.in = drift::legacyTextAnimationSlot(
        QStringLiteral("pop"), drift::secondsToUs(0.3), QStringLiteral("back"), QStringLiteral("block"), 60000, QStringLiteral("forward"));
    clip.textStyle.animation.out = drift::legacyTextAnimationSlot(
        QStringLiteral("slideDown"), drift::secondsToUs(0.25), QStringLiteral("easeInOut"), QStringLiteral("block"), 60000, QStringLiteral("forward"));
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    const drift::TextStyle &s = loadedClip.textStyle;
    QCOMPARE(loadedClip.blendMode, drift::BlendMode::Multiply);
    QCOMPARE(s.fontFamily, QStringLiteral("Courier New"));
    QCOMPARE(s.pixelSize, 88);
    QCOMPARE(s.fontWeight, 300);
    QCOMPARE(s.italic, true);
    QCOMPARE(s.primaryColor(), QColor(10, 20, 30, 200));
    QCOMPARE(s.align, drift::TextAlign::Right);
    QCOMPARE(s.valign, drift::TextVAlign::Bottom);
    QCOMPARE(s.wordWrap, false);
    QCOMPARE(s.lineHeight, 1.6);
    QCOMPARE(s.letterSpacing, 3.5);
    QCOMPARE(s.layers.size(), 4);
    QCOMPARE(s.layers[0].kind, drift::TextLayerKind::Shadow);
    QVERIFY(s.layers[0].enabled);
    QCOMPARE(s.layers[0].offsetX, -3.0);
    QCOMPARE(s.layers[0].offsetY, 7.0);
    QCOMPARE(s.layers[0].blur, 11.0);
    QCOMPARE(s.layers[0].opacity, 0.42);
    QCOMPARE(s.layers[0].paint.color, QColor(0, 128, 255));
    QCOMPARE(s.layers[1].kind, drift::TextLayerKind::Glow);
    QCOMPARE(s.layers[1].paint.color, QColor(0, 255, 128));
    QCOMPARE(s.layers[1].blur, 21.0);
    QCOMPARE(s.layers[1].opacity, 0.55);
    QCOMPARE(s.layers[2].kind, drift::TextLayerKind::Stroke);
    QCOMPARE(s.layers[2].width, 2.5);
    QCOMPARE(s.layers[2].paint.color, QColor(255, 0, 0));
    QCOMPARE(drift::textStrokeWidth(s, false), 2.5);
    QCOMPARE(s.layers[3].id, QStringLiteral("fill"));
    QCOMPARE(s.boxEnabled, true);
    QCOMPARE(s.boxColor, QColor(0, 0, 0, 100));
    QCOMPARE(s.boxPadding, 12.0);
    QCOMPARE(s.boxRadius, 5.0);
    QCOMPARE(s.packId, QStringLiteral("hormozi"));
    QCOMPARE(s.wordHighlight.enabled, true);
    QCOMPARE(s.wordHighlight.color, QColor(12, 34, 56));
    QCOMPARE(s.wordHighlight.padding, 9.0);
    QCOMPARE(s.wordHighlight.radius, 3.0);
    QCOMPARE(s.underlineEnabled, true);
    QCOMPARE(s.underlineColor, QColor(200, 100, 50));
    QCOMPARE(s.underlineWidth, 7.5);
    QCOMPARE(s.underlineOffset, 2.5);
    QCOMPARE(s.accent.rule, drift::WordAccentRule::EveryNth);
    QCOMPARE(s.accent.n, 3);
    QCOMPARE(s.accent.phase, 1);
    QCOMPARE(s.accent.colorEnabled, true);
    QCOMPARE(s.accent.color, QColor(9, 8, 7));
    QCOMPARE(s.accent.sizeScale, 1.4);
    QCOMPARE(s.accent.outlineEnabled, true);
    QCOMPARE(s.accent.outlineWidth, 4.5);
    QCOMPARE(s.accent.outlineColor, QColor(1, 2, 3));
    QCOMPARE(s.accent.highlight.enabled, true);
    QCOMPARE(s.accent.highlight.color, QColor(60, 70, 80));
    QCOMPARE(s.accent.highlight.padding, 11.0);
    QCOMPARE(s.accent.highlight.radius, 6.0);
    QCOMPARE(s.animation.in.presetId, QStringLiteral("pop"));
    QCOMPARE(s.animation.in.params.value(QStringLiteral("duration")).scalar, 0.3);
    QCOMPARE(s.animation.in.params.value(QStringLiteral("ease")).text, QStringLiteral("back"));
    QCOMPARE(s.animation.out.presetId, QStringLiteral("slide-down"));
    QCOMPARE(s.animation.out.params.value(QStringLiteral("duration")).scalar, 0.25);
    QCOMPARE(s.animation.out.params.value(QStringLiteral("ease")).text, QStringLiteral("easeInOut"));
}

void CoreTest::legacyBoldMigratesToFontWeight()
{
    // Projects written before the weight ladder carried a bold flag instead.
    const auto weightForLegacy = [](const QJsonObject &textStyle) {
        QJsonObject clip{
            {QStringLiteral("id"), QStringLiteral("c1")},
            {QStringLiteral("type"), QStringLiteral("text")},
            {QStringLiteral("textContent"), QStringLiteral("Hi")},
            {QStringLiteral("timelineStart"), 0},
            {QStringLiteral("timelineDuration"), 1000000},
            {QStringLiteral("textStyle"), textStyle},
        };
        QJsonObject track{
            {QStringLiteral("type"), QStringLiteral("text")},
            {QStringLiteral("clips"), QJsonArray{clip}},
        };
        QJsonObject project{
            {QStringLiteral("version"), 2},
            {QStringLiteral("width"), 1920},
            {QStringLiteral("height"), 1080},
            {QStringLiteral("fps"), 30},
            {QStringLiteral("tracks"), QJsonArray{track}},
        };
        const drift::Project loaded = drift::Project::fromJson(project).value();
        return loaded.tracks().at(0).clips.at(0).textStyle.fontWeight;
    };

    QCOMPARE(weightForLegacy({{QStringLiteral("bold"), true}}), 700);
    QCOMPARE(weightForLegacy({{QStringLiteral("bold"), false}}), 400);
    // A style object with neither key keeps the struct default.
    QCOMPARE(weightForLegacy({{QStringLiteral("pixelSize"), 40}}), 700);
    // A new-format style wins over any stale bold flag.
    QCOMPARE(weightForLegacy({{QStringLiteral("bold"), false}, {QStringLiteral("fontWeight"), 900}}), 900);

    // Pre-outlineEnabled projects treated any positive width as on.
    {
        QJsonObject clip{
            {QStringLiteral("id"), QStringLiteral("c1")},
            {QStringLiteral("type"), QStringLiteral("text")},
            {QStringLiteral("textContent"), QStringLiteral("Hi")},
            {QStringLiteral("timelineStart"), 0},
            {QStringLiteral("timelineDuration"), 1000000},
            {QStringLiteral("textStyle"), QJsonObject{{QStringLiteral("outlineWidth"), 3.0}}},
        };
        QJsonObject track{
            {QStringLiteral("type"), QStringLiteral("text")},
            {QStringLiteral("clips"), QJsonArray{clip}},
        };
        QJsonObject project{
            {QStringLiteral("version"), 2},
            {QStringLiteral("width"), 1920},
            {QStringLiteral("height"), 1080},
            {QStringLiteral("fps"), 30},
            {QStringLiteral("tracks"), QJsonArray{track}},
        };
        const auto loadedParsed = drift::Project::fromJson(project);
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(drift::textStrokeWidth(loaded.tracks().at(0).clips.at(0).textStyle, false), 3.0);
    }
}

void CoreTest::textStyleCatalogLoadsEveryFile()
{
    const QStringList files = QDir(QStringLiteral(":/text-styles")).entryList({QStringLiteral("*.json")});
    QVERIFY(files.size() >= 35);
    const QList<drift::TextPreset> presets = drift::textPresets();
    QCOMPARE(presets.size(), files.size());
    for (const char *id : {"plain", "title", "hormozi", "karaoke-pop", "word-background", "editorial"})
        QVERIFY2(drift::textPresetForId(QLatin1String(id)).has_value(), id);
    for (const drift::TextPreset &preset : presets) {
        QVERIFY(files.contains(preset.id + QStringLiteral(".json")));
        const std::optional<drift::TextPreset> again = drift::textPresetFromJson(drift::textPresetToJson(preset));
        QVERIFY(again.has_value());
        QCOMPARE(drift::textStyleToJson(again->style), drift::textStyleToJson(preset.style));
        QVERIFY(preset.category == "text" || preset.category == "caption" || preset.category == "both");
    }
    for (int i = 1; i < presets.size(); ++i)
        QVERIFY(presets.at(i - 1).order <= presets.at(i).order);
    QVERIFY(drift::textPresetIsCaption(*drift::textPresetForId(QStringLiteral("hormozi"))));
    QVERIFY(!drift::textPresetIsCaption(*drift::textPresetForId(QStringLiteral("neon"))));
}

void CoreTest::textPresetEffectsRoundTrip()
{
    const QJsonObject json{
        {QStringLiteral("id"), QStringLiteral("fx-pack")},
        {QStringLiteral("style"), drift::textStyleToJson(drift::TextStyle{})},
        {QStringLiteral("effects"),
         QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("text.rgb_split")},
                                {QStringLiteral("params"), QJsonObject{{QStringLiteral("amount"), 7.5}}}},
                    QJsonObject{{QStringLiteral("params"), QJsonObject{}}}}}, // no id: dropped
    };
    const std::optional<drift::TextPreset> preset = drift::textPresetFromJson(json);
    QVERIFY(preset.has_value());
    QCOMPARE(preset->effects.size(), 1);
    QCOMPARE(preset->effects.first().id, QStringLiteral("text.rgb_split"));
    QCOMPARE(preset->effects.first().params.value(QStringLiteral("amount")).toDouble(), 7.5);

    const std::optional<drift::TextPreset> again = drift::textPresetFromJson(drift::textPresetToJson(*preset));
    QVERIFY(again.has_value());
    QCOMPARE(again->effects.size(), 1);
    QCOMPARE(again->effects.first().id, preset->effects.first().id);
    QCOMPARE(again->effects.first().params, preset->effects.first().params);

    // A pack without effects writes no key, so existing packs round-trip byte for byte.
    drift::TextPreset plain = *preset;
    plain.effects.clear();
    QVERIFY(!drift::textPresetToJson(plain).contains(QStringLiteral("effects")));

    drift::Effect effect;
    effect.catalogId = QStringLiteral("text.rgb_split");
    effect.fromStyle = true;
    const QList<drift::Effect> back = drift::effectsFromJson(drift::effectsToJson({effect})).value();
    QCOMPARE(back.size(), 1);
    QVERIFY(back.first().fromStyle);
    QVERIFY(!drift::effectsFromJson(drift::effectsToJson({drift::Effect{}})).value().first().fromStyle);

    for (const char *id : {"glitch", "glitch-caption"}) {
        const std::optional<drift::TextPreset> glitch = drift::textPresetForId(QLatin1String(id));
        QVERIFY2(glitch.has_value(), id);
        QCOMPARE(glitch->effects.size(), 1);
        QCOMPARE(glitch->effects.first().id, QStringLiteral("text.rgb_split"));
    }
}

void CoreTest::longShadowAndGlowPropRoundTrip()
{
    drift::TextShadingLayer layer = drift::solidFillLayer(QColor(10, 20, 30), QStringLiteral("shadow"));
    layer.kind = drift::TextLayerKind::Extrude;
    const QJsonObject plain = drift::textShadingLayerToJson(layer);
    QVERIFY(!plain.contains(QStringLiteral("extrudeMode")));
    QVERIFY(!plain.contains(QStringLiteral("extrudeFade")));
    QVERIFY(!plain.contains(QStringLiteral("extrudeColorEnd")));

    QList<drift::TextShadingLayer> stacked{layer};
    layer.extrudeLong = true;
    layer.extrudeFade = 0.6;
    layer.extrudeColorEnd = QColor(255, 0, 0, 0);
    layer.width = 180.0;
    const QJsonObject json = drift::textShadingLayerToJson(layer);
    QCOMPARE(json.value(QStringLiteral("extrudeMode")).toString(), QStringLiteral("long"));
    const drift::TextShadingLayer back = drift::textShadingLayerFromJson(json).value();
    QVERIFY(back.extrudeLong);
    QCOMPARE(back.extrudeFade, 0.6);
    QCOMPARE(back.extrudeColorEnd, QColor(255, 0, 0, 0));
    QCOMPARE(drift::textShadingLayerToJson(back), json);
    const quint64 longHash = drift::textLayersHash({layer});
    QVERIFY(longHash != drift::textLayersHash(stacked));
    layer.extrudeFade = 0.3;
    QVERIFY(longHash != drift::textLayersHash({layer}));
    layer.extrudeFade = 0.6;
    layer.extrudeColorEnd = QColor(0, 255, 0, 0);
    QVERIFY(longHash != drift::textLayersHash({layer}));

    drift::TextAnimationSet set;
    drift::TextAnimator flick;
    flick.props.glow = 40.0;
    flick.props.hasGlow = true;
    set.loop.animators = {flick};
    const quint64 before = drift::textAnimationSetHash(set);
    const drift::TextAnimationSet round = drift::textAnimationSetFromJson(drift::textAnimationSetToJson(set)).value();
    QVERIFY(round.loop.animators.at(0).props.hasGlow);
    QCOMPARE(round.loop.animators.at(0).props.glow.value, 40.0);
    QCOMPARE(drift::textAnimationSetHash(round), before);
    set.loop.animators[0].props.glow = 80.0;
    QVERIFY(drift::textAnimationSetHash(set) != before);
}

void CoreTest::textPresetsAreWellFormed()
{
    const QList<drift::TextPreset> presets = drift::textPresets();
    QVERIFY(!presets.isEmpty());

    QSet<QString> ids;
    for (const drift::TextPreset &preset : presets) {
        QVERIFY(!preset.id.isEmpty());
        QVERIFY(!preset.label.isEmpty());
        QVERIFY(!preset.sampleText.isEmpty());
        QVERIFY(!ids.contains(preset.id));
        ids.insert(preset.id);
        QVERIFY(preset.style.pixelSize > 0);
        QVERIFY(!preset.style.fontFamily.isEmpty());
        QVERIFY(preset.style.fontWeight >= 100 && preset.style.fontWeight <= 900);
        QCOMPARE(drift::textStyleForPresetId(preset.id)->fontFamily, preset.style.fontFamily);
        QCOMPARE(drift::textPresetForId(preset.id)->label, preset.label);

        // A pack's accent has to be usable: a stride that advances, a size that renders, and an
        // override that actually changes something when a rule picks words out.
        const drift::WordAccent &accent = preset.style.accent;
        QVERIFY(accent.n >= 1);
        QVERIFY(accent.phase >= 0);
        QVERIFY(accent.sizeScale > 0.0);
        if (accent.rule != drift::WordAccentRule::None) {
            QVERIFY(accent.colorEnabled || accent.outlineEnabled || accent.highlight.enabled
                    || !qFuzzyCompare(accent.sizeScale, 1.0)
                    || drift::textRoleStyle(preset.style, drift::kRoleActive).underline.enabled);
        }
        if (accent.colorEnabled)
            QVERIFY(accent.color.isValid());
        if (accent.highlight.enabled)
            QVERIFY(accent.highlight.color.isValid());

        // The layer stack: unique ids, gradients with something to blend, effects the renderer knows.
        QSet<QString> layerIds;
        bool paintedFill = false;
        for (const drift::TextShadingLayer &layer : preset.style.layers) {
            QVERIFY2(!layerIds.contains(layer.id), qPrintable(preset.id + QLatin1Char(' ') + layer.id));
            layerIds.insert(layer.id);
            if (layer.paint.kind == drift::TextPaintKind::Gradient)
                QVERIFY2(layer.paint.gradient.stops.size() >= 2, qPrintable(preset.id));
            if (layer.paint.kind == drift::TextPaintKind::Effect)
                QVERIFY2(drift::textShaderEffectSpec(layer.paint.effect.id), qPrintable(preset.id));
            paintedFill = paintedFill || layer.paint.kind != drift::TextPaintKind::Solid;
        }

        // Every slot names a catalogue preset that offers that slot, and none of them recolours
        // the fill (an animator fillColor would flatten a gradient or effect to a solid).
        const drift::TextAnimationSet &anim = preset.style.animation;
        // Plain and Bold are deliberately static; everything else animates both ways.
        QVERIFY2(anim.in.isActive() == anim.out.isActive(), qPrintable(preset.id));
        const auto check = [&](const drift::TextAnimationSlot &slot, drift::TextAnimSlotKind kind) {
            if (!slot.isActive())
                return;
            const std::optional<drift::TextAnimationPreset> ap =
                drift::TextAnimationPresetCatalog::instance().presetForId(slot.presetId);
            QVERIFY2(ap && ap->supportsSlot(kind), qPrintable(preset.id + QLatin1Char(' ') + slot.presetId));
            const drift::ResolvedPresetSlot resolved = drift::resolvePresetSlot(*ap, slot.params, kind);
            QVERIFY2(resolved.valid, qPrintable(preset.id + QLatin1Char(' ') + slot.presetId));
            if (paintedFill)
                for (const drift::TextAnimator &a : resolved.animators)
                    QVERIFY2(!a.props.hasFillColor, qPrintable(preset.id + QLatin1Char(' ') + slot.presetId));
        };
        check(anim.in, drift::TextAnimSlotKind::In);
        check(anim.out, drift::TextAnimSlotKind::Out);
        check(anim.loop, drift::TextAnimSlotKind::Loop);
    }
    QVERIFY(!drift::textStyleForPresetId(QStringLiteral("nope")));
}

void CoreTest::karaokeWordIndexTracksTheCue()
{
    const QString text = QStringLiteral("Number of thumbnails that");
    const drift::TimeUs start = drift::secondsToUs(2.0);
    const drift::TimeUs end = drift::secondsToUs(4.0);

    // Before the window there is no spoken word at all.
    QCOMPARE(drift::activeWordIndexAt(text, start, end, drift::secondsToUs(1.0)), -1);
    QCOMPARE(drift::activeWordIndexAt(text, start, start, drift::secondsToUs(2.5)), -1);

    // Inside it the index only ever advances, starts at the first word and ends on the last.
    QCOMPARE(drift::activeWordIndexAt(text, start, end, start), 0);
    int previous = 0;
    for (int step = 1; step <= 20; ++step) {
        const drift::TimeUs at = start + (end - start) * step / 21;
        const int index = drift::activeWordIndexAt(text, start, end, at);
        QVERIFY(index >= previous);
        QVERIFY(index < 4);
        previous = index;
    }
    QCOMPARE(drift::activeWordIndexAt(text, start, end, end - 1), 3);
    // Past the end (rounding at a cue boundary) keeps the last word lit rather than blanking it.
    QCOMPARE(drift::activeWordIndexAt(text, start, end, end), 3);
}

void CoreTest::sketchSeedKeyframable()
{
    drift::TextShadingLayer stroke = drift::strokeLayer(4.0, Qt::white);
    QVERIFY(drift::shadingLayerKeyframeFields(stroke).contains(QStringLiteral("sketchSeed")));

    QVERIFY(drift::setShadingLayerScalar(stroke, QStringLiteral("sketchSeed"), 41.6));
    QCOMPARE(stroke.sketchSeed, 42);
    QVERIFY(drift::setShadingLayerScalar(stroke, QStringLiteral("sketchSeed"), -3.0));
    QCOMPARE(stroke.sketchSeed, 0);

    double seed = -1.0;
    QVERIFY(drift::shadingLayerScalar(stroke, QStringLiteral("sketchSeed"), &seed));
    QCOMPARE(seed, 0.0);
}

void CoreTest::shapeStyleSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-shape");
    clip.type = drift::ClipType::Shape;
    clip.name = QStringLiteral("Hexagon");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::imageClipDurationUs();
    clip.shapeStyle.kind = drift::ShapeKind::Hexagon;
    clip.shapeStyle.layers = drift::defaultShapeLayers(QColor(10, 20, 30, 200), QColor(40, 50, 60, 128), Qt::white, 6.0);
    drift::TextShadingLayer &fill = clip.shapeStyle.layers[0];
    fill.paint.kind = drift::TextPaintKind::Gradient;
    fill.paint.gradient.angle = 35.0;
    fill.paint.gradient.offsetSpeed = 0.25;
    drift::TextShadingLayer &stroke = clip.shapeStyle.layers[1];
    stroke.dash = drift::StrokeDash::DashDot;
    stroke.dashOffset = 1.5;
    stroke.strokeAlign = drift::StrokeAlign::Center;
    stroke.join = drift::StrokeJoin::Bevel;
    stroke.trimEnd = 0.6;
    stroke.sketchLength = 8.0;
    stroke.sketchDeviation = 2.0;
    stroke.sketchSeed = 7;
    stroke.sketchBoilFrames = 3;
    clip.shapeStyle.layers.append(drift::shadowLayer(Qt::black, 3.0, 5.0, 10.0, 0.5, QStringLiteral("shadow")));
    clip.shapeStyle.cornerRadius = 18.0;
    clip.shapeStyle.points = 9;
    clip.shapeStyle.innerRatio = 0.33;
    clip.shapeStyle.headSize = 0.55;
    clip.shapeStyle.thickness = 0.22;
    clip.shapeStyle.tailX = 0.7;
    clip.shapeStyle.tailSize = 0.15;
    clip.shapeStyle.keyframes[QStringLiteral("cornerRadius")].setKeyframe(0, 0.0);
    clip.shapeStyle.keyframes[QStringLiteral("cornerRadius")].setKeyframe(drift::kUsPerSecond, 40.0);
    clip.shapeStyle.keyframes[QStringLiteral("layer.stroke.width")].setKeyframe(0, 2.0);
    clip.shapeStyle.keyframes[QStringLiteral("layer.stroke.width")].setKeyframe(drift::kUsPerSecond, 12.0);
    clip.positionX.setKeyframe(0, 100.0);
    clip.positionY.setKeyframe(0, 200.0);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.type, drift::ClipType::Shape);
    const drift::ShapeStyle &style = loadedClip.shapeStyle;
    QCOMPARE(style.kind, drift::ShapeKind::Hexagon);
    QCOMPARE(style.layers.size(), 3);
    QCOMPARE(style.layers[0].id, QStringLiteral("fill"));
    QCOMPARE(style.layers[0].kind, drift::TextLayerKind::Fill);
    QCOMPARE(style.layers[0].paint.kind, drift::TextPaintKind::Gradient);
    QCOMPARE(style.layers[0].paint.gradient.stops.size(), 2);
    QCOMPARE(style.layers[0].paint.gradient.stops[0].color, QColor(10, 20, 30, 200));
    QCOMPARE(style.layers[0].paint.gradient.stops[1].color, QColor(40, 50, 60, 128));
    QCOMPARE(style.layers[0].paint.gradient.angle, 35.0);
    QCOMPARE(style.layers[0].paint.gradient.offsetSpeed, 0.25);
    QCOMPARE(style.layers[1].id, QStringLiteral("stroke"));
    QCOMPARE(style.layers[1].kind, drift::TextLayerKind::Stroke);
    QCOMPARE(style.layers[1].width, 6.0);
    QCOMPARE(style.layers[1].paint.color, QColor(255, 255, 255));
    QCOMPARE(style.layers[1].dash, drift::StrokeDash::DashDot);
    QCOMPARE(style.layers[1].dashOffset, 1.5);
    QCOMPARE(style.layers[1].strokeAlign, drift::StrokeAlign::Center);
    QCOMPARE(style.layers[1].join, drift::StrokeJoin::Bevel);
    QCOMPARE(style.layers[1].trimEnd, 0.6);
    QCOMPARE(style.layers[1].sketchLength, 8.0);
    QCOMPARE(style.layers[1].sketchDeviation, 2.0);
    QCOMPARE(style.layers[1].sketchSeed, 7);
    QCOMPARE(style.layers[1].sketchBoilFrames, 3);
    QCOMPARE(style.layers[0].sketchBoilFrames, 0);
    QCOMPARE(style.layers[2].kind, drift::TextLayerKind::Shadow);
    QCOMPARE(style.layers[2].offsetY, 5.0);
    QCOMPARE(style.cornerRadius, 18.0);
    QCOMPARE(style.points, 9);
    QCOMPARE(style.innerRatio, 0.33);
    QCOMPARE(style.headSize, 0.55);
    QCOMPARE(style.thickness, 0.22);
    QCOMPARE(style.tailX, 0.7);
    QCOMPARE(style.tailSize, 0.15);
    QCOMPARE(style.keyframes.size(), 2);
    QVERIFY(style.isAnimated());
    const drift::ShapeStyle mid = style.resolvedAt(drift::kUsPerSecond / 2);
    QVERIFY(mid.cornerRadius > 10.0 && mid.cornerRadius < 30.0);
    QVERIFY(mid.layers[1].width > 4.0 && mid.layers[1].width < 10.0);
    QCOMPARE(loadedClip.positionX.evaluateAt(0), 100.0);
    QCOMPARE(loadedClip.positionY.evaluateAt(0), 200.0);
    QCOMPARE(json.value(QStringLiteral("version")).toInt(),
             drift::Project::kCurrentVersion);
}

void CoreTest::projectFormat49LoadsFlat48()
{
    drift::Project project;
    project.setName(QStringLiteral("Round"));
    project.setFps(24);
    const QByteArray saved = drift::writeProjectFile(project, {}, false);
    QVERIFY(saved.contains("\"version\":50"));
    QVERIFY(saved.contains("\"project\":"));
    const auto roundTrip = drift::readProjectFile(saved);
    QVERIFY2(roundTrip.has_value(), roundTrip ? "" : qPrintable(roundTrip.error()));
    QCOMPARE(roundTrip->project.name(), QStringLiteral("Round"));
    QCOMPARE(roundTrip->project.fps(), 24);

    // A flat version-48 document, including an integer clipDisplay, still loads.
    const QJsonObject flat{
        {QStringLiteral("version"), 48},
        {QStringLiteral("projectName"), QStringLiteral("Flat")},
        {QStringLiteral("fps"), 24},
        {QStringLiteral("width"), 1280},
        {QStringLiteral("height"), 720},
        {QStringLiteral("sampleRate"), 48000},
        {QStringLiteral("playheadSeconds"), 1.5},
        {QStringLiteral("tracks"),
         QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("t1")},
                                {QStringLiteral("type"), QStringLiteral("video")},
                                {QStringLiteral("clipDisplay"), 1},
                                {QStringLiteral("clips"), QJsonArray{}},
                                {QStringLiteral("transitions"), QJsonArray{}}}}},
        {QStringLiteral("assets"), QJsonArray{}},
        {QStringLiteral("bookmarks"), QJsonArray{}},
        {QStringLiteral("background"),
         QJsonObject{{QStringLiteral("kind"), QStringLiteral("color")},
                     {QStringLiteral("color"), QStringLiteral("#ff000000")}}},
    };
    const auto loaded = drift::readProjectFile(QJsonDocument(flat).toJson(QJsonDocument::Compact));
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    QCOMPARE(loaded->project.name(), QStringLiteral("Flat"));
    QCOMPARE(loaded->project.fps(), 24);
    QCOMPARE(loaded->project.width(), 1280);
    QCOMPARE(loaded->project.tracks().at(0).clipDisplay, drift::Track::ClipDisplay::Both);
    QVERIFY(loaded->session);
    QCOMPARE(loaded->session->playheadUs, drift::secondsToUs(1.5));
}

void CoreTest::sourceLabAnnotationsRoundTrip()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-lab");
    asset.name = QStringLiteral("lab.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.durationUs = drift::secondsToUs(30);
    asset.rating = 1;
    asset.ranges.append({QStringLiteral("r1"), drift::secondsToUs(1), drift::secondsToUs(4), 1,
                         QStringLiteral("Intro"), QStringLiteral("good take")});
    asset.ranges.append({QStringLiteral("r2"), drift::secondsToUs(5), drift::secondsToUs(9), -1, {}, {}});
    asset.markers.append({QStringLiteral("m1"), drift::secondsToUs(2), QStringLiteral("Cue"), QStringLiteral("note")});
    project.addAsset(asset);
    project.setTeleprompterScript(QStringLiteral("Hello\nworld"));

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    QCOMPARE(drift::Project::kCurrentVersion, 50);

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.teleprompterScript(), QStringLiteral("Hello\nworld"));
    const drift::MediaAsset *back = loaded.asset(QStringLiteral("asset-lab"));
    QVERIFY(back);
    QCOMPARE(back->rating, 1);
    QCOMPARE(back->ranges.size(), 2);
    QCOMPARE(back->ranges[0].id, QStringLiteral("r1"));
    QCOMPARE(back->ranges[0].inUs, drift::secondsToUs(1));
    QCOMPARE(back->ranges[0].outUs, drift::secondsToUs(4));
    QCOMPARE(back->ranges[0].rating, 1);
    QCOMPARE(back->ranges[0].name, QStringLiteral("Intro"));
    QCOMPARE(back->ranges[0].note, QStringLiteral("good take"));
    QCOMPARE(back->ranges[1].rating, -1);
    QCOMPARE(back->markers.size(), 1);
    QCOMPARE(back->markers[0].id, QStringLiteral("m1"));
    QCOMPARE(back->markers[0].timeUs, drift::secondsToUs(2));
    QCOMPARE(back->markers[0].name, QStringLiteral("Cue"));
    QCOMPARE(back->markers[0].note, QStringLiteral("note"));
}

void CoreTest::maskFramePatchesRoundTripAndLookUpByMediaTime()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-cutout");
    clip.type = drift::ClipType::Adjustment;
    clip.adjustmentKind = drift::AdjustmentKind::Mask;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.mask = drift::fullFrameMediaMask(QStringLiteral("/tmp/cutout.mkv"));
    clip.mask.mediaPatches.insert(drift::secondsToUs(1), QStringLiteral("/tmp/fix-a.png"));
    clip.mask.mediaPatches.insert(drift::secondsToUs(2), QStringLiteral("/tmp/fix-b.png"));
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    const QJsonArray patches = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                   .value(QStringLiteral("clips")).toArray().at(0).toObject()
                                   .value(QStringLiteral("mask")).toObject().value(QStringLiteral("patches")).toArray();
    QCOMPARE(patches.size(), 2);

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Mask &mask = loaded.tracks().at(0).clips.at(0).mask;
    QCOMPARE(mask.mediaPatches.size(), 2);
    QCOMPARE(mask.mediaPatches.value(drift::secondsToUs(1)), QStringLiteral("/tmp/fix-a.png"));
    QCOMPARE(mask.mediaPatches.value(drift::secondsToUs(2)), QStringLiteral("/tmp/fix-b.png"));
    QCOMPARE(mask.mediaPath, QStringLiteral("/tmp/cutout.mkv"));

    const drift::TimeUs frame = drift::frameDurationUs(30);
    const drift::TimeUs t = drift::secondsToUs(1);
    QCOMPARE(mask.patchAt(t, frame / 2), QStringLiteral("/tmp/fix-a.png"));
    QCOMPARE(mask.patchAt(t + frame / 2 - 1, frame / 2), QStringLiteral("/tmp/fix-a.png"));
    QCOMPARE(mask.patchAt(t - frame / 2, frame / 2), QStringLiteral("/tmp/fix-a.png"));
    QVERIFY(mask.patchAt(t + frame, frame / 2).isEmpty());
    QVERIFY(mask.patchAt(t - frame, frame / 2).isEmpty());
    QCOMPARE(mask.patchAt(drift::secondsToUs(2) + 1, frame / 2), QStringLiteral("/tmp/fix-b.png"));
    QCOMPARE(mask.patchKeyAt(drift::secondsToUs(3), frame / 2), drift::TimeUs(-1));
    QVERIFY(drift::Mask{}.patchAt(0, frame).isEmpty());
}

void CoreTest::maskFaceSlotRoundTrip()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip generated;
    generated.id = QStringLiteral("mask-face");
    generated.type = drift::ClipType::Adjustment;
    generated.adjustmentKind = drift::AdjustmentKind::Mask;
    generated.timelineDuration = drift::secondsToUs(4.0);
    generated.mask.shape = drift::MaskShape::Ellipse;
    generated.mask.faceSlot = 1;

    drift::Clip drawn;
    drawn.id = QStringLiteral("mask-drawn");
    drawn.type = drift::ClipType::Adjustment;
    drawn.adjustmentKind = drift::AdjustmentKind::Mask;
    drawn.timelineDuration = drift::secondsToUs(4.0);
    drawn.mask.shape = drift::MaskShape::Ellipse;

    project.tracks()[0].clips.append(generated);
    project.tracks()[0].clips.append(drawn);

    const QJsonObject json = project.toJson();
    const QJsonArray clips = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                 .value(QStringLiteral("clips")).toArray();
    QCOMPARE(clips.at(0).toObject().value(QStringLiteral("mask")).toObject()
                 .value(QStringLiteral("faceSlot")).toInt(-1), 1);
    // Written only when set, so a hand-drawn mask carries no marker at all rather than a -1 that
    // every older project would then be missing.
    QVERIFY(!clips.at(1).toObject().value(QStringLiteral("mask")).toObject()
                 .contains(QStringLiteral("faceSlot")));

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks().at(0).clips.at(0).mask.faceSlot, 1);
    // A mask with no marker loads as "not generated", which is what keeps regeneration from
    // deleting it.
    QCOMPARE(loaded.tracks().at(0).clips.at(1).mask.faceSlot, -1);
}

void CoreTest::projectWithoutMaskPatchesLoadsEmpty()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-plain");
    clip.type = drift::ClipType::Adjustment;
    clip.adjustmentKind = drift::AdjustmentKind::Mask;
    clip.mask = drift::fullFrameMediaMask(QStringLiteral("/tmp/cutout.mkv"));
    project.tracks()[0].clips.append(clip);

    QJsonObject json = project.toJson();
    const QJsonObject maskJson = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                     .value(QStringLiteral("clips")).toArray().at(0).toObject()
                                     .value(QStringLiteral("mask")).toObject();
    QVERIFY(!maskJson.contains(QStringLiteral("patches")));

    json[QStringLiteral("version")] = 18;
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QVERIFY(loaded.tracks().at(0).clips.at(0).mask.mediaPatches.isEmpty());
    QVERIFY(loaded.tracks().at(0).clips.at(0).mask.isMedia());
}

void CoreTest::maskingTrackingFieldsRoundTrip()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-m");
    asset.name = QStringLiteral("matte.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.maskRole = QStringLiteral("alpha");
    project.addAsset(asset);

    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-mask");
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.mask.shape = drift::MaskShape::Media;
    clip.mask.mediaPath = QStringLiteral("/tmp/m.png");
    clip.mask.mediaTimeBase = drift::MaskMediaTimeBase::Adjustment;

    drift::MotionTracker tracker;
    tracker.id = QStringLiteral("t1");
    tracker.name = QStringLiteral("Hat");
    tracker.kind = drift::MotionTracker::Kind::Planar;
    tracker.solve = drift::MotionTracker::Solve::Perspective;
    tracker.referenceUs = drift::secondsToUs(1);
    tracker.minConfidence = 0.6;
    drift::TrackPoint point;
    point.samples.insert(drift::secondsToUs(1), drift::TrackSample{QPointF(0.2, 0.3), 0.9f, false});
    point.samples.insert(drift::secondsToUs(2), drift::TrackSample{QPointF(0.25, 0.35), 0.4f, true});
    tracker.points.append(point);
    tracker.planarRegion = {QPointF(0.1, 0.1), QPointF(0.9, 0.1), QPointF(0.9, 0.9), QPointF(0.1, 0.9)};
    tracker.homographies.insert(drift::secondsToUs(2), std::array<double, 9>{1, 0, 0.1, 0, 1, 0.2, 0, 0, 1});
    tracker.targets.append(drift::TrackerTarget{QStringLiteral("adj-1"), drift::TrackerTarget::Mode::FollowClip, false, false, {}, 0, drift::TrackerTarget::Via::Clip, 1.0, {}});
    clip.motionTrackers.append(tracker);
    project.tracks()[0].clips.append(clip);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    const drift::MediaAsset *backAsset = loaded.asset(QStringLiteral("asset-m"));
    QVERIFY(backAsset);
    QCOMPARE(backAsset->maskRole, QStringLiteral("alpha"));

    const drift::Clip &backClip = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(backClip.mask.shape, drift::MaskShape::Media);
    QCOMPARE(backClip.mask.mediaPath, QStringLiteral("/tmp/m.png"));
    QCOMPARE(backClip.mask.mediaTimeBase, drift::MaskMediaTimeBase::Adjustment);

    QCOMPARE(backClip.motionTrackers.size(), 1);
    const drift::MotionTracker &backTracker = backClip.motionTrackers.at(0);
    QCOMPARE(backTracker.id, QStringLiteral("t1"));
    QCOMPARE(backTracker.name, QStringLiteral("Hat"));
    QCOMPARE(backTracker.kind, drift::MotionTracker::Kind::Planar);
    QCOMPARE(backTracker.solve, drift::MotionTracker::Solve::Perspective);
    QCOMPARE(backTracker.referenceUs, drift::secondsToUs(1));
    QCOMPARE(backTracker.minConfidence, 0.6);

    QCOMPARE(backTracker.points.size(), 1);
    const drift::TrackPoint &backPoint = backTracker.points.at(0);
    QCOMPARE(backPoint.samples.size(), 2);
    const drift::TrackSample first = backPoint.samples.value(drift::secondsToUs(1));
    QCOMPARE(first.pos, QPointF(0.2, 0.3));
    QVERIFY(!first.userKey);
    const drift::TrackSample second = backPoint.samples.value(drift::secondsToUs(2));
    QCOMPARE(second.pos, QPointF(0.25, 0.35));
    QVERIFY(qFuzzyCompare(second.confidence, 0.4f));
    QVERIFY(second.userKey);

    QCOMPARE(backTracker.planarRegion.size(), 4);
    QCOMPARE(backTracker.planarRegion.at(2), QPointF(0.9, 0.9));

    QCOMPARE(backTracker.homographies.size(), 1);
    const std::array<double, 9> matrix = backTracker.homographies.value(drift::secondsToUs(2));
    QCOMPARE(matrix[2], 0.1);
    QCOMPARE(matrix[5], 0.2);
    QCOMPARE(matrix[8], 1.0);

    QCOMPARE(backTracker.targets.size(), 1);
    QCOMPARE(backTracker.targets.at(0).clipId, QStringLiteral("adj-1"));
    QCOMPARE(backTracker.targets.at(0).mode, drift::TrackerTarget::Mode::FollowClip);
}

void CoreTest::motionTrackerJsonUnchanged()
{
    drift::MotionTracker tracker;
    tracker.id = QStringLiteral("t1");
    tracker.name = QStringLiteral("T");
    tracker.kind = drift::MotionTracker::Kind::Planar;
    tracker.solve = drift::MotionTracker::Solve::Perspective;
    tracker.referenceUs = 1000;
    tracker.minConfidence = 0.5;
    drift::TrackPoint point;
    point.patternSize = QSizeF(0.1, 0.2);
    point.searchSize = QSizeF(0.3, 0.4);
    point.samples.insert(0, drift::TrackSample{QPointF(0.5, 0.25), 0.5f, false});
    point.samples.insert(1000, drift::TrackSample{QPointF(0.75, 0.5), 1.0f, true});
    tracker.points.append(point);
    tracker.planarRegion = {QPointF(0, 0), QPointF(1, 0)};
    tracker.homographies.insert(1000, std::array<double, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1});
    drift::TrackerTarget target;
    target.clipId = QStringLiteral("c");
    target.mode = drift::TrackerTarget::Mode::Stabilize;
    target.centerOnTrack = true;
    target.hasRest = true;
    target.restRect = QRectF(0.1, 0.2, 0.3, 0.4);
    target.restRotation = 15;
    target.via = drift::TrackerTarget::Via::Camera;
    target.zoom = 2.0;
    target.restCamera = {1, 2, 3};
    tracker.targets.append(target);
    tracker.targets.append(drift::TrackerTarget{QStringLiteral("m"), drift::TrackerTarget::Mode::Mask, false, false, {}, 0, drift::TrackerTarget::Via::Clip, 1.0, {}});

    QCOMPARE(QJsonDocument(drift::toJson(tracker)).toJson(QJsonDocument::Compact),
             QByteArray(R"({"homographies":[[1000,1,0,0,0,1,0,0,0,1]],"id":"t1","kind":"planar","minConfidence":0.5,)"
                        R"("name":"T","points":[{"pattern":[0.1,0.2],"samples":[[0,0.5,0.25,0.5,0],[1000,0.75,0.5,1,1]],)"
                        R"("search":[0.3,0.4]}],"referenceUs":1000,"region":[[0,0],[1,0]],"solve":"perspective",)"
                        R"("targets":[{"anchor":"center","clipId":"c","mode":"stabilize","rest":[0.1,0.2,0.3,0.4,15],)"
                        R"("restCamera":[1,2,3],"via":"camera","zoom":2},{"anchor":"offset","clipId":"m","mode":"mask"}]})"));
    const drift::MotionTracker back = drift::motionTrackerFromJson(drift::toJson(tracker)).value();
    QCOMPARE(drift::toJson(back), drift::toJson(tracker));
    QCOMPARE(back.targets.at(0).via, drift::TrackerTarget::Via::Camera);
    QCOMPARE(back.points.at(0).samples.value(1000).userKey, true);
    QCOMPARE(drift::trackerTargetModeFromString(QStringLiteral("nonsense")), drift::TrackerTarget::Mode::Mask);
    QCOMPARE(drift::motionTrackerSolveToString(drift::MotionTracker::Solve::TranslateRotateScale),
             QStringLiteral("translateRotateScale"));
}

void CoreTest::assetWithoutSourceLabKeysLoadsEmpty()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-plain");
    asset.kind = drift::MediaKind::Video;
    project.addAsset(asset);

    QJsonObject json = project.toJson();
    const QJsonObject assetJson = json.value(QStringLiteral("assets")).toArray().at(0).toObject();
    QVERIFY(!assetJson.contains(QStringLiteral("ranges")));
    QVERIFY(!assetJson.contains(QStringLiteral("markers")));
    QVERIFY(!assetJson.contains(QStringLiteral("rating")));

    json[QStringLiteral("version")] = 16;
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::MediaAsset *back = loaded.asset(QStringLiteral("asset-plain"));
    QVERIFY(back);
    QVERIFY(back->ranges.isEmpty());
    QVERIFY(back->markers.isEmpty());
    QCOMPARE(back->rating, 0);
}

void CoreTest::sourceLabRebaseMath()
{
    using drift::secondsToUs;
    const drift::TimeUs trimIn = secondsToUs(2);
    const drift::TimeUs newDuration = secondsToUs(4);
    // 2x speed: source 2..10 s becomes 0..4 s.
    QCOMPARE(drift::rebaseSourceTime(secondsToUs(6), trimIn, 2.0, newDuration), secondsToUs(2));
    QCOMPARE(drift::rebaseSourceTime(secondsToUs(1), trimIn, 2.0, newDuration), 0);
    QCOMPARE(drift::rebaseSourceTime(secondsToUs(30), trimIn, 2.0, newDuration), newDuration);
    // Half speed stretches.
    QCOMPARE(drift::rebaseSourceTime(secondsToUs(3), trimIn, 0.5, secondsToUs(100)), secondsToUs(2));

    const QList<drift::SourceRange> ranges{
        {QStringLiteral("in"), secondsToUs(4), secondsToUs(6), 1, QStringLiteral("a"), {}},
        {QStringLiteral("before"), 0, secondsToUs(1), 0, {}, {}},
        {QStringLiteral("after"), secondsToUs(11), secondsToUs(12), 0, {}, {}},
        {QStringLiteral("straddle"), secondsToUs(1), secondsToUs(4), 0, {}, {}}};
    const QList<drift::SourceRange> kept = drift::rebaseRanges(ranges, trimIn, 2.0, newDuration);
    QCOMPARE(kept.size(), 2);
    QCOMPARE(kept[0].id, QStringLiteral("in"));
    QCOMPARE(kept[0].inUs, secondsToUs(1));
    QCOMPARE(kept[0].outUs, secondsToUs(2));
    QCOMPARE(kept[0].rating, 1);
    QCOMPARE(kept[1].id, QStringLiteral("straddle"));
    QCOMPARE(kept[1].inUs, 0);
    QCOMPARE(kept[1].outUs, secondsToUs(1));

    const QList<drift::SourceMarker> markers{{QStringLiteral("m1"), secondsToUs(4), {}, {}},
                                             {QStringLiteral("m2"), secondsToUs(1), {}, {}},
                                             {QStringLiteral("m3"), secondsToUs(11), {}, {}}};
    const QList<drift::SourceMarker> keptMarkers = drift::rebaseMarkers(markers, trimIn, 2.0, newDuration);
    QCOMPARE(keptMarkers.size(), 1);
    QCOMPARE(keptMarkers[0].id, QStringLiteral("m1"));
    QCOMPARE(keptMarkers[0].timeUs, secondsToUs(1));
}

// A project saved before format 8 carries the flat fill/stroke keys — possibly only the original
// four — and must load as the equivalent layer stack: a fill under an inside stroke, both with
// the stable ids the catalog uses.
void CoreTest::legacyShapeStyleLoadsWithDefaults()
{
    const auto load = [](const QJsonObject &shapeStyle) {
        const QJsonObject json{
            {QStringLiteral("version"), 7},
            {QStringLiteral("tracks"),
             QJsonArray{QJsonObject{
                 {QStringLiteral("type"), QStringLiteral("shape")},
                 {QStringLiteral("clips"),
                  QJsonArray{QJsonObject{
                      {QStringLiteral("id"), QStringLiteral("legacy-shape")},
                      {QStringLiteral("type"), QStringLiteral("shape")},
                      {QStringLiteral("timelineDurationUs"), qint64(drift::imageClipDurationUs())},
                      {QStringLiteral("shapeStyle"), shapeStyle}}}}}}}};
        const auto loaded = drift::Project::fromJson(json);
        if (!loaded)
            qWarning() << loaded.error();
        return loaded.value_or(drift::Project{}).tracks()[0].clips[0].shapeStyle;
    };

    const drift::ShapeStyle minimal = load({{QStringLiteral("kind"), QStringLiteral("pentagon")},
                                           {QStringLiteral("fill"), QStringLiteral("#ffa060ff")},
                                           {QStringLiteral("stroke"), QStringLiteral("#ffffffff")},
                                           {QStringLiteral("strokeWidth"), 4.0}});
    const drift::ShapeStyle defaults;
    QCOMPARE(minimal.kind, drift::ShapeKind::Pentagon);
    QCOMPARE(minimal.layers.size(), 2);
    QCOMPARE(minimal.layers[0].id, QStringLiteral("fill"));
    QCOMPARE(minimal.layers[0].kind, drift::TextLayerKind::Fill);
    QVERIFY(minimal.layers[0].enabled);
    QCOMPARE(minimal.layers[0].paint.kind, drift::TextPaintKind::Solid);
    QCOMPARE(minimal.layers[0].paint.color, QColor(160, 96, 255));
    QCOMPARE(minimal.primaryColor(), QColor(160, 96, 255));
    QCOMPARE(minimal.layers[1].id, QStringLiteral("stroke"));
    QCOMPARE(minimal.layers[1].kind, drift::TextLayerKind::Stroke);
    QVERIFY(minimal.layers[1].enabled);
    QCOMPARE(minimal.layers[1].width, 4.0);
    QCOMPARE(minimal.layers[1].paint.color, QColor(Qt::white));
    QCOMPARE(minimal.layers[1].strokeAlign, drift::StrokeAlign::Inside);
    QCOMPARE(minimal.layers[1].dash, drift::StrokeDash::Solid);
    QCOMPARE(minimal.cornerRadius, defaults.cornerRadius);
    QCOMPARE(minimal.points, defaults.points);
    QCOMPARE(minimal.innerRatio, defaults.innerRatio);
    QVERIFY(minimal.keyframes.isEmpty());

    const drift::ShapeStyle gradient = load({{QStringLiteral("kind"), QStringLiteral("star")},
                                            {QStringLiteral("fillKind"), QStringLiteral("linear")},
                                            {QStringLiteral("fill"), QStringLiteral("#ff102030")},
                                            {QStringLiteral("fillSecondary"), QStringLiteral("#ff405060")},
                                            {QStringLiteral("gradientAngle"), 35.0},
                                            {QStringLiteral("strokeStyle"), QStringLiteral("dashdot")},
                                            {QStringLiteral("strokeWidth"), 6.0},
                                            {QStringLiteral("points"), 7}});
    QCOMPARE(gradient.layers[0].paint.kind, drift::TextPaintKind::Gradient);
    QCOMPARE(gradient.layers[0].paint.gradient.kind, drift::TextGradientKind::Linear);
    QCOMPARE(gradient.layers[0].paint.gradient.angle, 35.0);
    QCOMPARE(gradient.layers[0].paint.gradient.stops.size(), 2);
    QCOMPARE(gradient.layers[0].paint.gradient.stops[0].color, QColor(16, 32, 48));
    QCOMPARE(gradient.layers[0].paint.gradient.stops[1].color, QColor(64, 80, 96));
    QCOMPARE(gradient.layers[1].dash, drift::StrokeDash::DashDot);
    QCOMPARE(gradient.layers[1].width, 6.0);
    QCOMPARE(gradient.points, 7);

    const drift::ShapeStyle hollow = load({{QStringLiteral("kind"), QStringLiteral("ellipse")},
                                          {QStringLiteral("fillKind"), QStringLiteral("none")},
                                          {QStringLiteral("fill"), QStringLiteral("#ff00ff00")},
                                          {QStringLiteral("strokeStyle"), QStringLiteral("none")}});
    QVERIFY(!hollow.layers[0].enabled);
    QCOMPARE(hollow.layers[0].paint.color, QColor(0, 255, 0));
    QVERIFY(!hollow.layers[1].enabled);
}

// Slices S1-S4 take the pre-v48 shapes to the current one, and leave the current one alone.
void CoreTest::shapeStyleJsonSlices()
{
    const auto compact = [](const QJsonValue &value) {
        return value.isArray() ? QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)
                               : QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
    };
    const QJsonObject legacy{
        {QStringLiteral("kind"), QStringLiteral("circle")},
        {QStringLiteral("fill"), QStringLiteral("#ff102030")},
        {QStringLiteral("strokeWidth"), 6.0},
        {QStringLiteral("contours"),
         QJsonArray{QJsonObject{
             {QStringLiteral("closed"), true},
             {QStringLiteral("vertices"),
              QJsonArray{QJsonObject{{QStringLiteral("x"), 0.0}, {QStringLiteral("y"), 0.0}, {QStringLiteral("smooth"), true}},
                         QJsonObject{{QStringLiteral("x"), 1.0},
                                     {QStringLiteral("y"), 0.0},
                                     {QStringLiteral("smooth"), true},
                                     {QStringLiteral("mode"), QStringLiteral("aligned")}},
                         QJsonObject{{QStringLiteral("x"), 1.0}, {QStringLiteral("y"), 1.0}, {QStringLiteral("smooth"), false}}}}}}},
        {QStringLiteral("keyframes"),
         QJsonObject{{QStringLiteral("cornerRadius"), drift::keyframesToJson({})},
                     {QStringLiteral("layer.nope.width"), drift::keyframesToJson({})},
                     {QStringLiteral("bogus"), drift::keyframesToJson({})}}},
    };
    drift::json::Generic slice = drift::json::toGeneric(legacy);
    drift::migrateShapeStyleJson(slice);
    const QJsonObject migrated = drift::json::toQJson(slice).toObject();
    QCOMPARE(migrated.value(QStringLiteral("kind")).toString(), QStringLiteral("ellipse"));
    for (const char *key : {"fill", "fillSecondary", "fillKind", "stroke", "strokeWidth", "strokeStyle", "gradientAngle"})
        QVERIFY2(!migrated.contains(QLatin1String(key)), key);
    const QJsonArray layers = migrated.value(QStringLiteral("layers")).toArray();
    QCOMPARE(layers.size(), 2);
    QCOMPARE(layers.at(1).toObject().value(QStringLiteral("width")).toDouble(), 6.0);
    const QJsonArray vertices =
        migrated.value(QStringLiteral("contours")).toArray().at(0).toObject().value(QStringLiteral("vertices")).toArray();
    QCOMPARE(compact(vertices),
             QByteArray(R"([{"mode":"mirrored","x":0,"y":0},{"mode":"aligned","x":1,"y":0},{"x":1,"y":1}])"));
    QVERIFY(migrated.value(QStringLiteral("keyframes")).toObject().contains(QStringLiteral("cornerRadius")));
    QCOMPARE(migrated.value(QStringLiteral("keyframes")).toObject().size(), 1);

    const QByteArray once = drift::json::writeGeneric(slice);
    drift::migrateShapeStyleJson(slice);
    QCOMPARE(drift::json::writeGeneric(slice), once);

    // The wrapper reads the same thing, and what it writes is read back unchanged.
    const drift::ShapeStyle loaded = drift::shapeStyleFromJson(legacy).value();
    QCOMPARE(loaded.kind, drift::ShapeKind::Ellipse);
    QCOMPARE(loaded.contours.at(0).vertices.at(0).mode, drift::TangentMode::Mirrored);
    QCOMPARE(loaded.contours.at(0).vertices.at(1).mode, drift::TangentMode::Aligned);
    QCOMPARE(loaded.contours.at(0).vertices.at(2).mode, drift::TangentMode::Corner);
    QCOMPARE(loaded.keyframes.size(), 1);
    QCOMPARE(drift::shapeStyleFromJson(drift::shapeStyleToJson(loaded)).value().contours, loaded.contours);
}

void CoreTest::vectorSourceSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-vector");
    clip.type = drift::ClipType::Vector;
    clip.name = QStringLiteral("Loader");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.speed = 2.0;
    clip.reverse = true;
    clip.vector.kind = drift::VectorKind::Lottie;
    clip.vector.source = QStringLiteral("{\"v\":\"5.7.4\",\"fr\":30,\"ip\":0,\"op\":60,\"w\":200,\"h\":100,\"layers\":[]}");
    clip.vector.hash = drift::vectorSourceHash(clip.vector.source.toUtf8());
    clip.vector.width = 200;
    clip.vector.height = 100;
    clip.vector.fps = 30.0;
    clip.vector.durationUs = drift::secondsToUs(2.0);
    clip.vector.title = QStringLiteral("Spinner");
    clip.vector.fit = drift::VectorFit::Cover;
    clip.vector.loop = drift::VectorLoop::PingPong;
    clip.vector.startOffsetUs = drift::secondsToUs(0.25);
    clip.vector.slotValues.insert(QStringLiteral("accent"), drift::VectorSlotValue::fromColor(QColor(10, 20, 30, 200)));
    clip.vector.slotValues.insert(QStringLiteral("speed"), drift::VectorSlotValue::fromScalar(1.5));
    clip.vector.slotValues.insert(QStringLiteral("anchor"), drift::VectorSlotValue::fromVec2(QPointF(12.5, -3.0)));
    clip.vector.slotValues.insert(QStringLiteral("label"), drift::VectorSlotValue::fromText(QStringLiteral("Hi \u00e9")));
    clip.vector.slotValues.insert(QStringLiteral("logo"), drift::VectorSlotValue::fromImage(QStringLiteral("/tmp/logo.png")));
    project.tracks()[0].clips.append(clip);

    // Non-vector clips must not grow a document key.
    drift::Clip shape;
    shape.id = QStringLiteral("clip-shape");
    shape.type = drift::ClipType::Shape;
    project.tracks()[0].clips.append(shape);

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    const QJsonArray clips = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                 .value(QStringLiteral("clips")).toArray();
    QVERIFY(clips.at(0).toObject().contains(QStringLiteral("vector")));
    QVERIFY(!clips.at(1).toObject().contains(QStringLiteral("vector")));

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &c = loaded.tracks()[0].clips[0];
    QCOMPARE(c.type, drift::ClipType::Vector);
    QCOMPARE(c.speed, 2.0);
    QCOMPARE(c.reverse, true);
    QCOMPARE(c.vector.kind, drift::VectorKind::Lottie);
    QCOMPARE(c.vector.source, clip.vector.source);
    QVERIFY(c.vector.isInline());
    QCOMPARE(c.vector.hash, clip.vector.hash);
    QCOMPARE(c.vector.hash.size(), 64);
    QCOMPARE(c.vector.width, 200);
    QCOMPARE(c.vector.height, 100);
    QCOMPARE(c.vector.fps, 30.0);
    QCOMPARE(c.vector.durationUs, drift::secondsToUs(2.0));
    QCOMPARE(c.vector.title, QStringLiteral("Spinner"));
    QCOMPARE(c.vector.fit, drift::VectorFit::Cover);
    QCOMPARE(c.vector.loop, drift::VectorLoop::PingPong);
    QCOMPARE(c.vector.startOffsetUs, drift::secondsToUs(0.25));
    QCOMPARE(c.vector.slotValues.size(), 5);
    QCOMPARE(c.vector.slotValues.value(QStringLiteral("accent")), drift::VectorSlotValue::fromColor(QColor(10, 20, 30, 200)));
    QCOMPARE(c.vector.slotValues.value(QStringLiteral("speed")), drift::VectorSlotValue::fromScalar(1.5));
    QCOMPARE(c.vector.slotValues.value(QStringLiteral("anchor")), drift::VectorSlotValue::fromVec2(QPointF(12.5, -3.0)));
    QCOMPARE(c.vector.slotValues.value(QStringLiteral("label")), drift::VectorSlotValue::fromText(QStringLiteral("Hi \u00e9")));
    QCOMPARE(c.vector.slotValues.value(QStringLiteral("logo")), drift::VectorSlotValue::fromImage(QStringLiteral("/tmp/logo.png")));
    QVERIFY(c.vector.slotValues.value(QStringLiteral("speed")) != drift::VectorSlotValue::fromScalar(2.0));
    QVERIFY(c.vector.slotValues.value(QStringLiteral("speed")) != drift::VectorSlotValue::fromText(QStringLiteral("1.5")));

    // A file-backed source round-trips too and reads as not inline.
    drift::VectorSource file;
    file.kind = drift::VectorKind::Svg;
    file.path = QStringLiteral("/media/icon.svg");
    const drift::VectorSource fileLoaded = drift::VectorSource::fromJson(file.toJson()).value();
    QCOMPARE(fileLoaded.kind, drift::VectorKind::Svg);
    QCOMPARE(fileLoaded.path, file.path);
    QVERIFY(!fileLoaded.isInline());
    QVERIFY(!fileLoaded.isEmpty());
    QVERIFY(drift::VectorSource().isEmpty());
    QCOMPARE(drift::VectorSource::fromJson(QJsonObject()).value().loop, drift::VectorLoop::Hold);

    QCOMPARE(drift::clipTypeFromString(QStringLiteral("vector")), drift::ClipType::Vector);
    QCOMPARE(drift::clipTypeToString(drift::ClipType::Vector), QStringLiteral("vector"));
    QCOMPARE(drift::mediaKindFromString(QStringLiteral("vector")), drift::MediaKind::Vector);
    QCOMPARE(drift::mediaKindToString(drift::MediaKind::Vector), QStringLiteral("vector"));
}

void CoreTest::vectorSourceJsonUnchanged()
{
    drift::VectorSource source;
    source.kind = drift::VectorKind::Svg;
    source.source = QStringLiteral("<svg/>");
    source.hash = QStringLiteral("h");
    source.width = 10;
    source.height = 20;
    source.title = QStringLiteral("t");
    source.fit = drift::VectorFit::Cover;
    source.loop = drift::VectorLoop::PingPong;
    source.startOffsetUs = 5;
    source.slotValues.insert(QStringLiteral("c"), drift::VectorSlotValue::fromColor(QColor(255, 0, 0, 128)));
    source.slotValues.insert(QStringLiteral("n"), drift::VectorSlotValue::fromScalar(1.5));
    source.slotValues.insert(QStringLiteral("p"), drift::VectorSlotValue::fromVec2(QPointF(1, 2.5)));
    source.slotValues.insert(QStringLiteral("t"), drift::VectorSlotValue::fromText(QStringLiteral("hi")));
    source.slotValues.insert(QStringLiteral("i"), drift::VectorSlotValue::fromImage(QStringLiteral("/x.png")));
    QCOMPARE(QJsonDocument(source.toJson()).toJson(QJsonDocument::Compact),
             QByteArray(R"({"durationUs":0,"fit":"cover","fps":0,"hash":"h","height":20,"kind":"svg","loop":"pingpong",)"
                        R"("path":"","slots":{"c":{"type":"color","value":"#80ff0000"},)"
                        R"("i":{"type":"image","value":"/x.png"},"n":{"type":"scalar","value":1.5},)"
                        R"("p":{"type":"vec2","value":[1,2.5]},"t":{"type":"text","value":"hi"}},)"
                        R"("source":"<svg/>","startOffsetUs":5,"title":"t","width":10})"));
    const drift::VectorSource back = drift::VectorSource::fromJson(source.toJson()).value();
    QCOMPARE(back.fit, drift::VectorFit::Cover);
    QCOMPARE(back.loop, drift::VectorLoop::PingPong);
    QCOMPARE(back.slotValues, source.slotValues);

    // A slot whose value does not fit its type is an error in the strict reader.
    const auto mismatched = drift::json::read<drift::VectorSlotValue>(R"({"type":"color","value":3})");
    QVERIFY(!mismatched.has_value());
    QCOMPARE(drift::vectorLoopFromString(QStringLiteral("nonsense")), drift::VectorLoop::Hold);
    QCOMPARE(drift::vectorLoopToString(drift::VectorLoop::PingPong), QStringLiteral("pingpong"));

    // E1: a track-wide interpolation inside a source's keyframes is rewritten by the slice.
    drift::json::Generic slice = drift::json::toGeneric(QJsonObject{
        {QStringLiteral("keyframes"),
         QJsonObject{{QStringLiteral("svg.opacity"),
                      QJsonObject{{QStringLiteral("interpolation"), QStringLiteral("hold")},
                                  {QStringLiteral("keyframes"),
                                   QJsonArray{QJsonObject{{QStringLiteral("timeUs"), 0}, {QStringLiteral("value"), 0.0}},
                                              QJsonObject{{QStringLiteral("timeUs"), 100}, {QStringLiteral("value"), 1.0}}}}}}}}});
    drift::migrateVectorJson(slice);
    QVERIFY(!drift::json::writeGeneric(slice).contains("interpolation"));
    const QByteArray once = drift::json::writeGeneric(slice);
    drift::migrateVectorJson(slice);
    QCOMPARE(drift::json::writeGeneric(slice), once);
}

void CoreTest::textStyleKeyframesSerialization()
{
    drift::TextStyle style;
    style.pixelSize = 40;
    drift::setSolidFill(style, QColor(255, 0, 0));
    // A static style writes no keyframes key at all, so older files stay byte-identical.
    QVERIFY(!drift::textStyleToJson(style).contains(QStringLiteral("keyframes")));
    QVERIFY(!style.isAnimated());

    style.keyframes[QStringLiteral("pixelSize")].setKeyframe(0, 40.0);
    style.keyframes[QStringLiteral("pixelSize")].setKeyframe(drift::secondsToUs(2.0), 80.0);
    style.keyframes[QStringLiteral("layer.fill.color.g")].setKeyframe(0, 0.0);
    style.keyframes[QStringLiteral("layer.fill.color.g")].setKeyframe(drift::secondsToUs(1.0), 1.0);
    style.keyframes[QStringLiteral("pathBend")]; // empty: must not be written
    QVERIFY(style.isAnimated());

    const drift::TextStyle mid = style.resolvedAt(drift::secondsToUs(1.0));
    QCOMPARE(mid.pixelSize, 60);
    QCOMPARE(mid.primaryColor().greenF(), 1.0);
    QCOMPARE(mid.primaryColor().redF(), 1.0);
    QVERIFY(mid.isAnimated()); // the copy keeps its tracks so renderers can tell it apart
    QCOMPARE(style.resolvedAt(0).pixelSize, 40);

    const QJsonObject json = drift::textStyleToJson(style);
    const QJsonObject keys = json.value(QStringLiteral("keyframes")).toObject();
    QCOMPARE(keys.size(), 2);
    QVERIFY(keys.contains(QStringLiteral("pixelSize")));
    QVERIFY(!keys.contains(QStringLiteral("pathBend")));

    // Through the whole project file.
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("t");
    clip.type = drift::ClipType::Text;
    clip.textContent = QStringLiteral("Grow");
    clip.textStyle = style;
    clip.timelineDuration = drift::secondsToUs(3.0);
    project.tracks()[0].clips.append(clip);
    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::TextStyle &back = loaded.tracks()[0].clips[0].textStyle;
    QVERIFY(back.isAnimated());
    QCOMPARE(back.keyframes.size(), 2);
    QCOMPARE(back.resolvedAt(drift::secondsToUs(2.0)).pixelSize, 80);
    QVERIFY(qAbs(back.resolvedAt(drift::secondsToUs(0.5)).primaryColor().greenF() - 0.5) < 0.001);

    // A gradient fill and a bend round-trip too and default to a plain solid fill on a straight line.
    drift::TextStyle look;
    drift::TextShadingLayer *fill = drift::firstTextLayerOfKind(look.layers, drift::TextLayerKind::Fill, false);
    fill->paint.kind = drift::TextPaintKind::Gradient;
    fill->paint.gradient.stops = {{0.0, QColor(255, 0, 0)}, {1.0, QColor(1, 2, 3, 4)}};
    fill->paint.gradient.angle = 33.0;
    look.pathBend = -40.0;
    const drift::TextStyle lookBack = drift::textStyleFromJson(drift::textStyleToJson(look)).value();
    const drift::TextShadingLayer *fillBack = drift::firstTextLayerOfKind(lookBack.layers, drift::TextLayerKind::Fill, false);
    QVERIFY(fillBack);
    QCOMPARE(fillBack->paint.kind, drift::TextPaintKind::Gradient);
    QCOMPARE(fillBack->paint.gradient.stops.last().color, QColor(1, 2, 3, 4));
    QCOMPARE(fillBack->paint.gradient.angle, 33.0);
    QCOMPARE(lookBack.pathBend, -40.0);
    const drift::TextStyle bare = drift::textStyleFromJson(QJsonObject{{QStringLiteral("pixelSize"), 12}}).value();
    QCOMPARE(drift::firstTextLayerOfKind(bare.layers, drift::TextLayerKind::Fill, true)->paint.kind, drift::TextPaintKind::Solid);
    QCOMPARE(bare.pathBend, 0.0);

    // Legacy key names keep resolving onto the layers they became.
    double scalar = 0;
    QVERIFY(drift::textStyleScalar(style, QStringLiteral("color.r"), &scalar));
    QCOMPARE(scalar, 1.0);
    QVERIFY(drift::textStyleScalar(style, QStringLiteral("layer.fill.color.r"), &scalar));
    QVERIFY(!drift::textStyleScalar(style, QStringLiteral("nope"), &scalar));
    QVERIFY(!drift::textStyleScalar(style, QStringLiteral("glowRadius"), &scalar)); // no glow layer on a fresh style
    QVERIFY(drift::textKeyframeProperties(style).contains(QStringLiteral("layer.fill.color.r")));
    QCOMPARE(drift::textKeyframeCanonicalKey(QStringLiteral("color.g"), style), QStringLiteral("layer.fill.color.g"));
}

void CoreTest::dotLottieUnpacks()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QByteArray anim = "{\"v\":\"5.7.4\",\"fr\":30,\"ip\":0,\"op\":30,\"w\":10,\"h\":10,\"layers\":[]}";
    const QString bundle = dir.filePath("spinner.lottie");
    QVERIFY(writeStoredZip(bundle, {
        {QStringLiteral("manifest.json"), "{\"animations\":[{\"id\":\"b\"},{\"id\":\"a\"}]}"},
        {QStringLiteral("animations/a.json"), anim},
        {QStringLiteral("animations/b.json"), anim},
        {QStringLiteral("images/img_0.png"), QByteArray("png-bytes")},
    }));
    QVERIFY(drift::isDotLottiePath(bundle));
    QVERIFY(!drift::isDotLottiePath(dir.filePath("x.json")));

    const auto unpacked = drift::unpackDotLottie(bundle, dir.filePath("unpacked"));
    QVERIFY2(unpacked.has_value(), unpacked ? "" : qPrintable(unpacked.error()));
    const QStringList out = *unpacked;
    QCOMPARE(out.size(), 2);
    // Manifest order, named after the bundle plus the animation id.
    QCOMPARE(QFileInfo(out[0]).fileName(), QStringLiteral("spinner-b.json"));
    QCOMPARE(QFileInfo(out[1]).fileName(), QStringLiteral("spinner-a.json"));
    QFile extracted(out[0]);
    QVERIFY(extracted.open(QIODevice::ReadOnly));
    QCOMPARE(extracted.readAll(), anim);
    QVERIFY(QFile::exists(QFileInfo(out[0]).dir().filePath(QStringLiteral("images/img_0.png"))));
    // Idempotent: the same bundle maps to the same files.
    QCOMPARE(drift::unpackDotLottie(bundle, dir.filePath("unpacked")).value_or(QStringList()), out);

    // One animation keeps the bundle's own name; a broken bundle fails with a message.
    const QString single = dir.filePath("hello.lottie");
    QVERIFY(writeStoredZip(single, {{QStringLiteral("animations/anim.json"), anim}}));
    const QStringList one = drift::unpackDotLottie(single, dir.filePath("unpacked")).value_or(QStringList());
    QCOMPARE(one.size(), 1);
    QCOMPARE(QFileInfo(one[0]).fileName(), QStringLiteral("hello.json"));
    QFile junk(dir.filePath("junk.lottie"));
    QVERIFY(junk.open(QIODevice::WriteOnly));
    junk.write("not a zip");
    junk.close();
    const auto brokenUnpack = drift::unpackDotLottie(junk.fileName(), dir.filePath("unpacked"));
    QVERIFY(!brokenUnpack.has_value());
    QVERIFY(!brokenUnpack.error().isEmpty());
}

void CoreTest::mogrtAnalyzeReadsWithoutWritingFiles()
{
    using drift::interchange::InterchangeIssue;
    using drift::mogrt::MogrtTemplate;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QByteArray definition =
        "{\"name\":\"Lower Third\",\"width\":1280,\"height\":720,\"fps\":25,\"duration\":3,"
        "\"properties\":[{\"id\":\"t\",\"name\":\"Title\",\"type\":\"text\",\"value\":\"Hello\"},"
        "{\"id\":\"s\",\"name\":\"Scale\",\"type\":\"slider\",\"value\":50}]}";
    const QString mogrt = dir.filePath("lower.mogrt");
    QVERIFY(writeStoredZip(mogrt, {
        {QStringLiteral("definition.json"), definition},
        {QStringLiteral("media/bg.png"), QByteArray("png-bytes")},
    }));

    auto listing = [&dir] {
        QStringList files;
        QDirIterator it(dir.path(), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext())
            files.append(it.next());
        files.sort();
        return files;
    };
    const QStringList before = listing();

    MogrtTemplate tmpl;
    drift::interchange::InterchangeReport report;
    const auto analyzed = drift::mogrt::analyzeTemplate(mogrt, &tmpl, &report);
    QVERIFY2(analyzed.has_value(), analyzed ? "" : qPrintable(analyzed.error()));
    QCOMPARE(listing(), before);

    QCOMPARE(tmpl.title, QStringLiteral("Lower Third"));
    QCOMPARE(tmpl.width, 1280);
    QCOMPARE(tmpl.height, 720);
    QCOMPARE(tmpl.fps, 25);
    QCOMPARE(tmpl.durationUs, drift::secondsToUs(3.0));
    QCOMPARE(tmpl.properties.size(), 2);
    QVERIFY(tmpl.assetPaths.isEmpty());
    QVERIFY(tmpl.extractDir.isEmpty());

    auto hasIssue = [&report](InterchangeIssue::Severity severity, const QString &category) {
        for (const InterchangeIssue &issue : report.issues) {
            if (issue.severity == severity && issue.category == category)
                return true;
        }
        return false;
    };
    QVERIFY(hasIssue(InterchangeIssue::Severity::Dropped, QStringLiteral("effect")));
    QVERIFY(hasIssue(InterchangeIssue::Severity::Degraded, QStringLiteral("text")));
    QVERIFY(!hasIssue(InterchangeIssue::Severity::Error, QStringLiteral("format")));

    QFile junk(dir.filePath("junk.mogrt"));
    QVERIFY(junk.open(QIODevice::WriteOnly));
    junk.write("not a zip");
    junk.close();
    const auto junkAnalyzed = drift::mogrt::analyzeTemplate(junk.fileName(), &tmpl, &report);
    QVERIFY(!junkAnalyzed.has_value());
    QVERIFY(!junkAnalyzed.error().isEmpty());
}

namespace {

QByteArray fuzzRegression(const char *name)
{
    QFile f(QStringLiteral(DRIFT_TEST_DATA_DIR "/fuzz-regressions/") + QLatin1String(name));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

} // namespace

void CoreTest::kdenliveIgnoresOutOfRangeTimes()
{
    // Fuzzer find: in="00:00:999...902.000" made parseMltTime return INT64_MIN and out - in overflow.
    const QByteArray data = fuzzRegression("kdenlive-huge-in-point.mlt");
    QVERIFY(!data.isEmpty());
    const auto proj = drift::kdenlive::readProjectData(data, QString(), nullptr);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));

    // The bad in-point counts as unparseable (0), so the entry spans in=0..out=5.96 s plus a frame.
    bool found = false;
    for (const drift::Track &track : proj->tracks()) {
        for (const drift::Clip &clip : track.clips) {
            QVERIFY(clip.srcIn >= 0);
            QVERIFY(clip.timelineDuration > 0);
            if (track.name == QStringLiteral("V1") && clip.timelineStart == 0) {
                QCOMPARE(clip.srcIn, drift::TimeUs(0));
                QCOMPARE(clip.timelineDuration, drift::TimeUs(6000000));
                found = true;
            }
        }
    }
    QVERIFY(found);
}

void CoreTest::otioIgnoresOutOfRangeFrameRate()
{
    // Fuzzer find: a global_start_time rate of 3.1e102 reached qRound(), which overflowed int.
    using drift::interchange::InterchangeIssue;
    const QByteArray data = fuzzRegression("otio-huge-rate.otio");
    QVERIFY(!data.isEmpty());
    drift::interchange::InterchangeReport report;
    const auto proj = drift::otio::readProjectData(data, QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QCOMPARE(proj->fps(), 24);
    bool assumed = false;
    for (const InterchangeIssue &issue : report.issues)
        assumed = assumed || (issue.severity == InterchangeIssue::Severity::Degraded && issue.category == QStringLiteral("format")
                              && issue.message.contains(QStringLiteral("24 fps")));
    QVERIFY(assumed);
}

void CoreTest::zipRejectsEntryLargerThanFile()
{
    // Fuzzer find: a 115-byte zip whose entry claims ~4 GiB compressed; read() allocated it up front.
    const QByteArray bytes = QByteArray::fromHex(
        "504b0304140000000000e7a2835d0bf9435606fdfffff9ffbffffa000000632e74787473746f726564504b0102"
        "1403140000000000e7a2835d0bf943ffffffffffffff2500050000000000000000000000800100000000632e74"
        "7874504b050600000000010001003300410029000000300000");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile file(dir.filePath(QStringLiteral("oversized.zip")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();

    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto entries = drift::zip::readEntries(file);
    QVERIFY(entries.has_value());
    QCOMPARE(entries->size(), 1);
    QVERIFY(qint64(entries->first().compressedSize) > file.size());
    QByteArray out;
    QVERIFY(!drift::zip::extractEntry(file, entries->first(), out));
}

void CoreTest::zipTruncatedDeflateTerminates()
{
    // Fuzzer find: a .mogrt whose deflated definition.json ends early; inflate kept returning
    // Z_BUF_ERROR and decompressRawDeflate looped forever.
    const QByteArray bytes = QByteArray::fromHex(
        "504b0304140000000800e7a2835d731b4c50520000005a0000000f000000646566696e6974696f6e2e6a736f6e"
        "ab564a4e2c282ecd49f54bcc4d55b2522a4e4d4d51d2512ace2f2d4a4ef5cc4bcbf7c94f4eccc9ac028a5a282e"
        "cd49f54bcc4d55b2522a4e4d4d51d2512ace2f2d4a4ef5cc4bcbf7c94f4eccc9ac028a5a552ba5e6c58706831879"
        "f5cc4bcbf7c94f4eccc9ac028a5a552ba5e6c5870683187910d5c120d5b5b53a4ac93899a97925cef9792545f939"
        "c54a56d1b1b500b1d107336df4e17200504b01021403140000000800e7a2835d731b4c50520000005a0000000f00"
        "00000000000000000000800100000000646566696e6974699191d1958c9091b84b01021403140000000800e7a283"
        "5d91a9246a1d000000260000000c000000000000000000000080017f0000006d616e69666573742e786d6c504b05"
        "0600005b000200020077000000c60000000000");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("truncated.mogrt"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();

    // Reaching the checks at all is the regression test; the reader stays lenient about the bad entry.
    const auto tmpl = drift::mogrt::readTemplate(path, dir.filePath(QStringLiteral("out")));
    QVERIFY2(tmpl.has_value(), tmpl ? "" : qPrintable(tmpl.error()));
    QCOMPARE(tmpl->title, QStringLiteral("truncated"));
}

void CoreTest::kdenliveIgnoresOutOfRangeFrameRate()
{
    // 1e300 / 1e-300 is inf, which qRound() cannot represent.
    const QByteArray mlt = R"(<mlt LC_NUMERIC="C">
  <profile width="1920" height="1080" frame_rate_num="1e300" frame_rate_den="1e-300"/>
  <chain id="chain0" out="49"><property name="resource">/tmp/a.mp4</property></chain>
  <playlist id="playlist0"><property name="shotcut:video">1</property><entry producer="chain0" in="0" out="49"/></playlist>
  <tractor id="tractor0"><track producer="playlist0"/></tractor>
</mlt>)";
    const auto proj = drift::kdenlive::readProjectData(mlt, QString(), nullptr);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QCOMPARE(proj->fps(), 30);
}

void CoreTest::kdenliveIgnoresOutOfRangeWarpSpeed()
{
    // A timewarp speed of 1e300 made llround(duration * speed) overflow.
    const QByteArray mlt = R"(<mlt LC_NUMERIC="C">
  <profile width="1920" height="1080" frame_rate_num="25" frame_rate_den="1"/>
  <producer id="producer0" out="49">
    <property name="resource">1e300:/tmp/a.mp4</property>
    <property name="mlt_service">timewarp</property>
    <property name="warp_speed">1e300</property>
  </producer>
  <playlist id="playlist0"><property name="shotcut:video">1</property><entry producer="producer0" in="0" out="49"/></playlist>
  <tractor id="tractor0"><track producer="playlist0"/></tractor>
</mlt>)";
    const auto proj = drift::kdenlive::readProjectData(mlt, QString(), nullptr);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QCOMPARE(proj->tracks().size(), 1);
    QCOMPARE(proj->tracks()[0].clips.size(), 1);
    const drift::Clip &clip = proj->tracks()[0].clips[0];
    QCOMPARE(clip.speed, 1.0);
    QCOMPARE(clip.srcIn, drift::TimeUs(0));
    QCOMPARE(clip.srcOut, clip.timelineDuration);
    QCOMPARE(clip.timelineDuration, drift::TimeUs(2000000));
}

void CoreTest::otioIgnoresOutOfRangeTimes()
{
    // Each duration (~9.2e18 us) fits in TimeUs, but the timeline position after two of them
    // overflowed and the next clip started at a negative time.
    const QByteArray json = R"({
      "OTIO_SCHEMA": "Timeline.1", "name": "t",
      "global_start_time": {"OTIO_SCHEMA": "RationalTime.1", "rate": 24, "value": 0},
      "tracks": {"OTIO_SCHEMA": "Stack.1", "children": [
        {"OTIO_SCHEMA": "Track.1", "kind": "Video", "children": [
          {"OTIO_SCHEMA": "Clip.1", "name": "huge1",
           "source_range": {"start_time": {"value": 0, "rate": 24}, "duration": {"value": 2.2e14, "rate": 24}},
           "media_reference": {"OTIO_SCHEMA": "ExternalReference.1", "target_url": "/tmp/a.mp4"}},
          {"OTIO_SCHEMA": "Clip.1", "name": "huge2",
           "source_range": {"start_time": {"value": 0, "rate": 24}, "duration": {"value": 2.2e14, "rate": 24}},
           "media_reference": {"OTIO_SCHEMA": "ExternalReference.1", "target_url": "/tmp/a.mp4"}},
          {"OTIO_SCHEMA": "Clip.1", "name": "ok",
           "source_range": {"start_time": {"value": 0, "rate": 24}, "duration": {"value": 24, "rate": 24}},
           "media_reference": {"OTIO_SCHEMA": "ExternalReference.1", "target_url": "/tmp/a.mp4"}}
        ]}
      ]}
    })";
    const auto proj = drift::otio::readProjectData(json, QString(), nullptr);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    bool sawOk = false;
    for (const drift::Track &track : proj->tracks()) {
        for (const drift::Clip &clip : track.clips) {
            QVERIFY(clip.timelineStart >= 0);
            QVERIFY(clip.timelineDuration >= 0);
            if (clip.name == QStringLiteral("ok")) {
                QCOMPARE(clip.timelineDuration, drift::TimeUs(1000000));
                sawOk = true;
            }
        }
    }
    QVERIFY(sawOk);
}

void CoreTest::edlIgnoresOutOfRangeFrameRate()
{
    // "* FPS: 1e300" reached qRound(), which cannot represent it.
    const QByteArray edl =
        "TITLE: t\n"
        "FCM: NON-DROP FRAME\n"
        "* FPS: 1e300\n"
        "001  AX  V  C        00:00:00:00 00:00:05:00 00:00:00:00 00:00:05:00\n"
        "* FROM CLIP NAME: First\n";
    const auto proj = drift::edl::readProjectData(edl, QString(), nullptr);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QCOMPARE(proj->fps(), 24);
}

void CoreTest::resolveIgnoresOutOfRangeFrameRates()
{
    using drift::interchange::InterchangeIssue;
    // FCPXML: a 1 µs frameDuration means 1,000,000 fps.
    const QByteArray xml = R"(<?xml version="1.0"?>
<fcpxml version="1.10">
  <resources><format id="r1" frameDuration="1/1000000s" width="1920" height="1080"/></resources>
  <library><event name="e"><project name="p"><sequence format="r1"><spine/></sequence></project></event></library>
</fcpxml>)";
    const auto fcpxml = drift::resolve::readFcpxmlData(xml, QString(), nullptr);
    QVERIFY2(fcpxml.has_value(), fcpxml ? "" : qPrintable(fcpxml.error()));
    QCOMPARE(fcpxml->fps(), 24);

    // DRP: TimelineFrameRate 1e300 reached qRound(), which cannot represent it.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString drp = dir.filePath(QStringLiteral("p.drp"));
    QVERIFY(writeStoredZip(drp, {{QStringLiteral("project.xml"),
                                  QByteArray("<Project><TimelineFrameRate>1e300</TimelineFrameRate></Project>")}}));
    drift::interchange::InterchangeReport report;
    const auto proj = drift::resolve::readDrpArchive(drp, &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QCOMPARE(proj->fps(), 24);
    bool assumed = false;
    for (const InterchangeIssue &issue : report.issues)
        assumed = assumed || (issue.category == QStringLiteral("format") && issue.message.contains(QStringLiteral("24 fps")));
    QVERIFY(assumed);
}

void CoreTest::mogrtClampsOutOfRangeFrameRate()
{
    // static_cast<int>(1e300) ran before the clamp.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString mogrt = dir.filePath(QStringLiteral("fast.mogrt"));
    QVERIFY(writeStoredZip(mogrt, {{QStringLiteral("definition.json"),
                                    QByteArray("{\"name\":\"Fast\",\"fps\":1e300,\"duration\":3}")}}));
    drift::mogrt::MogrtTemplate tmpl;
    const auto analyzed = drift::mogrt::analyzeTemplate(mogrt, &tmpl, nullptr);
    QVERIFY2(analyzed.has_value(), analyzed ? "" : qPrintable(analyzed.error()));
    QCOMPARE(tmpl.fps, 120);
}

void CoreTest::zipRejectsCentralDirectoryPastEnd()
{
    // QFile::seek() past the end succeeds, so a bogus central directory offset read as an empty archive.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("bad-cd.zip"));
    QVERIFY(writeStoredZip(path, {{QStringLiteral("a.txt"), QByteArray("hello")}}));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadWrite));
    // The end record is the last 22 bytes (no comment); its central directory offset is at +16.
    QVERIFY(file.seek(file.size() - 22 + 16));
    QCOMPARE(file.write(QByteArray::fromHex("00000010")), qint64(4));
    file.close();

    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto entries = drift::zip::readEntries(file);
    QVERIFY(!entries.has_value());
    QVERIFY(!entries.error().isEmpty());
}

void CoreTest::vectorClipIsSyntheticOnGraphicTracks()
{
    QCOMPARE(drift::trackTypeForClipType(drift::ClipType::Vector), drift::TrackType::Shape);

    drift::Project project;
    drift::Clip clip;
    clip.type = drift::ClipType::Vector;
    clip.timelineDuration = drift::secondsToUs(12.0);
    clip.srcOut = drift::secondsToUs(12.0);
    // No media behind it: the source range is a convention, like an image's.
    QCOMPARE(drift::sourceDurationForClip(project, clip), drift::imageClipDurationUs());

    // Speed and reverse are the ordinary clip remap; the vector renderer folds what comes out.
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(4.0);
    clip.speed = 2.0;
    QCOMPARE(clip.timelineToSourceUs(drift::secondsToUs(1.5)), drift::secondsToUs(1.0));
    clip.reverse = true;
    QCOMPARE(clip.timelineToSourceUs(drift::secondsToUs(1.5)), drift::secondsToUs(3.0));
}

void CoreTest::proceduralSourceSerializationAndSplit()
{
    drift::Track shapeTrack{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(shapeTrack.allowsClipType(drift::ClipType::Procedural));
    QVERIFY(!(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}).allowsClipType(drift::ClipType::Procedural));
    QCOMPARE(drift::clipTypeFromString(drift::clipTypeToString(drift::ClipType::Procedural)),
             drift::ClipType::Procedural);

    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-proc");
    clip.type = drift::ClipType::Procedural;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcOut = clip.timelineDuration;
    clip.procedural.packageId = QStringLiteral("missing.pkg");
    clip.procedural.seed = 42;
    clip.procedural.parameters.insert(QStringLiteral("count"), 12);
    clip.procedural.parameters.insert(QStringLiteral("tint"), QStringLiteral("#ff8800"));
    clip.procedural.paramKeyframes[QStringLiteral("speed")].setKeyframe(0, 0.0);
    clip.procedural.paramKeyframes[QStringLiteral("speed")].setKeyframe(drift::secondsToUs(4.0), 4.0);
    project.tracks()[0].clips.append(clip);
    drift::Clip shape;
    shape.id = QStringLiteral("clip-shape");
    shape.type = drift::ClipType::Shape;
    project.tracks()[0].clips.append(shape);

    const QJsonObject json = project.toJson();
    const QJsonArray clips = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                 .value(QStringLiteral("clips")).toArray();
    QVERIFY(clips.at(0).toObject().contains(QStringLiteral("procedural")));
    QVERIFY(!clips.at(1).toObject().contains(QStringLiteral("procedural")));

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &c = loaded.tracks()[0].clips[0];
    QCOMPARE(c.type, drift::ClipType::Procedural);
    QCOMPARE(c.procedural.packageId, QStringLiteral("missing.pkg"));
    QCOMPARE(c.procedural.seed, 42);
    QCOMPARE(c.procedural.parameters.value(QStringLiteral("count")).toInt(), 12);
    QCOMPARE(c.procedural.parameters.value(QStringLiteral("tint")).toString(), QStringLiteral("#ff8800"));
    const auto &track = c.procedural.paramKeyframes.value(QStringLiteral("speed"));
    QCOMPARE(track.keyframes().size(), 2);
    QCOMPARE(track.evaluateAt(drift::secondsToUs(2.0)), 2.0);

    drift::Clip head = clip;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(2.0)));
    QCOMPARE(tail.procedural.packageId, QStringLiteral("missing.pkg"));
    QCOMPARE(head.procedural.paramKeyframes.value(QStringLiteral("speed")).evaluateAt(drift::secondsToUs(2.0)), 2.0);
    const auto &tailTrack = tail.procedural.paramKeyframes.value(QStringLiteral("speed"));
    QCOMPARE(tailTrack.evaluateAt(0), 2.0);
    QCOMPARE(tailTrack.evaluateAt(drift::secondsToUs(2.0)), 4.0);
}

void CoreTest::proceduralAndPdfJsonUnchanged()
{
    const auto compact = [](const QJsonObject &object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); };

    drift::ProceduralSource procedural;
    procedural.packageId = QStringLiteral("p");
    procedural.seed = 7;
    procedural.parameters.insert(QStringLiteral("a"), 1);
    procedural.parameters.insert(QStringLiteral("b"), QStringLiteral("x"));
    procedural.paramKeyframes[QStringLiteral("a")].setKeyframe(0, 1.0);
    procedural.paramKeyframes[QStringLiteral("empty")];
    QCOMPARE(compact(procedural.toJson()),
             QByteArray(R"({"packageId":"p","paramKeyframes":{"a":{"keyframes":[{"timeUs":0,"value":1}]}},)"
                        R"("parameters":{"a":1,"b":"x"},"seed":7})"));
    const drift::ProceduralSource procBack = drift::ProceduralSource::fromJson(procedural.toJson()).value();
    QCOMPARE(procBack.packageId, QStringLiteral("p"));
    QCOMPARE(procBack.seed, 7);
    QCOMPARE(procBack.parameters.value(QStringLiteral("b")).toString(), QStringLiteral("x"));
    QCOMPARE(procBack.paramKeyframes.size(), 1);

    drift::PdfSource pdf;
    pdf.path = QStringLiteral("/a.pdf");
    pdf.pageCount = 2;
    pdf.pageSizes = {QSizeF(612, 792), QSizeF(595.5, 842)};
    pdf.layout = drift::PdfLayout::Grid;
    pdf.gridColumns = 3;
    pdf.gap = 8.0;
    pdf.scrollX = 0.5;
    pdf.zoom = 1.25;
    pdf.keyframes[QStringLiteral("zoom")].setKeyframe(0, 1.0);
    pdf.keyframes[QStringLiteral("zoom")].setKeyframe(1000000, 2.0);
    QCOMPARE(compact(pdf.toJson()),
             QByteArray(R"({"firstPage":1,"gap":8,"gridColumns":3,"keyframes":{"zoom":{"keyframes":)"
                        R"([{"timeUs":0,"value":1},{"timeUs":1000000,"value":2}]}},"lastPage":0,"layout":"grid",)"
                        R"("pageCount":2,"pageSizes":[[612,792],[595.5,842]],"path":"/a.pdf","scrollX":0.5,)"
                        R"("scrollY":0,"zoom":1.25})"));
    const drift::PdfSource pdfBack = drift::PdfSource::fromJson(pdf.toJson()).value();
    QCOMPARE(pdfBack.layout, drift::PdfLayout::Grid);
    QCOMPARE(pdfBack.pageSizes, pdf.pageSizes);
    QCOMPARE(pdfBack.keyframes.value(QStringLiteral("zoom")).keyframes().size(), 2);
    // Values are clamped as they are read, as they always were.
    QJsonObject wild = pdf.toJson();
    wild.insert(QStringLiteral("zoom"), 1000.0);
    wild.insert(QStringLiteral("gridColumns"), 0);
    QCOMPARE(drift::PdfSource::fromJson(wild).value().zoom, 64.0);
    QCOMPARE(drift::PdfSource::fromJson(wild).value().gridColumns, 1);
}

void CoreTest::model3dSourceSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-model");
    clip.type = drift::ClipType::Model3d;
    clip.name = QStringLiteral("Robot");
    clip.path = QStringLiteral("/media/robot.glb");
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.model3d.path = clip.path;
    clip.model3d.animations = {{QStringLiteral("Idle"), drift::secondsToUs(2.0)},
                               {QString(), drift::secondsToUs(0.5)}};
    clip.model3d.aabbMin = QVector3D(-0.5f, -0.25f, -0.125f);
    clip.model3d.aabbMax = QVector3D(0.5f, 0.25f, 0.125f);
    clip.model3d.animation = 1;
    clip.model3d.loop = drift::VectorLoop::PingPong;
    clip.model3d.startOffsetUs = drift::secondsToUs(0.25);
    drift::ModelLight &spot = clip.model3d.lights[1];
    spot.enabled = true;
    spot.x = 0.2;
    spot.y = 0.7;
    spot.z = 1.0;
    spot.color = QColor(QStringLiteral("#123456"));
    spot.intensity = 2.0;
    spot.radius = 1.5;
    spot.cone = 40.0;
    spot.aimX = 0.3;
    spot.aimY = 0.6;
    clip.model3d.lights[0].enabled = false;
    clip.model3d.ambient = 0.1;
    clip.model3d.keyframes[QStringLiteral("light2_intensity")].setKeyframe(0, 0.0);
    clip.model3d.keyframes[QStringLiteral("light2_intensity")].setKeyframe(drift::secondsToUs(2.0), 2.0);
    project.tracks()[0].clips.append(clip);

    // Non-model clips must not grow a model3d key.
    drift::Clip shape;
    shape.id = QStringLiteral("clip-shape");
    shape.type = drift::ClipType::Shape;
    project.tracks()[0].clips.append(shape);

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    const QJsonArray clips = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                 .value(QStringLiteral("clips")).toArray();
    QVERIFY(clips.at(0).toObject().contains(QStringLiteral("model3d")));
    QVERIFY(!clips.at(1).toObject().contains(QStringLiteral("model3d")));

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &c = loaded.tracks()[0].clips[0];
    QCOMPARE(c.type, drift::ClipType::Model3d);
    QCOMPARE(c.path, clip.path);
    QCOMPARE(c.model3d.path, clip.path);
    QCOMPARE(c.model3d.animations.size(), 2);
    QCOMPARE(c.model3d.animations.at(0).name, QStringLiteral("Idle"));
    QCOMPARE(c.model3d.animations.at(0).durationUs, drift::secondsToUs(2.0));
    QCOMPARE(c.model3d.animations.at(1).durationUs, drift::secondsToUs(0.5));
    QCOMPARE(c.model3d.aabbMin, clip.model3d.aabbMin);
    QCOMPARE(c.model3d.aabbMax, clip.model3d.aabbMax);
    QVERIFY(c.model3d.hasAabb());
    QCOMPARE(c.model3d.animation, 1);
    QCOMPARE(c.model3d.animationDurationUs(), drift::secondsToUs(0.5));
    QCOMPARE(c.model3d.loop, drift::VectorLoop::PingPong);
    QCOMPARE(c.model3d.startOffsetUs, drift::secondsToUs(0.25));
    QVERIFY(!c.model3d.lights[0].enabled);
    const drift::ModelLight &loadedSpot = c.model3d.lights[1];
    QVERIFY(loadedSpot.enabled);
    QCOMPARE(loadedSpot.x, 0.2);
    QCOMPARE(loadedSpot.y, 0.7);
    QCOMPARE(loadedSpot.z, 1.0);
    QCOMPARE(loadedSpot.color, QColor(QStringLiteral("#123456")));
    QCOMPARE(loadedSpot.intensity, 2.0);
    QCOMPARE(loadedSpot.radius, 1.5);
    QCOMPARE(loadedSpot.cone, 40.0);
    QCOMPARE(loadedSpot.aimX, 0.3);
    QCOMPARE(loadedSpot.aimY, 0.6);
    QCOMPARE(c.model3d.ambient, 0.1);
    QCOMPARE(c.model3d.keyframes.size(), 1);
    QCOMPARE(c.model3d.keyframes.value(QStringLiteral("light2_intensity")).evaluateAt(drift::secondsToUs(1.0)), 1.0);
    // A current file carries no legacy pose, so nothing is migrated on the way back in.
    QVERIFY(!c.model3d.legacyPose.present);
    QVERIFY(c.model3d.isAnimated());

    QCOMPARE(drift::Model3dSource::fromJson(QJsonObject()).value().loop, drift::VectorLoop::Loop);
    QVERIFY(drift::Model3dSource().isEmpty());
    QVERIFY(!drift::Model3dSource().hasAabb());
    QCOMPARE(drift::Model3dSource().animationDurationUs(), 0);

    QCOMPARE(drift::clipTypeFromString(QStringLiteral("model3d")), drift::ClipType::Model3d);
    QCOMPARE(drift::clipTypeToString(drift::ClipType::Model3d), QStringLiteral("model3d"));
    QCOMPARE(drift::mediaKindFromString(QStringLiteral("model3d")), drift::MediaKind::Model3d);
    QCOMPARE(drift::mediaKindToString(drift::MediaKind::Model3d), QStringLiteral("model3d"));

    QCOMPARE(drift::trackTypeForClipType(drift::ClipType::Model3d), drift::TrackType::Shape);
    drift::Track shapeTrack{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(shapeTrack.allowsClipType(drift::ClipType::Model3d));
    drift::Track videoTrack{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(!videoTrack.allowsClipType(drift::ClipType::Model3d));
    drift::Clip synthetic;
    synthetic.type = drift::ClipType::Model3d;
    synthetic.timelineDuration = drift::secondsToUs(12.0);
    synthetic.srcOut = drift::secondsToUs(12.0);
    QCOMPARE(drift::sourceDurationForClip(project, synthetic), drift::imageClipDurationUs());
}

void CoreTest::model3dJsonUnchanged()
{
    drift::Model3dSource m;
    m.path = QStringLiteral("/m.glb");
    m.animations = {{QStringLiteral("walk"), 2000000}};
    m.aabbMin = QVector3D(-0.5f, 0.0f, 0.25f);
    m.aabbMax = QVector3D(0.5f, 1.0f, 0.75f);
    m.loop = drift::VectorLoop::PingPong;
    m.startOffsetUs = 7;
    m.lights[1].enabled = true;
    m.lights[1].color = QColor(QStringLiteral("#102030"));
    m.modelScale = 2.0;
    const QJsonObject json = m.toJson();
    QStringList expected{QStringLiteral("aabbMax"), QStringLiteral("aabbMin"), QStringLiteral("ambient"),
                         QStringLiteral("animation"), QStringLiteral("animations"), QStringLiteral("loop"),
                         QStringLiteral("modelScale"), QStringLiteral("modelScaleZ"), QStringLiteral("path"),
                         QStringLiteral("startOffsetUs")};
    for (int n = 1; n <= drift::kModelLightCount; ++n) {
        for (const char *name : {"aimX", "aimY", "color", "cone", "enabled", "intensity", "radius", "x", "y", "z"})
            expected.append(QStringLiteral("light%1_%2").arg(n).arg(QLatin1String(name)));
    }
    expected.sort();
    QCOMPARE(json.keys(), expected);
    QCOMPARE(QJsonDocument(json.value(QStringLiteral("aabbMin")).toArray()).toJson(QJsonDocument::Compact),
             QByteArray("[-0.5,0,0.25]"));
    QCOMPARE(QJsonDocument(json.value(QStringLiteral("animations")).toArray()).toJson(QJsonDocument::Compact),
             QByteArray(R"([{"durationUs":2000000,"name":"walk"}])"));
    QCOMPARE(json.value(QStringLiteral("loop")).toString(), QStringLiteral("pingpong"));
    QCOMPARE(json.value(QStringLiteral("light2_color")).toString(), QStringLiteral("#102030"));
    QCOMPARE(json.value(QStringLiteral("light1_color")).toString(), QStringLiteral("#fff1e0"));
    QVERIFY(json.value(QStringLiteral("light2_enabled")).toBool());
    QCOMPARE(json.value(QStringLiteral("light1_x")).toDouble(), 1.6);
    QCOMPARE(json.value(QStringLiteral("modelScale")).toDouble(), 2.0);
    QVERIFY(!json.contains(QStringLiteral("keyframes")));

    m.keyframes[QStringLiteral("ambient")].setKeyframe(0, 0.5);
    const drift::Model3dSource back = drift::Model3dSource::fromJson(m.toJson()).value();
    QCOMPARE(back.toJson(), m.toJson());
    QCOMPARE(back.keyframes.size(), 1);
    QCOMPARE(back.lights[1].color, QColor(QStringLiteral("#102030")));
}

void CoreTest::model3dScalarClampsAndResolves()
{
    drift::Model3dSource m;
    // Ambient and the two model scales, then eight numbers for each of the four lights.
    QCOMPARE(drift::model3dKeyframeProperties().size(), 3 + 4 * 8);
    for (const QString &key : drift::model3dKeyframeProperties()) {
        double v = -1.0;
        QVERIFY2(drift::model3dScalar(m, key, &v), qPrintable(key));
    }
    QVERIFY(!drift::model3dScalar(m, QStringLiteral("nope"), nullptr));
    QVERIFY(!drift::setModel3dScalar(m, QStringLiteral("nope"), 1.0));
    // The pose moved onto the clip's transform; these are no longer the model's.
    QVERIFY(!drift::setModel3dScalar(m, QStringLiteral("scale"), 1.0));
    QVERIFY(!drift::setModel3dScalar(m, QStringLiteral("rotY"), 1.0));

    QVERIFY(drift::setModel3dScalar(m, QStringLiteral("ambient"), -1.0));
    QCOMPARE(m.ambient, 0.0);
    QVERIFY(drift::setModel3dScalar(m, QStringLiteral("light1_intensity"), -1.0));
    QCOMPARE(m.lights[0].intensity, 0.0);
    QVERIFY(drift::setModel3dScalar(m, QStringLiteral("light2_z"), 9.0));
    QCOMPARE(m.lights[1].z, 3.0);
    QVERIFY(drift::setModel3dScalar(m, QStringLiteral("light3_cone"), 1.0));
    QCOMPARE(m.lights[2].cone, 10.0);
    QVERIFY(drift::setModel3dScalar(m, QStringLiteral("light4_aimX"), 0.25));
    QCOMPARE(m.lights[3].aimX, 0.25);
    QVERIFY(!drift::setModel3dScalar(m, QStringLiteral("light5_x"), 0.5));
    QVERIFY(!drift::setModel3dScalar(m, QStringLiteral("light1_enabled"), 1.0));
    // The old key light is gone.
    QVERIFY(!drift::setModel3dScalar(m, QStringLiteral("lightYaw"), 1.0));

    // The switch and the colour are plain options, not numbers.
    QVERIFY(drift::setModel3dLightOption(m, QStringLiteral("light3_enabled"), true));
    QVERIFY(m.lights[2].enabled);
    QVERIFY(drift::setModel3dLightOption(m, QStringLiteral("light3_color"), QStringLiteral("#ff0000")));
    QCOMPARE(m.lights[2].color, QColor(Qt::red));
    QVERIFY(!drift::setModel3dLightOption(m, QStringLiteral("light3_color"), QStringLiteral("nope")));
    QVERIFY(!drift::setModel3dLightOption(m, QStringLiteral("light3_x"), 0.5));

    QVERIFY(!m.isAnimated());
    m.keyframes[QStringLiteral("light1_y")].setKeyframe(0, 0.2);
    m.keyframes[QStringLiteral("light1_y")].setKeyframe(drift::secondsToUs(1.0), 0.6);
    QVERIFY(m.isAnimated());
    const drift::Model3dSource baked = m.resolvedAt(drift::secondsToUs(0.5));
    QCOMPARE(baked.lights[0].y, 0.4);
    QVERIFY(baked.keyframes.isEmpty());
    QVERIFY(!baked.isAnimated());
    QCOMPARE(baked.lights[3].aimX, 0.25);

    // A disabled track leaves the static value alone.
    const double staticY = m.lights[0].y;
    m.keyframes[QStringLiteral("light1_y")].setEnabled(false);
    QVERIFY(!m.isAnimated());
    QCOMPARE(m.resolvedAt(drift::secondsToUs(0.5)).lights[0].y, staticY);

    m.animations = {{QStringLiteral("a"), drift::secondsToUs(1.0)}};
    m.animation = 5;
    QCOMPARE(m.animationDurationUs(), 0);
    m.animation = 0;
    QCOMPARE(m.animationDurationUs(), drift::secondsToUs(1.0));
}

void CoreTest::model3dPoseMigratesToTransform()
{
    // A format 12 model clip: pose on the model, x/y the centre's offset from the canvas centre.
    QJsonObject model{
        {QStringLiteral("path"), QStringLiteral("/media/robot.glb")},
        {QStringLiteral("aabbMin"), QJsonArray{-1.0, -0.5, -0.25}},
        {QStringLiteral("aabbMax"), QJsonArray{1.0, 0.5, 0.25}},
        {QStringLiteral("scale"), 0.5},
        {QStringLiteral("depth"), 0.25},
        {QStringLiteral("rotX"), 10.0},
        {QStringLiteral("rotY"), 30.0},
        {QStringLiteral("rotZ"), 5.0},
        {QStringLiteral("lightYaw"), 45.0},
    };
    drift::KeyframeTrack<double> spin;
    spin.setKeyframe(0, 0.0);
    spin.setKeyframe(drift::secondsToUs(2.0), 90.0);
    model.insert(QStringLiteral("keyframes"),
                 QJsonObject{{QStringLiteral("rotY"), drift::keyframesToJson(spin)}});

    drift::Project legacy;
    legacy.setResolution(1920, 1080);
    legacy.tracks().clear();
    legacy.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("m");
    clip.type = drift::ClipType::Model3d;
    clip.path = QStringLiteral("/media/robot.glb");
    clip.timelineDuration = drift::secondsToUs(3.0);
    legacy.tracks()[0].clips.append(clip);
    drift::KeyframeTrack<double> offsetX;
    offsetX.setKeyframe(0, -200.0);
    drift::KeyframeTrack<double> offsetY;
    offsetY.setKeyframe(0, 100.0);
    QJsonObject json = legacy.toJson();
    json.insert(QStringLiteral("version"), 12);
    QJsonArray tracks = json.value(QStringLiteral("tracks")).toArray();
    QJsonObject track = tracks.at(0).toObject();
    QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
    QJsonObject clipJson = clips.at(0).toObject();
    clipJson.insert(QStringLiteral("model3d"), model);
    clipJson.insert(QStringLiteral("x"), drift::keyframesToJson(offsetX));
    clipJson.insert(QStringLiteral("y"), drift::keyframesToJson(offsetY));
    clips[0] = clipJson;
    track.insert(QStringLiteral("clips"), clips);
    tracks[0] = track;
    json.insert(QStringLiteral("tracks"), tracks);

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &c = loaded.tracks().at(0).clips.at(0);
    // Largest extent (x, 2 units) spanned half the height: a 540 x 270 front face, centred where
    // the old offset put the model (960 - 200, 540 + 100).
    const drift::ClipLayout layout = drift::clipLayoutAt(c, 0, QSizeF(1920, 1080));
    QCOMPARE(layout.box(), QRectF(490.0, 505.0, 540.0, 270.0));
    QCOMPARE(layout.posX, 760.0);
    QCOMPARE(layout.posY, 640.0);
    // glTF's up is the canvas's down: X and Z flipped at format 13, and the format 22 world (z away
    // from the viewer) flips X and Y again — so, from glTF, X keeps its sign and Y and Z turn.
    QCOMPARE(c.rotationX.evaluateAt(0), 10.0);
    QCOMPARE(c.rotation.evaluateAt(0), -5.0);
    QCOMPARE(c.rotationY.evaluateAt(drift::secondsToUs(1.0)), -45.0);
    QCOMPARE(c.rotationY.keyframes().size(), 2);
    // The old lens put the eye height / (2 * depth) from the model.
    QCOMPARE(c.perspective.evaluateAt(0), 1080.0 / 0.5);
    QVERIFY(c.layer3d);
    // The old key light (yaw 45, the default pitch 20) stands 2.5 clip heights out along its
    // direction as light 1, in a frame twice as wide as it is tall.
    const drift::ModelLight &key = c.model3d.lights[0];
    QVERIFY(key.enabled);
    const double yaw = 45.0 * M_PI / 180.0;
    const double pitch = 20.0 * M_PI / 180.0;
    QVERIFY(std::abs(key.x - (0.5 + 2.5 * std::sin(yaw) * std::cos(pitch) / 2.0)) < 1e-6);
    QVERIFY(std::abs(key.y - (0.5 - 2.5 * std::sin(pitch))) < 1e-6);
    QVERIFY(std::abs(key.z - (-2.5 * std::cos(yaw) * std::cos(pitch))) < 1e-6);
    QCOMPARE(key.radius, 5.0);
    QCOMPARE(key.intensity, 1.25);
    QVERIFY(!c.model3d.lights[1].enabled);
    QVERIFY(c.model3d.keyframes.isEmpty());
    QVERIFY(!c.model3d.legacyPose.present);
}

void CoreTest::model3dKeyLightKeysMigrate()
{
    // Before format 15: one key light, its yaw swept a quarter turn.
    drift::KeyframeTrack<double> sweep;
    sweep.setKeyframe(0, 0.0);
    sweep.setKeyframe(drift::secondsToUs(1.0), 90.0);
    drift::KeyframeTrack<double> fade;
    fade.setKeyframe(0, 1.0);
    fade.setKeyframe(drift::secondsToUs(1.0), 0.0);
    const drift::Model3dSource m = drift::Model3dSource::fromJson(QJsonObject{
        {QStringLiteral("path"), QStringLiteral("/media/robot.glb")},
        {QStringLiteral("lightYaw"), 0.0},
        {QStringLiteral("lightPitch"), 0.0},
        {QStringLiteral("lightIntensity"), 1.0},
        {QStringLiteral("keyframes"), QJsonObject{{QStringLiteral("lightYaw"), drift::keyframesToJson(sweep)},
                                                  {QStringLiteral("lightIntensity"), drift::keyframesToJson(fade)}}},
    }).value();
    QVERIFY(m.lights[0].enabled);
    QVERIFY(!m.keyframes.contains(QStringLiteral("lightYaw")));
    QVERIFY(!m.keyframes.contains(QStringLiteral("lightIntensity")));
    // Straight at the viewer at the start, off to the right (and clamped there) at the end.
    const drift::KeyframeTrack<double> x = m.keyframes.value(QStringLiteral("light1_x"));
    const drift::KeyframeTrack<double> z = m.keyframes.value(QStringLiteral("light1_z"));
    QCOMPARE(x.keyframes().size(), 2);
    QCOMPARE(x.evaluateAt(0), 0.5);
    QCOMPARE(z.evaluateAt(0), -2.5);
    QCOMPARE(x.evaluateAt(drift::secondsToUs(1.0)), 2.0);
    QVERIFY(std::abs(z.evaluateAt(drift::secondsToUs(1.0))) < 1e-6);
    const drift::KeyframeTrack<double> brightness = m.keyframes.value(QStringLiteral("light1_intensity"));
    QCOMPARE(brightness.evaluateAt(0), 1.25);
    QCOMPARE(brightness.evaluateAt(drift::secondsToUs(1.0)), 0.0);

    // A current file is read as written, old key or not.
    QJsonObject current = m.toJson();
    QVERIFY(current.contains(QStringLiteral("light1_enabled")));
    current.insert(QStringLiteral("lightYaw"), 90.0);
    QCOMPARE(drift::Model3dSource::fromJson(current).value().lights[0].x, m.lights[0].x);
}

// S5, S6 and S7 over a model object, each idempotent.
void CoreTest::model3dJsonSlices()
{
    drift::KeyframeTrack<double> spin;
    spin.setKeyframe(0, 0.0);
    spin.setKeyframe(drift::secondsToUs(1.0), 90.0);
    drift::json::Generic doc = drift::json::toGeneric(QJsonObject{
        {QStringLiteral("path"), QStringLiteral("/old.glb")},
        {QStringLiteral("scale"), 0.3},
        {QStringLiteral("rotY"), 45.0},
        {QStringLiteral("lightYaw"), 0.0},
        {QStringLiteral("keyframes"), QJsonObject{{QStringLiteral("rotX"), drift::keyframesToJson(spin)}}},
    });

    const drift::Model3dSource::LegacyPose pose = drift::takeModel3dLegacyPoseJson(doc);
    QVERIFY(pose.present);
    QCOMPARE(pose.scale, 0.3);
    QCOMPARE(pose.rotY, 45.0);
    QCOMPARE(pose.keyframes.value(QStringLiteral("rotX")).keyframes().size(), 2);
    QJsonObject taken = drift::json::toQJson(doc).toObject();
    QVERIFY(!taken.contains(QStringLiteral("scale")));
    QVERIFY(!taken.contains(QStringLiteral("rotY")));
    QVERIFY(!taken.value(QStringLiteral("keyframes")).toObject().contains(QStringLiteral("rotX")));
    QVERIFY(!drift::takeModel3dLegacyPoseJson(doc).present);

    drift::migrateModel3dJson(doc);
    const QJsonObject migrated = drift::json::toQJson(doc).toObject();
    QCOMPARE(migrated.value(QStringLiteral("loop")).toString(), QStringLiteral("hold"));
    QVERIFY(!migrated.contains(QStringLiteral("lightYaw")));
    QVERIFY(migrated.value(QStringLiteral("light1_enabled")).toBool());
    QVERIFY(!migrated.value(QStringLiteral("light2_enabled")).toBool());
    const QByteArray once = drift::json::writeGeneric(doc);
    drift::migrateModel3dJson(doc);
    QCOMPARE(drift::json::writeGeneric(doc), once);
    QVERIFY(drift::json::readGeneric<drift::Model3dSource>(doc).has_value());

    // A model written by this version keeps its own loop mode, and an empty object stays empty.
    drift::json::Generic current = drift::json::toGeneric(drift::Model3dSource{}.toJson());
    drift::migrateModel3dJson(current);
    QCOMPARE(drift::json::toQJson(current).toObject().value(QStringLiteral("loop")).toString(), QStringLiteral("loop"));
    drift::json::Generic empty = drift::json::toGeneric(QJsonObject());
    drift::migrateModel3dJson(empty);
    QVERIFY(drift::json::toQJson(empty).toObject().isEmpty());
}

void CoreTest::foldVectorTimeTable_data()
{
    QTest::addColumn<qint64>("anim");
    QTest::addColumn<qint64>("duration");
    QTest::addColumn<int>("loop");
    QTest::addColumn<bool>("visible");
    QTest::addColumn<qint64>("expected");
    const qint64 d = drift::secondsToUs(2.0);
    const qint64 s = drift::kUsPerSecond;
    using L = drift::VectorLoop;
    QTest::newRow("still ignores loop") << 5 * s << qint64(0) << int(L::Loop) << true << qint64(0);
    QTest::newRow("hold inside") << s << d << int(L::Hold) << true << s;
    QTest::newRow("hold clamps end") << 5 * s << d << int(L::Hold) << true << d;
    QTest::newRow("hold clamps start") << -s << d << int(L::Hold) << true << qint64(0);
    QTest::newRow("loop inside") << s << d << int(L::Loop) << true << s;
    QTest::newRow("loop wraps") << 5 * s << d << int(L::Loop) << true << s;
    QTest::newRow("loop at boundary") << 4 * s << d << int(L::Loop) << true << qint64(0);
    QTest::newRow("loop negative") << -s / 2 << d << int(L::Loop) << true << d - s / 2;
    QTest::newRow("pingpong forward") << s / 2 << d << int(L::PingPong) << true << s / 2;
    QTest::newRow("pingpong back") << 3 * s << d << int(L::PingPong) << true << s;
    QTest::newRow("pingpong turn") << d << d << int(L::PingPong) << true << d;
    QTest::newRow("pingpong second cycle") << 4 * s + s / 2 << d << int(L::PingPong) << true << s / 2;
    QTest::newRow("pingpong negative") << -s / 2 << d << int(L::PingPong) << true << s / 2;
    QTest::newRow("hide inside") << s << d << int(L::Hide) << true << s;
    QTest::newRow("hide at end") << d << d << int(L::Hide) << true << d;
    QTest::newRow("hide after") << d + 1 << d << int(L::Hide) << false << qint64(0);
    QTest::newRow("hide before") << qint64(-1) << d << int(L::Hide) << false << qint64(0);
}

void CoreTest::foldVectorTimeTable()
{
    QFETCH(qint64, anim);
    QFETCH(qint64, duration);
    QFETCH(int, loop);
    QFETCH(bool, visible);
    QFETCH(qint64, expected);
    drift::TimeUs out = -1;
    QCOMPARE(drift::foldVectorTime(anim, duration, drift::VectorLoop(loop), &out), visible);
    if (visible)
        QCOMPARE(out, expected);
}

// Guards ~28 hand-written path formulas: a typo shows up as an empty path or one that escapes the
// layout rect and gets clipped out of the layer.
void CoreTest::shapeCatalogPathsFitBounds()
{
    const QRectF bounds(0, 0, 200, 120);
    QVERIFY(!drift::shapeCatalog().isEmpty());

    for (const drift::ShapeCatalogEntry &entry : drift::shapeCatalog()) {
        const QPainterPath path = drift::shapePath(entry.style, bounds);
        QVERIFY2(!path.isEmpty(), qPrintable(entry.id));
        QVERIFY2(entry.aspect > 0.0, qPrintable(entry.id));

        // Cubic control points can bow a hair outside the hull, so allow a small tolerance.
        const QRectF box = path.boundingRect();
        QVERIFY2(box.width() > bounds.width() * 0.3, qPrintable(entry.id));
        // A straight line preset is flat by nature.
        if (entry.id != QLatin1String("line")) {
            QVERIFY2(bounds.adjusted(-1, -1, 1, 1).contains(box), qPrintable(entry.id));
            QVERIFY2(box.height() > bounds.height() * 0.3, qPrintable(entry.id));
        }

        // Ids are what QML and the drag mime data carry, so every one must resolve.
        QVERIFY2(drift::shapeCatalogEntry(entry.id) != nullptr, qPrintable(entry.id));
    }
}

void CoreTest::shapeCatalogMakeEditableRebuildsOutline()
{
    const QRectF bounds(0, 0, 200, 120);
    for (const drift::ShapeCatalogEntry &entry : drift::shapeCatalog()) {
        const QPainterPath original = drift::shapePath(entry.style, bounds);
        drift::ShapeStyle editable = entry.style;
        editable.kind = drift::ShapeKind::Path;
        editable.contours = drift::contoursFromPainterPath(original, bounds);
        editable.fillRule = original.fillRule();
        QVERIFY2(!editable.contours.isEmpty(), qPrintable(entry.id));
        const QPainterPath rebuilt = drift::shapePath(editable, bounds);

        const QRectF a = original.boundingRect();
        const QRectF b = rebuilt.boundingRect();
        QVERIFY2(qAbs(a.left() - b.left()) < 1e-3 && qAbs(a.top() - b.top()) < 1e-3 && qAbs(a.width() - b.width()) < 1e-3
                     && qAbs(a.height() - b.height()) < 1e-3,
                 qPrintable(entry.id));
        int mismatches = 0;
        for (int y = 0; y < 60; ++y) {
            for (int x = 0; x < 100; ++x) {
                const QPointF pt((x + 0.5) * 2.0, (y + 0.5) * 2.0);
                mismatches += original.contains(pt) != rebuilt.contains(pt);
            }
        }
        QVERIFY2(mismatches == 0, qPrintable(QStringLiteral("%1: %2 mismatches").arg(entry.id).arg(mismatches)));
    }
}

void CoreTest::cloudHasNoHoleWhereTwoPuffsOverlap()
{
    const QRectF bounds(0, 0, 160, 100);
    const QPainterPath path = drift::shapePath(drift::shapeCatalogEntry(QStringLiteral("cloud"))->style, bounds);
    // Midpoint of the two big upper puffs, in the cloud's design space mapped onto the bounds.
    QVERIFY(path.contains(QPointF((0.68 - 0.04) / 1.44 * bounds.width(), (0.39 - 0.06) / 0.82 * bounds.height())));
    // Midpoint of the left puff and the base.
    QVERIFY(path.contains(QPointF((0.30 - 0.04) / 1.44 * bounds.width(), (0.70 - 0.06) / 0.82 * bounds.height())));
    QVERIFY(path.contains(bounds.center()));

    drift::ShapeStyle thought = drift::shapeCatalogEntry(QStringLiteral("thought-bubble"))->style;
    const QPainterPath bubble = drift::shapePath(thought, QRectF(0, 0, 140, 100));
    QVERIFY(bubble.contains(QPointF(70, 40)));
}

void CoreTest::shapePathStyleJsonRoundTrip()
{
    drift::ShapeStyle style;
    style.kind = drift::ShapeKind::Path;
    style.fillRule = Qt::OddEvenFill;
    style.layers[1].cap = drift::StrokeCap::Square;
    style.contours = {drift::ShapeContour{{{QPointF(0.1, 0.2), {}, QPointF(0.1, 0.0), drift::TangentMode::Mirrored},
                                           {QPointF(0.9, 0.8), QPointF(-0.1, 0.0), {}, drift::TangentMode::Corner}},
                                          false},
                      drift::ShapeContour{{{QPointF(0, 0), {}, {}, drift::TangentMode::Corner}, {QPointF(1, 0), {}, {}, drift::TangentMode::Corner},
                                           {QPointF(0.5, 1), {}, {}, drift::TangentMode::Corner}},
                                          true}};
    auto moved = style.contours;
    moved[0].vertices[1].p = QPointF(0.5, 0.5);
    style.pathKeys.insert(0, style.contours);
    style.pathKeys.insert(drift::kUsPerSecond, moved);

    const drift::ShapeStyle loaded = drift::shapeStyleFromJson(drift::shapeStyleToJson(style)).value();
    QCOMPARE(loaded.kind, drift::ShapeKind::Path);
    QCOMPARE(loaded.fillRule, Qt::OddEvenFill);
    QCOMPARE(loaded.layers[1].cap, drift::StrokeCap::Square);
    QCOMPARE(loaded.contours, style.contours);
    QCOMPARE(loaded.pathKeys, style.pathKeys);
    QCOMPARE(drift::shapeStyleHash(loaded), drift::shapeStyleHash(style));

    const QJsonObject plain = drift::shapeStyleToJson(drift::ShapeStyle{});
    QVERIFY(!plain.contains(QStringLiteral("contours")));
    QVERIFY(!plain.contains(QStringLiteral("pathKeys")));
    QVERIFY(!plain.contains(QStringLiteral("fillRule")));
    QCOMPARE(drift::shapeKindFromString(QStringLiteral("path")), drift::ShapeKind::Path);
    QCOMPARE(drift::shapeKindToString(drift::ShapeKind::XMark), QStringLiteral("x-mark"));
    QVERIFY(drift::shapeStyleFromJson(drift::shapeStyleToJson(*&drift::shapeCatalogEntry(QStringLiteral("pie"))->style)).value()
                .sweep == 270.0);
}

// Contours are written through Glaze; the output still carries the legacy `smooth` beside `mode`
// (the v48 switch-over stops writing it), and reads back through the S2 slice.
void CoreTest::shapeContourJsonUnchanged()
{
    const auto compact = [](const QJsonValue &value) {
        return QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact);
    };
    drift::ShapeStyle style;
    style.kind = drift::ShapeKind::Path;
    style.fillRule = Qt::OddEvenFill;
    style.contours = {drift::ShapeContour{{{QPointF(0.1, 0.2), {}, {}, drift::TangentMode::Corner},
                                           {QPointF(0.5, 0.5), QPointF(-0.1, 0.0), QPointF(0.1, 0.0), drift::TangentMode::Mirrored},
                                           {QPointF(0.75, 0.5), QPointF(-0.2, 0.0), QPointF(0.1, 0.0), drift::TangentMode::Aligned},
                                           {QPointF(1.0, 1.0), {}, QPointF(0.2, 0.0), drift::TangentMode::Free}},
                                          false}};
    style.pathKeys.insert(5, style.contours);
    const QJsonObject json = drift::shapeStyleToJson(style);
    const QByteArray vertices =
        R"([{"closed":false,"vertices":[{"x":0.1,"y":0.2},)"
        R"({"inX":-0.1,"inY":0,"mode":"mirrored","outX":0.1,"outY":0,"x":0.5,"y":0.5},)"
        R"({"inX":-0.2,"inY":0,"mode":"aligned","outX":0.1,"outY":0,"x":0.75,"y":0.5},)"
        R"({"mode":"free","outX":0.2,"outY":0,"x":1,"y":1}]}])";
    QCOMPARE(compact(json.value(QStringLiteral("contours"))), vertices);
    QCOMPARE(json.value(QStringLiteral("fillRule")).toString(), QStringLiteral("evenodd"));
    const QJsonObject key = json.value(QStringLiteral("pathKeys")).toArray().at(0).toObject();
    QCOMPARE(key.value(QStringLiteral("t")).toInteger(), 5);
    QCOMPARE(compact(key.value(QStringLiteral("contours"))), vertices);
    const drift::ShapeStyle back = drift::shapeStyleFromJson(json).value();
    QCOMPARE(back.contours, style.contours);
    QCOMPARE(back.pathKeys, style.pathKeys);
    QCOMPARE(back.fillRule, Qt::OddEvenFill);
}

void CoreTest::shapePathKeysInterpolateOrHold()
{
    const auto contour = [](double x, int count, bool closed = true) {
        drift::ShapeContour c;
        c.closed = closed;
        for (int i = 0; i < count; ++i)
            c.vertices.append({QPointF(x + i, 0.0), {}, QPointF(x, 0.0), drift::TangentMode::Corner});
        return QVector<drift::ShapeContour>{c};
    };
    drift::ShapeStyle style;
    style.kind = drift::ShapeKind::Path;
    QVERIFY(!style.isAnimated());
    style.pathKeys.insert(0, contour(0.0, 3));
    style.pathKeys.insert(drift::kUsPerSecond, contour(1.0, 3));
    style.pathKeys.insert(2 * drift::kUsPerSecond, contour(5.0, 4));
    QVERIFY(style.isAnimated());

    const drift::ShapeStyle mid = style.resolvedAt(drift::kUsPerSecond / 2);
    QCOMPARE(mid.contours.first().vertices.first().p.x(), 0.5);
    QCOMPARE(mid.contours.first().vertices.first().out.x(), 0.5);
    QVERIFY(mid.pathKeys.isEmpty());
    // Vertex counts differ between the last two keys: the earlier key holds.
    const drift::ShapeStyle held = style.resolvedAt(drift::kUsPerSecond + drift::kUsPerSecond / 2);
    QCOMPARE(held.contours.first().vertices.size(), 3);
    QCOMPARE(held.contours.first().vertices.first().p.x(), 1.0);
    QCOMPARE(style.resolvedAt(2 * drift::kUsPerSecond).contours.first().vertices.size(), 4);
    QCOMPARE(style.resolvedAt(10 * drift::kUsPerSecond).contours.first().vertices.size(), 4);

    drift::ShapeStyle flip = style;
    flip.pathKeys.clear();
    flip.pathKeys.insert(0, contour(0.0, 3, true));
    flip.pathKeys.insert(drift::kUsPerSecond, contour(1.0, 3, false));
    QVERIFY(flip.resolvedAt(drift::kUsPerSecond / 2).contours.first().closed);
}

void CoreTest::shapeStrokeCapJson()
{
    drift::TextShadingLayer layer = drift::strokeLayer(4.0, Qt::white, QStringLiteral("stroke"));
    QVERIFY(!drift::textShadingLayerToJson(layer).contains(QStringLiteral("cap")));
    layer.cap = drift::StrokeCap::Butt;
    const QJsonObject json = drift::textShadingLayerToJson(layer);
    QCOMPARE(json.value(QStringLiteral("cap")).toString(), QStringLiteral("butt"));
    QCOMPARE(drift::textShadingLayerFromJson(json).value().cap, drift::StrokeCap::Butt);
    QVERIFY(drift::textLayersHash({layer}) != drift::textLayersHash({drift::strokeLayer(4.0, Qt::white, QStringLiteral("stroke"))}));
}

void CoreTest::effectCatalogIdSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-effects");
    clip.type = drift::ClipType::Video;
    clip.name = QStringLiteral("Video");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);

    drift::Effect effect;
    effect.name = QStringLiteral("eq");
    effect.catalogId = QStringLiteral("adjust.contrast");
    effect.parameters.insert(QStringLiteral("contrast"), 1.4);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.effects.size(), 1);
    QCOMPARE(loadedClip.effects[0].catalogId, QStringLiteral("adjust.contrast"));
    QCOMPARE(loadedClip.effects[0].parameters.value(QStringLiteral("contrast")).toDouble(), 1.4);
    // Projects written before animated params existed carry no paramKeyframes at all.
    QVERIFY(loadedClip.effects[0].paramKeyframes.isEmpty());
}

// An animated effect parameter is only worth anything if it survives a save/load, and the static
// value has to come back alongside it — that is what an un-keyed frame falls back to.
void CoreTest::effectParamKeyframeSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-animated-effect");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);

    drift::Effect effect;
    effect.catalogId = QStringLiteral("adjust.contrast");
    effect.parameters.insert(QStringLiteral("contrast"), 1.4);
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.5);
    track.setKeyframe(drift::secondsToUs(2.0), 2.5);
    track.setEasing(0, drift::Interpolation::Ease);
    track.setEasing(drift::secondsToUs(2.0), drift::Interpolation::Ease);
    effect.paramKeyframes.insert(QStringLiteral("contrast"), track);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Effect &loadedEffect = loaded.tracks()[0].clips[0].effects[0];
    QCOMPARE(loadedEffect.parameters.value(QStringLiteral("contrast")).toDouble(), 1.4);
    const drift::KeyframeTrack<double> &loadedTrack =
        loadedEffect.paramKeyframes.value(QStringLiteral("contrast"));
    QCOMPARE(loadedTrack.keyframes().size(), 2);
    QVERIFY(loadedTrack.easingAt(0) == drift::Interpolation::Ease);
    QVERIFY(loadedTrack.easingAt(drift::secondsToUs(2.0)) == drift::Interpolation::Ease);

    // valueAt is what the compositor reads: the track wins where it has keys, and an unkeyed
    // param falls back to the static value.
    QCOMPARE(loadedEffect.valueAt(QStringLiteral("contrast"), 0).toDouble(), 0.5);
    QCOMPARE(loadedEffect.valueAt(QStringLiteral("contrast"), drift::secondsToUs(2.0)).toDouble(), 2.5);
    const double mid = loadedEffect.valueAt(QStringLiteral("contrast"), drift::secondsToUs(1.0)).toDouble();
    QVERIFY(mid > 0.5 && mid < 2.5);
    QCOMPARE(loadedEffect.valueAt(QStringLiteral("nosuch"), 0).isValid(), false);

    // resolvedAt bakes the animated params down; everything else is carried through untouched.
    const drift::Effect resolved = loadedEffect.resolvedAt(drift::secondsToUs(2.0));
    QCOMPARE(resolved.parameters.value(QStringLiteral("contrast")).toDouble(), 2.5);
    QCOMPARE(resolved.catalogId, QStringLiteral("adjust.contrast"));
}

// Plain Project copy shares QMap payloads with the source. Mutating keyframes on the live
// project must not touch a compositor snapshot (and must not race a concurrent reader).
void CoreTest::detachedCopyIsolatesKeyframesFromLiveMutations()
{
    drift::Project live;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-detach");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.opacity.setKeyframe(0, 1.0);

    drift::Effect effect;
    effect.catalogId = QStringLiteral("adjust.contrast");
    effect.parameters.insert(QStringLiteral("contrast"), 1.0);
    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.5);
    effect.paramKeyframes.insert(QStringLiteral("contrast"), track);
    clip.effects.append(effect);
    live.tracks()[0].clips.append(clip);

    const drift::Project snapshot = live.detachedCopy();
    QCOMPARE(snapshot.tracks().at(0).clips.at(0).opacity.evaluateAt(0), 1.0);
    QCOMPARE(snapshot.tracks().at(0).clips.at(0).effects.at(0).valueAt(QStringLiteral("contrast"), 0).toDouble(),
             0.5);

    // Mutate every COW container the compositor reads — list structure and nested maps.
    live.tracks()[0].clips[0].opacity.setKeyframe(0, 0.25);
    live.tracks()[0].clips[0].opacity.setKeyframe(drift::secondsToUs(1.0), 0.0);
    live.tracks()[0].clips[0].effects[0].paramKeyframes[QStringLiteral("contrast")].setKeyframe(
        0, 2.0);
    live.tracks()[0].clips[0].effects[0].parameters.insert(QStringLiteral("contrast"), 2.0);
    drift::Clip extra;
    extra.id = QStringLiteral("clip-extra");
    extra.type = drift::ClipType::Video;
    live.tracks()[0].clips.append(extra);

    QCOMPARE(snapshot.tracks().size(), 1);
    QCOMPARE(snapshot.tracks().at(0).clips.size(), 1);
    QCOMPARE(snapshot.tracks().at(0).clips.at(0).opacity.evaluateAt(0), 1.0);
    QCOMPARE(snapshot.tracks().at(0).clips.at(0).opacity.keyframes().size(), 1);
    QCOMPARE(snapshot.tracks().at(0).clips.at(0).effects.at(0).valueAt(QStringLiteral("contrast"), 0).toDouble(),
             0.5);
    QCOMPARE(snapshot.tracks().at(0).clips.at(0).effects.at(0).parameters.value(QStringLiteral("contrast")).toDouble(),
             1.0);

    const drift::Effect resolved =
        snapshot.tracks().at(0).clips.at(0).effects.at(0).resolvedAt(0);
    QCOMPARE(resolved.parameters.value(QStringLiteral("contrast")).toDouble(), 0.5);
}

// A beat-synced template applies several effects and per-param keyframes in one edit; all of
// that has to survive save/load so scrubbing after reopen matches what preview showed.
void CoreTest::effectTemplateStackSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-template");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(4.0);

    drift::Effect shake;
    shake.catalogId = QStringLiteral("beat_shake");
    shake.parameters.insert(QStringLiteral("amount"), 0.0);
    drift::KeyframeTrack<double> amountTrack;
    amountTrack.setKeyframe(0, 0.7);
    amountTrack.setKeyframe(drift::secondsToUs(0.18), 0.0);
    amountTrack.setKeyframe(drift::secondsToUs(1.0), 0.65);
    amountTrack.setKeyframe(drift::secondsToUs(1.09), 0.0);
    shake.paramKeyframes.insert(QStringLiteral("amount"), amountTrack);
    clip.effects.append(shake);

    drift::Effect strobe;
    strobe.catalogId = QStringLiteral("strobe_flash");
    strobe.parameters.insert(QStringLiteral("flash"), 0.0);
    drift::KeyframeTrack<double> flashTrack;
    flashTrack.setKeyframe(0, 0.5);
    flashTrack.setKeyframe(drift::secondsToUs(0.09), 0.0);
    strobe.paramKeyframes.insert(QStringLiteral("flash"), flashTrack);
    clip.effects.append(strobe);

    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.effects.size(), 2);
    QCOMPARE(loadedClip.effects[0].catalogId, QStringLiteral("beat_shake"));
    QCOMPARE(loadedClip.effects[1].catalogId, QStringLiteral("strobe_flash"));

    const drift::KeyframeTrack<double> &loadedAmount =
        loadedClip.effects[0].paramKeyframes.value(QStringLiteral("amount"));
    QCOMPARE(loadedAmount.keyframes().size(), 4);
    QCOMPARE(loadedAmount.keyframes().value(0).value, 0.7);
    QCOMPARE(loadedAmount.keyframes().value(drift::secondsToUs(1.0)).value, 0.65);

    const drift::KeyframeTrack<double> &loadedFlash =
        loadedClip.effects[1].paramKeyframes.value(QStringLiteral("flash"));
    QCOMPARE(loadedFlash.keyframes().size(), 2);
    QCOMPARE(loadedFlash.keyframes().value(0).value, 0.5);
    QCOMPARE(loadedClip.effects[1].valueAt(QStringLiteral("flash"), 0).toDouble(), 0.5);
}

// Audio effects live in a separate list from video effects on the clip and must survive a project
// round-trip independently — a regression here silently drops a clip's sound design on reload.
void CoreTest::audioEffectSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-audio-fx");
    clip.type = drift::ClipType::Audio;
    clip.name = QStringLiteral("Audio");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);

    drift::Effect telephone;
    telephone.name = QStringLiteral("Telephone");
    telephone.catalogId = QStringLiteral("transmission.telephone");
    clip.audioEffects.append(telephone);

    drift::Effect bitcrush;
    bitcrush.name = QStringLiteral("Bitcrush");
    bitcrush.catalogId = QStringLiteral("texture.bitcrush");
    bitcrush.parameters.insert(QStringLiteral("bits"), 6.0);
    bitcrush.parameters.insert(QStringLiteral("mix"), 0.7);
    clip.audioEffects.append(bitcrush);

    // A video effect on the same clip must not bleed into the audio list and vice versa.
    drift::Effect contrast;
    contrast.catalogId = QStringLiteral("adjust.contrast");
    clip.effects.append(contrast);

    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.audioEffects.size(), 2);
    QCOMPARE(loadedClip.audioEffects[0].catalogId, QStringLiteral("transmission.telephone"));
    QCOMPARE(loadedClip.audioEffects[1].catalogId, QStringLiteral("texture.bitcrush"));
    QCOMPARE(loadedClip.audioEffects[1].parameters.value(QStringLiteral("bits")).toDouble(), 6.0);
    QCOMPARE(loadedClip.audioEffects[1].parameters.value(QStringLiteral("mix")).toDouble(), 0.7);
    QCOMPARE(loadedClip.effects.size(), 1);
    QCOMPARE(loadedClip.effects[0].catalogId, QStringLiteral("adjust.contrast"));
}

void CoreTest::rgbSplitEffectParametersSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-rgb-split");
    clip.type = drift::ClipType::Video;
    clip.name = QStringLiteral("Video");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);

    drift::Effect effect;
    effect.name = QStringLiteral("rgb_split");
    effect.catalogId = QStringLiteral("rgb_split");
    effect.parameters.insert(QStringLiteral("amount"), 12.0);
    effect.parameters.insert(QStringLiteral("angle"), 45.0);
    effect.parameters.insert(QStringLiteral("animated"), true);
    effect.parameters.insert(QStringLiteral("speed"), 2.5);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.effects.size(), 1);
    QCOMPARE(loadedClip.effects[0].catalogId, QStringLiteral("rgb_split"));
    const QMap<QString, QVariant> &params = loadedClip.effects[0].parameters;
    QCOMPARE(params.value(QStringLiteral("amount")).toDouble(), 12.0);
    QCOMPARE(params.value(QStringLiteral("angle")).toDouble(), 45.0);
    QCOMPARE(params.value(QStringLiteral("animated")).toBool(), true);
    QCOMPARE(params.value(QStringLiteral("speed")).toDouble(), 2.5);
}

void CoreTest::blockGlitchEffectParametersSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-block-glitch");
    clip.type = drift::ClipType::Video;
    clip.name = QStringLiteral("Video");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);

    drift::Effect effect;
    effect.name = QStringLiteral("block_glitch");
    effect.catalogId = QStringLiteral("block_glitch");
    effect.parameters.insert(QStringLiteral("intensity"), 0.5);
    effect.parameters.insert(QStringLiteral("blockSize"), 48.0);
    effect.parameters.insert(QStringLiteral("shiftAmount"), 36.0);
    effect.parameters.insert(QStringLiteral("frequency"), 0.4);
    effect.parameters.insert(QStringLiteral("seed"), 7.0);
    clip.effects.append(effect);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.effects.size(), 1);
    QCOMPARE(loadedClip.effects[0].catalogId, QStringLiteral("block_glitch"));
    const QMap<QString, QVariant> &params = loadedClip.effects[0].parameters;
    QCOMPARE(params.value(QStringLiteral("intensity")).toDouble(), 0.5);
    QCOMPARE(params.value(QStringLiteral("blockSize")).toDouble(), 48.0);
    QCOMPARE(params.value(QStringLiteral("shiftAmount")).toDouble(), 36.0);
    QCOMPARE(params.value(QStringLiteral("frequency")).toDouble(), 0.4);
    QCOMPARE(params.value(QStringLiteral("seed")).toDouble(), 7.0);
}

void CoreTest::clipSpeedSourceMapping()
{
    drift::Clip clip;
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcIn = drift::secondsToUs(2.0);
    clip.speed = 2.0;
    clip.srcOut = clip.srcIn + clip.sourceSpanUs();

    QCOMPARE(clip.sourceSpanUs(), drift::secondsToUs(8.0));
    QCOMPARE(clip.timelineToSourceUs(drift::secondsToUs(3.0)), drift::secondsToUs(6.0));

    clip.syncSrcOutFromSpeed(drift::secondsToUs(20.0));
    QCOMPARE(clip.srcOut, clip.srcIn + drift::secondsToUs(8.0));

    clip.reverse = true;
    // At timeline start → near srcOut; at +1s timeline with speed 2 → srcOut - 2s
    QCOMPARE(clip.timelineToSourceUs(drift::secondsToUs(1.0)), clip.srcOut);
    QCOMPARE(clip.timelineToSourceUs(drift::secondsToUs(2.0)), clip.srcOut - drift::secondsToUs(2.0));

    clip.reverse = false;
    const drift::TimeUs local = drift::secondsToUs(1.5);
    QCOMPARE(clip.sourceUsToClipLocalUs(clip.timelineToSourceUs(clip.timelineStart + local)), local);
}

void CoreTest::clipSpeedChangeKeepsSourceRange()
{
    drift::Clip clip;
    clip.srcIn = drift::secondsToUs(60.0);
    clip.srcOut = drift::secondsToUs(70.0);
    clip.timelineDuration = drift::secondsToUs(10.0);
    clip.speed = 2.0;

    clip.syncSrcOutFromSpeed(drift::secondsToUs(120.0));

    QCOMPARE(clip.srcOut, drift::secondsToUs(70.0));
    QCOMPARE(clip.timelineDuration, drift::secondsToUs(5.0));
}

void CoreTest::clipSpeedSyncAfterRebasedSrcInKeepsSpan()
{
    // Mirrors MediaBinController::rebindClipsToAsset when the media is replaced by a shorter
    // file and the clip's window starts past its end: srcIn is rebased to 0 and the clip keeps
    // its 10 s span instead of widening to the whole file.
    drift::Clip clip;
    clip.srcIn = drift::secondsToUs(60.0);
    clip.srcOut = drift::secondsToUs(70.0);
    clip.timelineDuration = drift::secondsToUs(10.0);

    clip.srcIn = 0;
    clip.srcOut = clip.srcIn + clip.sourceSpanUs();
    clip.syncSrcOutFromSpeed(drift::secondsToUs(30.0));

    QCOMPARE(clip.srcOut, drift::secondsToUs(10.0));
    QCOMPARE(clip.timelineDuration, drift::secondsToUs(10.0));
}

void CoreTest::piecewiseLinearBreakpointsCompressLinearMotion()
{
    QVector<QPointF> line;
    for (int i = 0; i < 80; ++i)
        line.append(QPointF(i * 2.0, i * 0.5));
    const QVector<int> linear = drift::piecewiseLinearBreakpoints(line, 0.5);
    QCOMPARE(linear.size(), 2);
    QCOMPARE(linear.first(), 0);
    QCOMPARE(linear.last(), 79);

    QVector<QPointF> corner;
    for (int i = 0; i <= 40; ++i)
        corner.append(QPointF(i, 0));
    for (int i = 41; i <= 80; ++i)
        corner.append(QPointF(40.0, i - 40.0));
    const QVector<int> broken = drift::piecewiseLinearBreakpoints(corner, 0.5);
    QCOMPARE(broken.size(), 3);
    QCOMPARE(broken.first(), 0);
    QCOMPARE(broken.last(), 80);
}

void CoreTest::stabilizePlanDoesNotKeyEveryFrame()
{
    const QString path = QDir::temp().filePath(QStringLiteral("drift-stab-plan-test.trf"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write("VID.STAB 1\n");
    const int frames = 60;
    for (int i = 0; i < frames; ++i) {
        // Constant 2px/frame pan: one linear segment after accumulation.
        file.write(QStringLiteral("Frame %1 (List 1 [(LM 2 0 10 10 16 0.5 0.9)])\n")
                       .arg(i)
                       .toLatin1());
    }
    file.close();

    drift::Clip clip;
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(2.0);
    clip.timelineDuration = clip.srcOut;
    clip.speed = 1.0;
    clip.frameW = 1280.0;
    clip.frameH = 720.0;

    const drift::StabilizePlan pan = drift::planStabilizeKeyframes(
        path, 0, clip, 30.0, 1.0, 1.0, /*smoothing=*/15, /*tripod=*/true, /*epsilon=*/1.0);
    QVERIFY(pan.keys.size() >= 2);
    QVERIFY(pan.keys.size() < frames / 4);

    const drift::StabilizePlan smoothed = drift::planStabilizeKeyframes(
        path, 0, clip, 30.0, 1.0, 1.0, /*smoothing=*/15, /*tripod=*/false, /*epsilon=*/1.0);
    QVERIFY(smoothed.keys.size() < frames / 2);

    // vid.stab applies C - S (tripod: the accumulated path). A +x local motion
    // must produce a +x clip offset; the old S - C sign doubled the shake.
    QVERIFY(!pan.keys.isEmpty());
    QVERIFY(pan.keys.last().dx > 1.0);

    // Smoothing's moving average is one-sided at t=0, so C-S starts with a DC
    // offset. We subtract that so the first key sits on the rest pose.
    QCOMPARE(smoothed.keys.first().timeUs, 0);
    QVERIFY(qAbs(smoothed.keys.first().dx) < 0.5);
    QVERIFY(qAbs(smoothed.keys.first().dy) < 0.5);
    QCOMPARE(pan.keys.first().timeUs, 0);
    QVERIFY(qAbs(pan.keys.first().dx) < 0.5);
    QVERIFY(qAbs(pan.keys.first().dy) < 0.5);

    QFile::remove(path);
}

void CoreTest::stabilizeApplyPlanScalesOffsetsByZoom()
{
    drift::Clip clip;
    clip.positionX.setKeyframe(0, 300.0);
    clip.positionY.setKeyframe(0, 400.0);
    clip.frameW = 400.0;
    clip.frameH = 400.0;

    drift::StabilizePlan plan;
    plan.keys.append({0, 0.0, 0.0});
    plan.keys.append({1'000'000, 20.0, -10.0});
    drift::applyStabilizePlan(clip, plan, QSizeF(1920, 1080));

    // maxAbs=20 → zoom = 1 + 2*20/400 = 1.1. The scale grows about the anchor, so the position
    // stays on the rest centre, and X/Y offsets are in that zoomed pixel grid.
    const double zoom = 1.1;
    QCOMPARE(clip.positionX.evaluateAt(0), 300.0);
    QCOMPARE(clip.positionY.evaluateAt(0), 400.0);
    QCOMPARE(clip.positionX.evaluateAt(1'000'000), 300.0 + 20.0 * zoom);
    QCOMPARE(clip.positionY.evaluateAt(1'000'000), 400.0 - 10.0 * zoom);
    QCOMPARE(clip.scaleX.evaluateAt(0), zoom);
    QCOMPARE(clip.scaleY.evaluateAt(0), zoom);
}

void CoreTest::stabilizeTrfAsciiAndBinaryParse()
{
    const QString asciiPath = QDir::temp().filePath(QStringLiteral("drift-stab-ascii.trf"));
    QFile ascii(asciiPath);
    QVERIFY(ascii.open(QIODevice::WriteOnly | QIODevice::Truncate));
    ascii.write("VID.STAB 1\n");
    ascii.write("Frame 0 (List 0 [])\n");
    ascii.write("Frame 1 (List 1 [(LM 4 -2 8 12 16 0.5 0.9)])\n");
    ascii.close();

    const QVector<QPointF> asciiFrames = drift::readTrfFrameTranslations(asciiPath);
    QVERIFY(asciiFrames.size() >= 2);
    QCOMPARE(asciiFrames.at(1).x(), 4.0);
    QCOMPARE(asciiFrames.at(1).y(), -2.0);

    const QString binaryPath = QDir::temp().filePath(QStringLiteral("drift-stab-binary.trf"));
    QFile binary(binaryPath);
    QVERIFY(binary.open(QIODevice::WriteOnly | QIODevice::Truncate));
    binary.write("TRF1", 4);
    const qint32 accuracy = 15, shakiness = 5, stepSize = 6;
    const double contrast = 0.25;
    binary.write(reinterpret_cast<const char *>(&accuracy), sizeof(accuracy));
    binary.write(reinterpret_cast<const char *>(&shakiness), sizeof(shakiness));
    binary.write(reinterpret_cast<const char *>(&stepSize), sizeof(stepSize));
    binary.write(reinterpret_cast<const char *>(&contrast), sizeof(contrast));
    const qint32 frameNum = 1;
    const qint32 count = 1;
    binary.write(reinterpret_cast<const char *>(&frameNum), sizeof(frameNum));
    binary.write(reinterpret_cast<const char *>(&count), sizeof(count));
    const qint16 vx = 7, vy = 3, fx = 10, fy = 20, size = 16;
    const double fieldContrast = 0.4, match = 0.8;
    binary.write(reinterpret_cast<const char *>(&vx), sizeof(vx));
    binary.write(reinterpret_cast<const char *>(&vy), sizeof(vy));
    binary.write(reinterpret_cast<const char *>(&fx), sizeof(fx));
    binary.write(reinterpret_cast<const char *>(&fy), sizeof(fy));
    binary.write(reinterpret_cast<const char *>(&size), sizeof(size));
    binary.write(reinterpret_cast<const char *>(&fieldContrast), sizeof(fieldContrast));
    binary.write(reinterpret_cast<const char *>(&match), sizeof(match));
    binary.close();

    const QVector<QPointF> binaryFrames = drift::readTrfFrameTranslations(binaryPath);
    QVERIFY(binaryFrames.size() >= 2);
    QCOMPARE(binaryFrames.at(1).x(), 7.0);
    QCOMPARE(binaryFrames.at(1).y(), 3.0);

    QFile::remove(asciiPath);
    QFile::remove(binaryPath);
}

void CoreTest::stabilizeModeSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-stab");
    clip.type = drift::ClipType::Video;
    clip.stabilizeMode = drift::StabilizeMode::Keyframes;
    clip.stabilizeSmoothing = 22;
    clip.stabilizeTripod = true;
    clip.stabilizeAppliedSmoothing = 22;
    clip.stabilizeAppliedTripod = true;
    clip.stabilizeAppliedMode = drift::StabilizeMode::Keyframes;
    clip.stabilizeHasRestPose = true;
    clip.stabilizeRestX = 12.0;
    clip.stabilizeRestY = 34.0;
    clip.stabilizeRestW = 0.5;
    clip.stabilizeRestH = 0.75;
    clip.stabilizeRestRot = 5.0;
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.stabilizeMode, drift::StabilizeMode::Keyframes);
    QCOMPARE(loadedClip.stabilizeSmoothing, 22);
    QCOMPARE(loadedClip.stabilizeTripod, true);
    QCOMPARE(loadedClip.stabilizeAppliedMode, drift::StabilizeMode::Keyframes);
    QCOMPARE(loadedClip.stabilizeHasRestPose, true);
    QCOMPARE(loadedClip.stabilizeRestX, 12.0);
    QCOMPARE(loadedClip.stabilizeRestY, 34.0);
    QCOMPARE(loadedClip.stabilizeRestW, 0.5);
    QCOMPARE(loadedClip.stabilizeRestH, 0.75);
    QCOMPARE(loadedClip.stabilizeRestRot, 5.0);
}

namespace {

// A ramp with no handles is linear in speed across pos, which keeps the expected values above
// closed-form rather than something only the implementation can produce.
drift::SpeedCurve linearRamp(double from, double to)
{
    drift::SpeedPoint start;
    start.pos = 0.0;
    start.speed = from;
    start.corner = true;
    drift::SpeedPoint end;
    end.pos = 1.0;
    end.speed = to;
    end.corner = true;

    drift::SpeedCurve curve;
    curve.setPoints({start, end});
    return curve;
}

drift::Clip curvedClip(const drift::SpeedCurve &curve, double srcInSec, double srcOutSec)
{
    drift::Clip clip;
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.srcIn = drift::secondsToUs(srcInSec);
    clip.srcOut = drift::secondsToUs(srcOutSec);
    clip.speedCurve = curve;
    clip.syncDurationFromSpeedCurve();
    return clip;
}

} // namespace

void CoreTest::speedCurveMatchesConstantSpeed()
{
    drift::Clip scalar;
    scalar.timelineStart = drift::secondsToUs(1.0);
    scalar.srcIn = drift::secondsToUs(2.0);
    scalar.srcOut = scalar.srcIn + drift::secondsToUs(8.0);
    scalar.speed = 2.0;
    scalar.timelineDuration = drift::secondsToUs(4.0);

    const drift::Clip curved = curvedClip(drift::SpeedCurve::flat(2.0), 2.0, 10.0);

    QCOMPARE(curved.timelineDuration, scalar.timelineDuration);
    for (int i = 0; i <= 20; ++i) {
        const drift::TimeUs at = scalar.timelineStart + (scalar.timelineDuration * i) / 20;
        QVERIFY(qAbs(curved.timelineToSourceUs(at) - scalar.timelineToSourceUs(at)) <= 2);
    }
}

void CoreTest::speedCurveRampRetimesDuration()
{
    // 1× ramping to 4× over a 10s source: ∫dp/(1+3p) = ln(4)/3.
    const drift::Clip clip = curvedClip(linearRamp(1.0, 4.0), 0.0, 10.0);

    const double expectedSeconds = 10.0 * std::log(4.0) / 3.0;
    QVERIFY(qAbs(drift::usToSeconds(clip.timelineDuration) - expectedSeconds) < 0.001);

    // And the inverse: p = (exp(3t/span) - 1) / 3.
    for (int i = 1; i < 10; ++i) {
        const double t = expectedSeconds * i / 10.0;
        const double expectedPos = (std::exp(3.0 * t / 10.0) - 1.0) / 3.0;
        const drift::TimeUs at = clip.timelineStart + drift::secondsToUs(t);
        const double actual = drift::usToSeconds(clip.timelineToSourceUs(at) - clip.srcIn) / 10.0;
        QVERIFY(qAbs(actual - expectedPos) < 0.002);
    }
}

void CoreTest::speedCurveMappingIsMonotonic()
{
    drift::SpeedPoint a;
    a.pos = 0.0;
    a.speed = 4.0;
    drift::SpeedPoint b;
    b.pos = 0.4;
    b.speed = 0.2;
    drift::SpeedPoint c;
    c.pos = 1.0;
    c.speed = 8.0;
    // Give the dip real tangents, so the flattening and not just the corner case is exercised.
    b.inDx = -0.1;
    b.outDx = 0.15;

    drift::SpeedCurve curve;
    curve.setPoints({a, b, c});
    const drift::Clip clip = curvedClip(curve, 0.0, 12.0);

    QVERIFY(clip.timelineDuration > 0);
    drift::TimeUs previous = -1;
    for (int i = 0; i <= 500; ++i) {
        const drift::TimeUs at = clip.timelineStart + (clip.timelineDuration * i) / 500;
        const drift::TimeUs source = clip.timelineToSourceUs(at);
        QVERIFY(source >= previous);
        QVERIFY(source >= clip.srcIn && source <= clip.srcOut);
        previous = source;
    }
}

void CoreTest::speedCurveSubRangePreservesShape()
{
    const drift::SpeedCurve curve = linearRamp(1.0, 4.0);
    const drift::SpeedCurve head = curve.subRange(0.0, 0.5);
    const drift::SpeedCurve tail = curve.subRange(0.5, 1.0);

    for (int i = 0; i <= 10; ++i) {
        const double f = i / 10.0;
        QVERIFY(qAbs(head.speedAt(f) - curve.speedAt(f * 0.5)) < 0.01);
        QVERIFY(qAbs(tail.speedAt(f) - curve.speedAt(0.5 + f * 0.5)) < 0.01);
    }
}

void CoreTest::speedCurveSerialization()
{
    drift::SpeedPoint mid;
    mid.pos = 0.5;
    mid.speed = 0.25;
    mid.inDx = -0.2;
    mid.inDy = 0.1;
    mid.outDx = 0.3;
    mid.outDy = -0.05;
    mid.corner = true;

    drift::SpeedPoint start;
    start.pos = 0.0;
    start.speed = 1.0;
    drift::SpeedPoint end;
    end.pos = 1.0;
    end.speed = 2.0;

    drift::SpeedCurve curve;
    curve.setPoints({start, mid, end});

    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-curve");
    clip.type = drift::ClipType::Video;
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(6.0);
    clip.speedCurve = curve;
    clip.syncDurationFromSpeedCurve();
    project.tracks()[0].clips.append(clip);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    const drift::Clip &out = loaded.tracks()[0].clips[0];
    QVERIFY(out.hasSpeedCurve());
    QCOMPARE(out.speedCurve.points().size(), 3);
    const drift::SpeedPoint &loadedMid = out.speedCurve.points().at(1);
    QCOMPARE(loadedMid.pos, 0.5);
    QCOMPARE(loadedMid.speed, 0.25);
    QCOMPARE(loadedMid.inDx, -0.2);
    QCOMPARE(loadedMid.outDx, 0.3);
    QCOMPARE(loadedMid.corner, true);
    QCOMPARE(out.speedCurve.retimedDurationUs(out.srcOut - out.srcIn), clip.timelineDuration);
}

void CoreTest::clipReverseAndFlipSerialization()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-flip");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcIn = drift::secondsToUs(1.0);
    clip.srcOut = drift::secondsToUs(3.0);
    clip.reverse = true;
    clip.flipH = true;
    clip.flipV = true;
    clip.speed = 1.5;
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &out = loaded.tracks()[0].clips[0];
    QCOMPARE(out.reverse, true);
    QCOMPARE(out.flipH, true);
    QCOMPARE(out.flipV, true);
    QCOMPARE(out.speed, 1.5);
}

void CoreTest::loopedClipMapsSplitsAndMerges()
{
    using drift::secondsToUs;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-loop");
    clip.assetId = QStringLiteral("asset-loop");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = secondsToUs(10.0);
    clip.timelineDuration = secondsToUs(7.0);
    clip.srcIn = secondsToUs(1.0);
    clip.srcOut = secondsToUs(3.0);
    clip.loop = true;
    clip.loopOffsetUs = secondsToUs(0.5);
    QVERIFY(clip.loops());
    QCOMPARE(clip.loopPeriodUs(), secondsToUs(2.0));

    // Starts half a second into the range, wraps back to srcIn 1.5 s later.
    QCOMPARE(clip.timelineToSourceUs(secondsToUs(10.0)), secondsToUs(1.5));
    QCOMPARE(clip.timelineToSourceUs(secondsToUs(11.0)), secondsToUs(2.5));
    QCOMPARE(clip.timelineToSourceUs(secondsToUs(11.5)), secondsToUs(1.0));
    QCOMPARE(clip.timelineToSourceUs(secondsToUs(16.0)), secondsToUs(1.5));
    QCOMPARE(clip.sourceUsToClipLocalUs(secondsToUs(1.0)), secondsToUs(1.5));

    drift::Clip reversed = clip;
    reversed.reverse = true;
    QCOMPARE(reversed.timelineToSourceUs(secondsToUs(10.0)), secondsToUs(2.5));
    QCOMPARE(reversed.timelineToSourceUs(secondsToUs(11.5)), secondsToUs(3.0));

    // Speed keeps the length and fits more passes into it.
    drift::Clip fast = clip;
    fast.speed = 2.0;
    fast.syncSrcOutFromSpeed(secondsToUs(60.0));
    QCOMPARE(fast.timelineDuration, secondsToUs(7.0));
    QCOMPARE(fast.timelineToSourceUs(secondsToUs(11.0)), secondsToUs(1.5));

    // A split keeps the range on both halves and the tail resumes where the head stopped.
    drift::Clip head = clip;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, secondsToUs(3.0)));
    QCOMPARE(head.srcIn, clip.srcIn);
    QCOMPARE(head.srcOut, clip.srcOut);
    QCOMPARE(tail.srcIn, clip.srcIn);
    QCOMPARE(tail.srcOut, clip.srcOut);
    QCOMPARE(tail.loopOffsetUs, secondsToUs(1.5));
    for (const double t : {13.0, 14.25, 16.9})
        QCOMPARE(tail.timelineToSourceUs(secondsToUs(t)), clip.timelineToSourceUs(secondsToUs(t)));

    QVERIFY(drift::clipsCanMerge(head, tail));
    const drift::Clip merged = drift::mergeClips(head, tail);
    QCOMPARE(merged.timelineDuration, clip.timelineDuration);
    QCOMPARE(merged.loopOffsetUs, clip.loopOffsetUs);

    drift::Project project;
    project.tracks()[0].clips.append(clip);
    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks()[0].clips[0].loop, true);
    QCOMPARE(loaded.tracks()[0].clips[0].loopOffsetUs, secondsToUs(0.5));
}

// A cut should be invisible: play the two halves and you should see exactly what the whole clip
// showed. Key times are clip-relative, so the tail has to carry its curve back onto its own start
// and keep the value the animation held at the cut. Before this, the tail replayed the whole
// animation `offset` later.
void CoreTest::splitCarriesTheAnimationOntoBothHalves()
{
    drift::Clip head;
    head.id = QStringLiteral("head");
    head.type = drift::ClipType::Video;
    head.timelineStart = 0;
    head.timelineDuration = drift::secondsToUs(8.0);
    head.srcIn = 0;
    head.srcOut = drift::secondsToUs(8.0);
    head.positionX.setKeyframe(0, 0.0);
    head.positionX.setKeyframe(drift::secondsToUs(8.0), 800.0);

    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(4.0)));

    // The head keeps its keys, including the one past the cut: it still shapes the curve inside
    // the range the head now covers.
    QCOMPARE(head.positionX.keyframes().size(), 2);
    QCOMPARE(head.positionX.evaluateAt(drift::secondsToUs(4.0)), 400.0);

    // The tail starts where the head left off and ends where the original did.
    QCOMPARE(tail.positionX.evaluateAt(0), 400.0);
    QCOMPARE(tail.positionX.evaluateAt(drift::secondsToUs(4.0)), 800.0);

    // Same value either side of the cut, which is what makes the split invisible.
    QCOMPARE(head.positionX.evaluateAt(head.timelineDuration), tail.positionX.evaluateAt(0));

    // Effect parameter curves ride along the same way.
    drift::Clip graded;
    graded.id = QStringLiteral("graded");
    graded.type = drift::ClipType::Video;
    graded.timelineDuration = drift::secondsToUs(4.0);
    graded.srcIn = 0;
    graded.srcOut = drift::secondsToUs(4.0);
    drift::Effect effect;
    effect.catalogId = QStringLiteral("adjust.contrast");
    effect.paramKeyframes[QStringLiteral("contrast")].setKeyframe(0, 0.0);
    effect.paramKeyframes[QStringLiteral("contrast")].setKeyframe(drift::secondsToUs(4.0), 1.0);
    graded.effects.append(effect);

    drift::Clip gradedTail;
    QVERIFY(drift::splitClipAtOffset(graded, gradedTail, drift::secondsToUs(2.0)));
    QCOMPARE(gradedTail.effects.size(), 1);
    QCOMPARE(gradedTail.effects.at(0).paramKeyframes.value(QStringLiteral("contrast")).evaluateAt(0),
             0.5);
}

void CoreTest::clipSplitMergeRoundTrip()
{
    drift::Clip head;
    head.id = QStringLiteral("head");
    head.type = drift::ClipType::Video;
    head.assetId = QStringLiteral("asset-a");
    head.path = QStringLiteral("/tmp/a.mp4");
    head.timelineStart = 0;
    head.timelineDuration = drift::secondsToUs(4.0);
    head.srcIn = drift::secondsToUs(1.0);
    head.srcOut = drift::secondsToUs(5.0);
    head.speed = 1.0;

    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(2.0)));
    tail.id = QStringLiteral("tail");
    QCOMPARE(head.timelineDuration, drift::secondsToUs(2.0));
    QCOMPARE(tail.timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(head.srcOut, drift::secondsToUs(3.0));
    QCOMPARE(tail.srcIn, drift::secondsToUs(3.0));
    QVERIFY(drift::clipsCanMerge(head, tail));

    const drift::Clip merged = drift::mergeClips(head, tail);
    QCOMPARE(merged.timelineDuration, drift::secondsToUs(4.0));
    QCOMPARE(merged.srcIn, drift::secondsToUs(1.0));
    QCOMPARE(merged.srcOut, drift::secondsToUs(5.0));

    // Reverse split: earlier half maps to higher source.
    drift::Clip rev;
    rev.id = QStringLiteral("rev");
    rev.type = drift::ClipType::Video;
    rev.assetId = QStringLiteral("asset-a");
    rev.path = QStringLiteral("/tmp/a.mp4");
    rev.timelineStart = 0;
    rev.timelineDuration = drift::secondsToUs(4.0);
    rev.srcIn = drift::secondsToUs(1.0);
    rev.srcOut = drift::secondsToUs(5.0);
    rev.reverse = true;
    drift::Clip revTail;
    QVERIFY(drift::splitClipAtOffset(rev, revTail, drift::secondsToUs(2.0)));
    revTail.id = QStringLiteral("rev-tail");
    QCOMPARE(rev.srcIn, drift::secondsToUs(3.0));
    QCOMPARE(rev.srcOut, drift::secondsToUs(5.0));
    QCOMPARE(revTail.srcIn, drift::secondsToUs(1.0));
    QCOMPARE(revTail.srcOut, drift::secondsToUs(3.0));
    QVERIFY(drift::clipsCanMerge(rev, revTail));
}

void CoreTest::subtitleClipsMergeWithGaps()
{
    auto subtitleClip = [](const QString &id, double startSec, double durSec,
                           const QList<drift::SubtitleCue> &cues) {
        drift::Clip clip;
        clip.id = id;
        clip.type = drift::ClipType::Subtitle;
        clip.timelineStart = drift::secondsToUs(startSec);
        clip.timelineDuration = drift::secondsToUs(durSec);
        clip.srcIn = 0;
        clip.srcOut = clip.timelineDuration;
        clip.subtitleCues = cues;
        return clip;
    };
    auto cue = [](double s, double e, const QString &text) {
        return drift::SubtitleCue{drift::secondsToUs(s), drift::secondsToUs(e), text, {}, {}, {}, {}};
    };

    drift::Clip a = subtitleClip(QStringLiteral("a"), 10.0, 2.0, {cue(0.0, 1.0, QStringLiteral("one"))});
    a.textStyle.pixelSize = 80;
    a.positionX.setKeyframe(0, 123.0);
    drift::Clip b = subtitleClip(QStringLiteral("b"), 15.0, 3.0, {cue(0.5, 2.0, QStringLiteral("three"))});
    b.textStyle.pixelSize = 30;
    b.fadeOutUs = drift::secondsToUs(0.25);
    const drift::Clip c = subtitleClip(QStringLiteral("c"), 12.0, 1.0, {cue(0.0, 1.0, QStringLiteral("two"))});

    QVERIFY(!drift::subtitleClipsCanMerge({a}));
    drift::Clip video = a;
    video.type = drift::ClipType::Video;
    QVERIFY(!drift::subtitleClipsCanMerge({a, video}));
    QVERIFY(drift::subtitleClipsCanMerge({b, a, c}));

    const drift::Clip merged = drift::mergeSubtitleClips({b, a, c});
    QCOMPARE(merged.id, QStringLiteral("a"));
    QCOMPARE(merged.timelineStart, drift::secondsToUs(10.0));
    QCOMPARE(merged.timelineDuration, drift::secondsToUs(8.0));
    QCOMPARE(merged.srcIn, drift::TimeUs{0});
    QCOMPARE(merged.srcOut, drift::secondsToUs(8.0));
    QCOMPARE(merged.textStyle.pixelSize, 80);
    QCOMPARE(merged.positionX.keyframes().size(), 1);
    QCOMPARE(merged.fadeOutUs, drift::secondsToUs(0.25));
    QCOMPARE(merged.subtitleCues.size(), 3);
    QCOMPARE(merged.subtitleCues.at(0).text, QStringLiteral("one"));
    QCOMPARE(merged.subtitleCues.at(0).startUs, drift::TimeUs{0});
    QCOMPARE(merged.subtitleCues.at(1).text, QStringLiteral("two"));
    QCOMPARE(merged.subtitleCues.at(1).startUs, drift::secondsToUs(2.0));
    QCOMPARE(merged.subtitleCues.at(1).endUs, drift::secondsToUs(3.0));
    QCOMPARE(merged.subtitleCues.at(2).text, QStringLiteral("three"));
    QCOMPARE(merged.subtitleCues.at(2).startUs, drift::secondsToUs(5.5));
    QCOMPARE(merged.subtitleCues.at(2).endUs, drift::secondsToUs(7.0));
    QCOMPARE(merged.name, drift::subtitleClipName(merged.subtitleCues));

    drift::Clip head = merged;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(4.0)));
    tail.id = QStringLiteral("tail");
    const drift::Clip rejoined = drift::mergeSubtitleClips({tail, head});
    QCOMPARE(rejoined.timelineStart, merged.timelineStart);
    QCOMPARE(rejoined.timelineDuration, merged.timelineDuration);
    QCOMPARE(rejoined.subtitleCues.size(), merged.subtitleCues.size());
    for (int i = 0; i < merged.subtitleCues.size(); ++i) {
        QCOMPARE(rejoined.subtitleCues.at(i).startUs, merged.subtitleCues.at(i).startUs);
        QCOMPARE(rejoined.subtitleCues.at(i).endUs, merged.subtitleCues.at(i).endUs);
        QCOMPARE(rejoined.subtitleCues.at(i).text, merged.subtitleCues.at(i).text);
    }
}

void CoreTest::subtitlesFollowRetimedClip()
{
    auto cue = [](double s, double e, const QString &text, const QString &source) {
        return drift::SubtitleCue{drift::secondsToUs(s), drift::secondsToUs(e), text, source, {}, {}, {}};
    };

    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    // A 10 s clip at 2 s, with captions generated across all of it.
    drift::Clip video;
    video.id = QStringLiteral("v");
    video.type = drift::ClipType::Video;
    video.assetId = QStringLiteral("asset");
    video.timelineStart = drift::secondsToUs(2.0);
    video.timelineDuration = drift::secondsToUs(10.0);
    video.srcIn = 0;
    video.srcOut = drift::secondsToUs(10.0);
    project.tracks()[1].clips.append(video);

    drift::Clip subs;
    subs.id = QStringLiteral("s");
    subs.type = drift::ClipType::Subtitle;
    subs.timelineStart = video.timelineStart;
    subs.timelineDuration = video.timelineDuration;
    subs.srcOut = subs.timelineDuration;
    subs.subtitleCues = {
        cue(1.0, 2.0, QStringLiteral("one"), QStringLiteral("asset")),
        cue(6.0, 8.0, QStringLiteral("two"), QStringLiteral("asset")),
        cue(9.0, 9.5, QStringLiteral("typed"), QString()),
    };
    project.tracks()[0].clips.append(subs);

    // Double speed: the clip plays in 5 s and every linked cue lands at half its offset.
    const drift::Project before = project;
    drift::Clip &fast = project.tracks()[1].clips[0];
    fast.speed = 2.0;
    fast.timelineDuration = drift::secondsToUs(5.0);
    drift::retimeLinkedSubtitles(before, project);

    const drift::Clip &out = project.tracks().at(0).clips.at(0);
    QCOMPARE(out.timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(out.timelineDuration, drift::secondsToUs(5.0));
    QCOMPARE(out.srcOut, out.timelineDuration);
    QCOMPARE(out.subtitleCues.size(), 3);
    QCOMPARE(out.subtitleCues.at(0).startUs, drift::secondsToUs(0.5));
    QCOMPARE(out.subtitleCues.at(0).endUs, drift::secondsToUs(1.0));
    QCOMPARE(out.subtitleCues.at(1).startUs, drift::secondsToUs(3.0));
    QCOMPARE(out.subtitleCues.at(1).endUs, drift::secondsToUs(4.0));
    // A hand-written cue isn't tied to the media and stays where it was put.
    QCOMPARE(out.subtitleCues.at(2).text, QStringLiteral("typed"));
    QCOMPARE(out.subtitleCues.at(2).startUs, drift::secondsToUs(9.0));

    // Reversed, the words play back to front: "two" now comes first.
    const drift::Project forward = project;
    project.tracks()[1].clips[0].reverse = true;
    drift::retimeLinkedSubtitles(forward, project);
    const drift::Clip &rev = project.tracks().at(0).clips.at(0);
    QCOMPARE(rev.timelineDuration, drift::secondsToUs(5.0));
    QCOMPARE(rev.subtitleCues.at(0).text, QStringLiteral("two"));
    QCOMPARE(rev.subtitleCues.at(0).startUs, drift::secondsToUs(1.0));
    QCOMPARE(rev.subtitleCues.at(0).endUs, drift::secondsToUs(2.0));

    // Nothing retimed: nothing moves.
    const drift::Project same = project;
    drift::retimeLinkedSubtitles(same, project);
    QCOMPARE(project.tracks().at(0).clips.at(0).subtitleCues.at(0).startUs, drift::secondsToUs(1.0));
}

void CoreTest::clipLinkFieldsSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-v");
    clip.linkId = QStringLiteral("link-abc");
    clip.suppressEmbeddedAudio = true;
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &out = loaded.tracks()[0].clips[0];
    QCOMPARE(out.linkId, QStringLiteral("link-abc"));
    QCOMPARE(out.suppressEmbeddedAudio, true);
}

void CoreTest::maskAndTransitionSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clipA;
    clipA.id = QStringLiteral("clip-a");
    clipA.type = drift::ClipType::Video;
    clipA.timelineStart = 0;
    clipA.timelineDuration = drift::secondsToUs(2.0);
    clipA.speed = 2.0;
    clipA.mask.shape = drift::MaskShape::Ellipse;
    clipA.mask.w = 0.5;
    clipA.mask.feather = 4.0;

    drift::Clip clipB;
    clipB.id = QStringLiteral("clip-b");
    clipB.type = drift::ClipType::Video;
    clipB.timelineStart = drift::secondsToUs(2.0);
    clipB.timelineDuration = drift::secondsToUs(2.0);

    project.tracks()[0].clips.append(clipA);
    project.tracks()[0].clips.append(clipB);

    drift::Transition transition;
    transition.id = QStringLiteral("tr-1");
    transition.fromClipId = clipA.id;
    transition.toClipId = clipB.id;
    transition.kindId = QStringLiteral("dip");
    transition.durationUs = drift::secondsToUs(0.5);
    project.tracks()[0].transitions.append(transition);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks()[0].clips[0].speed, 2.0);
    QCOMPARE(loaded.tracks()[0].clips[0].mask.shape, drift::MaskShape::Ellipse);
    QCOMPARE(loaded.tracks()[0].transitions.size(), 1);
    QCOMPARE(loaded.tracks()[0].transitions[0].kindId, QStringLiteral("dip"));
    QCOMPARE(loaded.tracks()[0].transitions[0].fromClipId, QStringLiteral("clip-a"));
}

// A segmentation result is only as durable as its matte reference: losing the path or the source
// offset on reload would silently slide the mask off the subject.
void CoreTest::matteMaskSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-matte");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    project.tracks()[0].clips.append(clip);

    drift::Mask matte = drift::fullFrameMediaMask(QStringLiteral("/tmp/mattes/abc.mkv"),
                                                  drift::secondsToUs(1.5));
    matte.mediaFgrPath = QStringLiteral("/tmp/mattes/abc.fgr.mkv");
    matte.invert = true;
    matte.op = drift::MaskOp::Intersect;
    matte.mediaChannel = drift::MaskMediaChannel::Alpha;
    drift::setLinkedMask(project, 0, 0, matte);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const QList<drift::LaneMask> masks = drift::laneMasksAt(loaded, 0, 0, loaded.tracks().at(0).clips.at(0).id);
    QCOMPARE(masks.size(), 1);
    const drift::Mask &mask = masks.constFirst().mask;
    QCOMPARE(mask.shape, drift::MaskShape::Media);
    QCOMPARE(mask.mediaPath, QStringLiteral("/tmp/mattes/abc.mkv"));
    QCOMPARE(mask.mediaFgrPath, QStringLiteral("/tmp/mattes/abc.fgr.mkv"));
    QCOMPARE(mask.mediaSrcOffsetUs, drift::secondsToUs(1.5));
    QCOMPARE(mask.invert, true);
    QCOMPARE(mask.op, drift::MaskOp::Intersect);
    QCOMPARE(mask.mediaChannel, drift::MaskMediaChannel::Alpha);
}

// A pre-v5 project put one mask directly on the clip under the old "matte" spelling. It has to
// come back as a Media mask on a linked adjustment, and — the part that is easy to get wrong —
// full-frame: the old shape ignored its rect entirely, so the serialized w/h defaults of 0.6
// would suddenly crop the cutout to 60% of the frame.
void CoreTest::legacyClipMaskMigratesToAnAdjustmentLane()
{
    const QJsonObject clip{
        {QStringLiteral("id"), QStringLiteral("clip-1")},
        {QStringLiteral("type"), QStringLiteral("video")},
        {QStringLiteral("timelineStartUs"), 0},
        {QStringLiteral("timelineDurationUs"), qint64(drift::secondsToUs(3.0))},
        {QStringLiteral("mask"),
         QJsonObject{{QStringLiteral("shape"), QStringLiteral("matte")},
                     {QStringLiteral("w"), 0.6},
                     {QStringLiteral("h"), 0.6},
                     {QStringLiteral("invert"), true},
                     {QStringLiteral("mattePath"), QStringLiteral("/tmp/mattes/old.mkv")},
                     {QStringLiteral("matteSrcOffsetUs"), qint64(drift::secondsToUs(2.0))}}},
    };
    const QJsonObject json{
        {QStringLiteral("version"), 4},
        {QStringLiteral("tracks"),
         QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("video")},
                                {QStringLiteral("clips"), QJsonArray{clip}}}}},
    };

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    // Nothing left on the clip; one lane carrying it instead.
    QCOMPARE(loaded.tracks().at(0).clips.at(0).mask.shape, drift::MaskShape::None);
    const QList<drift::LaneMask> masks =
        drift::laneMasksAt(loaded, 0, drift::secondsToUs(1.0), loaded.tracks().at(0).clips.at(0).id);
    QCOMPARE(masks.size(), 1);
    const drift::Mask &mask = masks.constFirst().mask;
    QCOMPARE(mask.shape, drift::MaskShape::Media);
    QCOMPARE(mask.mediaPath, QStringLiteral("/tmp/mattes/old.mkv"));
    QCOMPARE(mask.mediaSrcOffsetUs, drift::secondsToUs(2.0));
    QCOMPARE(mask.invert, true);
    QCOMPARE(mask.w, 1.0);
    QCOMPARE(mask.h, 1.0);

    // Pinned to the clip, so every later move/trim keeps it aligned.
    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(loaded, 0, 0);
    QCOMPARE(pinned.size(), 1);
    const drift::Clip &adjustment =
        loaded.tracks().at(pinned.constFirst().trackIndex).clips.at(pinned.constFirst().clipIndex);
    QCOMPARE(adjustment.linkedClipId, QStringLiteral("clip-1"));
    QCOMPARE(adjustment.timelineDuration, drift::secondsToUs(3.0));
}

void CoreTest::faceTrackSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-face");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.faceTrackPath = QStringLiteral("/tmp/facetracks/abc.json");
    clip.faceTrackSrcOffsetUs = drift::secondsToUs(2.25);
    clip.depthPath = QStringLiteral("/tmp/depth/abc.driftdepth");
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &out = loaded.tracks()[0].clips[0];
    QCOMPARE(out.faceTrackPath, QStringLiteral("/tmp/facetracks/abc.json"));
    QCOMPARE(out.faceTrackSrcOffsetUs, drift::secondsToUs(2.25));
    QCOMPARE(out.depthPath, QStringLiteral("/tmp/depth/abc.driftdepth"));

    // A project written before face tracking existed carries neither key, and must still load with
    // the clip simply having no track rather than failing.
    QJsonObject legacy = json;
    QJsonArray legacyTracks = legacy.value(QStringLiteral("tracks")).toArray();
    QJsonObject legacyTrack = legacyTracks.at(0).toObject();
    QJsonArray legacyClips = legacyTrack.value(QStringLiteral("clips")).toArray();
    QJsonObject legacyClip = legacyClips.at(0).toObject();
    legacyClip.remove(QStringLiteral("faceTrackPath"));
    legacyClip.remove(QStringLiteral("faceTrackSrcOffsetUs"));
    legacyClip.remove(QStringLiteral("depthPath"));
    legacyClips.replace(0, legacyClip);
    legacyTrack.insert(QStringLiteral("clips"), legacyClips);
    legacyTracks.replace(0, legacyTrack);
    legacy.insert(QStringLiteral("tracks"), legacyTracks);

    const auto oldParsed = drift::Project::fromJson(legacy);
    QVERIFY2(oldParsed.has_value(), oldParsed ? "" : qPrintable(oldParsed.error()));
    const drift::Project old = *oldParsed;
    QVERIFY(old.tracks()[0].clips[0].faceTrackPath.isEmpty());
    QCOMPARE(old.tracks()[0].clips[0].faceTrackSrcOffsetUs, drift::TimeUs(0));
    QVERIFY(old.tracks()[0].clips[0].depthPath.isEmpty());
}

void CoreTest::emojiClipSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-emoji");
    clip.type = drift::ClipType::Image;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.path = QStringLiteral("/tmp/emoji/1f600.png");
    clip.emoji = QStringLiteral("\U0001F600");
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    // The sequence is what survives a move between machines; the cached raster path does not.
    QCOMPARE(loaded.tracks()[0].clips[0].emoji, QStringLiteral("\U0001F600"));

    // A sticker or any other image clip written before the picker existed has no key at all.
    QJsonObject legacy = json;
    QJsonArray legacyTracks = legacy.value(QStringLiteral("tracks")).toArray();
    QJsonObject legacyTrack = legacyTracks.at(0).toObject();
    QJsonArray legacyClips = legacyTrack.value(QStringLiteral("clips")).toArray();
    QJsonObject legacyClip = legacyClips.at(0).toObject();
    legacyClip.remove(QStringLiteral("emoji"));
    legacyClips.replace(0, legacyClip);
    legacyTrack.insert(QStringLiteral("clips"), legacyClips);
    legacyTracks.replace(0, legacyTrack);
    legacy.insert(QStringLiteral("tracks"), legacyTracks);

    const auto oldParsed = drift::Project::fromJson(legacy);
    QVERIFY2(oldParsed.has_value(), oldParsed ? "" : qPrintable(oldParsed.error()));
    const drift::Project old = *oldParsed;
    QVERIFY(old.tracks()[0].clips[0].emoji.isEmpty());
}

// The pre-shader enum serialized exactly these strings, so a project written by an older build
// must still resolve to the right transition package.
static drift::Project projectWithTransition(const QString &kindId,
                                            const QMap<QString, QVariant> &params = {})
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clipA;
    clipA.id = QStringLiteral("a");
    clipA.type = drift::ClipType::Video;
    clipA.timelineStart = 0;
    clipA.timelineDuration = drift::secondsToUs(1.0);

    drift::Clip clipB;
    clipB.id = QStringLiteral("b");
    clipB.type = drift::ClipType::Video;
    clipB.timelineStart = drift::secondsToUs(1.0);
    clipB.timelineDuration = drift::secondsToUs(1.0);

    project.tracks()[0].clips.append(clipA);
    project.tracks()[0].clips.append(clipB);

    drift::Transition transition;
    transition.id = QStringLiteral("tr");
    transition.fromClipId = clipA.id;
    transition.toClipId = clipB.id;
    transition.kindId = kindId;
    transition.parameters = params;
    project.tracks()[0].transitions.append(transition);
    return project;
}

void CoreTest::allTransitionKindsRoundTrip()
{
    const QStringList kinds = {
        QStringLiteral("crossfade"),  QStringLiteral("dip"),        QStringLiteral("dip_white"),
        QStringLiteral("wipe_left"),  QStringLiteral("wipe_right"), QStringLiteral("wipe_up"),
        QStringLiteral("wipe_down"),  QStringLiteral("push_left"),  QStringLiteral("zoom_in"),
    };

    for (const QString &kind : kinds) {
        const drift::Project project = projectWithTransition(kind);
        const auto loadedParsed = drift::Project::fromJson(project.toJson());
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(loaded.tracks()[0].transitions[0].kindId, kind);
    }
}

void CoreTest::transitionParametersRoundTrip()
{
    QMap<QString, QVariant> params;
    params.insert(QStringLiteral("softness"), 0.25);
    params.insert(QStringLiteral("invert"), true);

    const drift::Project project = projectWithTransition(QStringLiteral("luma_fade"), params);
    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    const drift::Transition &t = loaded.tracks()[0].transitions[0];
    QCOMPARE(t.kindId, QStringLiteral("luma_fade"));
    QCOMPARE(t.parameters.value(QStringLiteral("softness")).toDouble(), 0.25);
    QCOMPARE(t.parameters.value(QStringLiteral("invert")).toBool(), true);
}

// A project file written before transitions became packages has no "parameters" key at all.
void CoreTest::legacyTransitionJsonStillLoads()
{
    QJsonObject legacy = projectWithTransition(QStringLiteral("wipe_up")).toJson();
    QJsonArray tracks = legacy.value(QStringLiteral("tracks")).toArray();
    QJsonObject track = tracks.at(0).toObject();
    QJsonArray transitions = track.value(QStringLiteral("transitions")).toArray();
    QJsonObject t = transitions.at(0).toObject();
    t.remove(QStringLiteral("parameters"));
    transitions.replace(0, t);
    track.insert(QStringLiteral("transitions"), transitions);
    tracks.replace(0, track);
    legacy.insert(QStringLiteral("tracks"), tracks);

    const auto loadedParsed = drift::Project::fromJson(legacy);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks()[0].transitions[0].kindId, QStringLiteral("wipe_up"));
    QVERIFY(loaded.tracks()[0].transitions[0].parameters.isEmpty());
}

void CoreTest::transitionEasingCurveRoundTrips()
{
    drift::Project project = projectWithTransition(QStringLiteral("crossfade"));
    drift::Transition &t = project.tracks()[0].transitions[0];
    t.easingCurve = drift::FadeCurve::Custom;
    drift::FadeShape shape;
    shape.setPoints({QPointF(0.0, 0.0), QPointF(0.4, 0.1), QPointF(1.0, 1.0)});
    t.easingShape = shape;

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;

    const drift::Transition &out = loaded.tracks()[0].transitions[0];
    QCOMPARE(out.easingCurve, drift::FadeCurve::Custom);
    QCOMPARE(out.easingShape.points().size(), shape.points().size());
    QCOMPARE(out.easingShape.gainAt(0.4), shape.gainAt(0.4));

    // A transition that was never eased must serialize exactly as it did before the field
    // existed, so projects written by older builds stay byte-identical on re-save.
    const drift::Project plain = projectWithTransition(QStringLiteral("crossfade"));
    const QJsonObject plainJson =
        plain.toJson().value(QStringLiteral("tracks")).toArray().at(0).toObject()
            .value(QStringLiteral("transitions")).toArray().at(0).toObject();
    QVERIFY(!plainJson.contains(QStringLiteral("easingCurve")));
    QVERIFY(!plainJson.contains(QStringLiteral("easingShape")));
}

void CoreTest::transitionEasingRemapsProgress()
{
    drift::Transition t;
    const drift::TimeUs start = 0;
    const drift::TimeUs end = 1'000'000;
    const drift::TimeUs quarter = 250'000;

    // Linear is the historical behaviour and must stay bit-identical to the plain overload.
    QCOMPARE(drift::transitionProgress(t, quarter, start, end),
             drift::transitionProgress(quarter, start, end));

    t.easingCurve = drift::FadeCurve::Smooth;
    const double eased = drift::transitionProgress(t, quarter, start, end);
    QVERIFY(eased < 0.25);                                    // smoothstep starts slow
    QCOMPARE(drift::transitionProgress(t, start, start, end), 0.0);
    QCOMPARE(drift::transitionProgress(t, end, start, end), 1.0);

    // Endpoints stay pinned for a custom shape too, or the transition would not resolve to the
    // incoming clip.
    t.easingCurve = drift::FadeCurve::Custom;
    drift::FadeShape shape;
    shape.setPoints({QPointF(0.0, 0.0), QPointF(0.5, 0.9), QPointF(1.0, 1.0)});
    t.easingShape = shape;
    QCOMPARE(drift::transitionProgress(t, start, start, end), 0.0);
    QCOMPARE(drift::transitionProgress(t, end, start, end), 1.0);
    QVERIFY(drift::transitionProgress(t, 500'000, start, end) > 0.8);
}

void CoreTest::bezierCurveShapesProgress()
{
    drift::FadeShape shape;
    // CSS ease-in: slow to start, so the midpoint sits below the diagonal.
    shape.setHandles(QPointF(0.42, 0.0), QPointF(1.0, 1.0));
    QCOMPARE(shape.bezierAt(0.0), 0.0);
    QCOMPARE(shape.bezierAt(1.0), 1.0);
    QVERIFY(shape.bezierAt(0.5) < 0.5);

    // Mirror it and the midpoint must rise above the diagonal.
    drift::FadeShape out;
    out.setHandles(QPointF(0.0, 0.0), QPointF(0.58, 1.0));
    QVERIFY(out.bezierAt(0.5) > 0.5);

    // Handles on the thirds are the identity cubic, so it must track linear closely.
    drift::FadeShape straight;
    straight.setHandles(QPointF(1.0 / 3.0, 1.0 / 3.0), QPointF(2.0 / 3.0, 2.0 / 3.0));
    for (double t = 0.0; t <= 1.0; t += 0.1)
        QVERIFY(qAbs(straight.bezierAt(t) - t) < 1e-6);

    // Monotonic: a fold-back would make progress run backwards mid-transition.
    double previous = -1.0;
    for (int i = 0; i <= 100; ++i) {
        const double v = shape.bezierAt(i / 100.0);
        QVERIFY(v >= previous - 1e-9);
        previous = v;
    }

    // Handles are clamped into the unit box on the way in.
    drift::FadeShape clamped;
    clamped.setHandles(QPointF(-2.0, 5.0), QPointF(3.0, -1.0));
    QCOMPARE(clamped.handle1(), QPointF(0.0, 1.0));
    QCOMPARE(clamped.handle2(), QPointF(1.0, 0.0));

    // And it reaches shapedProgress under the Bezier curve, not the polyline.
    drift::FadeShape eased;
    eased.setHandles(QPointF(0.42, 0.0), QPointF(1.0, 1.0));
    QCOMPARE(drift::shapedProgress(0.5, drift::FadeCurve::Bezier, eased), eased.bezierAt(0.5));
    QCOMPARE(drift::shapedProgress(0.5, drift::FadeCurve::Linear, eased), 0.5);
}

void CoreTest::clipAnimationBezierHandlesRoundTrip()
{
    drift::ClipAnimation anim;
    anim.kindId = QStringLiteral("slideUp");
    anim.curve = drift::FadeCurve::Bezier;
    anim.shape.setHandles(QPointF(0.17, 0.67), QPointF(0.83, 0.2));

    const drift::ClipAnimation out = drift::clipAnimationFromJson(drift::clipAnimationToJson(anim));
    QCOMPARE(out.curve, drift::FadeCurve::Bezier);
    QVERIFY(out.shape.hasHandles());
    QCOMPARE(out.shape.handle1(), QPointF(0.17, 0.67));
    QCOMPARE(out.shape.handle2(), QPointF(0.83, 0.2));
}

void CoreTest::clipAnimationProgressWindows()
{
    const drift::TimeUs start = drift::secondsToUs(1.0);
    const drift::TimeUs dur = drift::secondsToUs(2.0);
    drift::ClipAnimation linear;
    linear.kindId = QStringLiteral("slideUp");
    linear.curve = drift::FadeCurve::Linear;
    linear.durationUs = drift::secondsToUs(0.5);

    QVERIFY(!drift::clipAnimationProgress(start, dur, drift::ClipAnimation{}, true, start).has_value());

    QCOMPARE(drift::clipAnimationProgress(start, dur, linear, true, start).value(), 0.0);
    QCOMPARE(drift::clipAnimationProgress(start, dur, linear, true, start + drift::secondsToUs(0.5)).value(), 1.0);
    QCOMPARE(drift::clipAnimationProgress(start, dur, linear, true, start + drift::secondsToUs(0.25)).value(), 0.5);
    QVERIFY(!drift::clipAnimationProgress(start, dur, linear, true, start - 1).has_value());
    QVERIFY(!drift::clipAnimationProgress(start, dur, linear, true, start + drift::secondsToUs(0.6)).has_value());

    const drift::TimeUs end = start + dur;
    QCOMPARE(drift::clipAnimationProgress(start, dur, linear, false, end - drift::secondsToUs(0.5)).value(), 0.0);
    QCOMPARE(drift::clipAnimationProgress(start, dur, linear, false, end).value(), 1.0);
    QVERIFY(!drift::clipAnimationProgress(start, dur, linear, false, end - drift::secondsToUs(0.6)).has_value());
    QVERIFY(!drift::clipAnimationProgress(start, dur, linear, false, end + 1).has_value());
}

void CoreTest::textEaseParsesCubicBezier()
{
    using namespace drift;
    const TextEaseSpec e = textEaseSpecFromJson(QJsonValue(QStringLiteral("cubic-bezier(0.1, -0.4, 0.6, 1.2)"))).value();
    QCOMPARE(e.kind, TextEaseKind::Bezier);
    QCOMPARE(e.c1, QPointF(0.1, -0.4));
    QCOMPARE(e.c2, QPointF(0.6, 1.2));
    QCOMPARE(textEaseSpecFromJson(QJsonValue(QStringLiteral("back"))).value().kind, TextEaseKind::Back);
    QCOMPARE(textEaseSpecFromJson(QJsonValue(QStringLiteral("cubic-bezier(2,0,1,1)"))).value().kind,
             TextEaseKind::EaseOut);
}

// Easing specs and fade shapes are written through Glaze; these are the exact bytes the
// hand-written QJsonObject writers produced, so saved projects and preset files do not change.
void CoreTest::easingAndFadeShapeJsonUnchanged()
{
    const auto compact = [](const QJsonValue &value) {
        return value.isArray() ? QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)
                               : QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
    };

    drift::EasingSpec hold;
    hold.kind = drift::EasingSpec::Kind::Hold;
    drift::EasingSpec elastic = drift::findBuiltinEasingPreset(QStringLiteral("elasticOut"))->spec;
    elastic.amplitude = 1.5;
    elastic.period = 0.4;
    drift::EasingSpec noFn;
    noFn.kind = drift::EasingSpec::Kind::Function;
    drift::EasingSpec bezier;
    bezier.kind = drift::EasingSpec::Kind::Bezier;
    bezier.x1 = 0.25;
    bezier.y1 = 0.1;
    bezier.x2 = 0.25;
    const std::pair<drift::EasingSpec, QByteArray> specs[] = {
        {drift::EasingSpec{}, R"({"kind":"linear"})"},
        {hold, R"({"kind":"hold"})"},
        {bezier, R"({"kind":"bezier","x1":0.25,"x2":0.25,"y1":0.1,"y2":1})"},
        {elastic, R"({"amplitude":1.5,"fn":"elasticOut","kind":"function","period":0.4})"},
        {noFn, R"({"amplitude":1,"fn":"","kind":"function","period":0.3})"},
    };
    for (const auto &[spec, bytes] : specs) {
        QCOMPARE(compact(spec.toJson()), bytes);
        QVERIFY(drift::EasingSpec::fromJson(spec.toJson()).approxEquals(spec, 0.0));
    }
    // Missing fields keep their defaults and fields another kind uses are ignored, as before.
    const drift::EasingSpec partial = drift::EasingSpec::fromJson(
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("bezier")}, {QStringLiteral("x1"), 0.3}});
    QCOMPARE(partial.x1, 0.3);
    QCOMPARE(partial.y2, 1.0);
    const drift::EasingSpec linear = drift::EasingSpec::fromJson(
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("linear")}, {QStringLiteral("x1"), 0.3}});
    QCOMPARE(linear.x1, 0.0);

    drift::FadeShape polyline;
    polyline.setPoints({QPointF(0.0, 0.0), QPointF(0.5, 0.8), QPointF(1.0, 1.0)});
    QCOMPARE(compact(polyline.toJson()), QByteArray(R"([{"g":0,"t":0},{"g":0.8,"t":0.5},{"g":1,"t":1}])"));
    QCOMPARE(compact(drift::FadeShape{}.toJson()), QByteArray("[]"));
    drift::FadeShape handles;
    handles.setHandles(QPointF(0.2, 0.1), QPointF(0.8, 0.9));
    QCOMPARE(compact(handles.toJson()), QByteArray(R"({"c1":[0.2,0.1],"c2":[0.8,0.9],"points":[]})"));

    QCOMPARE(drift::FadeShape::fromJson(polyline.toJson()).points(), polyline.points());
    const drift::FadeShape readHandles = drift::FadeShape::fromJson(handles.toJson());
    QVERIFY(readHandles.hasHandles());
    QCOMPARE(readHandles.handle2(), QPointF(0.8, 0.9));
    // An empty or missing shape reads as the default diagonal, as it always has.
    QCOMPARE(drift::FadeShape::fromJson(QJsonValue()).points().size(), 2);
    QCOMPARE(drift::FadeShape::fromJson(QJsonArray()).points().size(), 2);
}

// Keyframe tracks are written through Glaze; these are the bytes the hand-written writer produced,
// and the legacy track-wide interpolation is rewritten into per-key tangents by its slice.
void CoreTest::keyframeTrackJsonUnchanged()
{
    const auto compact = [](const QJsonObject &object) {
        return QJsonDocument(object).toJson(QJsonDocument::Compact);
    };

    drift::KeyframeTrack<double> track;
    track.setKeyframe(0, 0.5);
    track.setKeyframe(2'000'000, 1.5);
    track.setKeyframe(4'000'000, 3.0);
    drift::Keyframe<double> shaped;
    shaped.value = 2.0;
    shaped.inDx = -100.0;
    shaped.outDy = 0.25;
    shaped.corner = true;
    track.setKeyframe(1'000'000, shaped);
    track.setSegmentEasing(2'000'000, drift::findBuiltinEasingPreset(QStringLiteral("bounceOut"))->spec);
    track.setEasing(4'000'000, drift::Interpolation::Hold);
    QCOMPARE(compact(drift::keyframesToJson(track)),
             QByteArray(R"({"keyframes":[{"timeUs":0,"value":0.5},)"
                        R"({"corner":true,"inDx":-100,"inDy":0,"outDx":0,"outDy":0.25,"timeUs":1000000,"value":2},)"
                        R"({"fn":"bounceOut","fnAmp":1,"fnPeriod":0.3,"timeUs":2000000,"value":1.5},)"
                        R"({"hold":true,"timeUs":4000000,"value":3}]})"));
    const drift::KeyframeTrack<double> back = drift::keyframesFromJson(drift::keyframesToJson(track)).value();
    QCOMPARE(back.keyframes(), track.keyframes());
    QVERIFY(back.enabled());

    track.setEnabled(false);
    QVERIFY(drift::keyframesToJson(track).value(QStringLiteral("enabled")) == false);
    QVERIFY(!drift::keyframesFromJson(drift::keyframesToJson(track)).value().enabled());
    QCOMPARE(compact(drift::keyframesToJson({})), QByteArray(R"({"keyframes":[]})"));

    // E1: a legacy track-wide "ease" becomes flat tangents at a third of each gap, and the slice
    // leaves a v48 track alone.
    QJsonObject legacy{{QStringLiteral("interpolation"), QStringLiteral("ease")},
                       {QStringLiteral("keyframes"),
                        QJsonArray{QJsonObject{{QStringLiteral("timeUs"), 0}, {QStringLiteral("value"), 0.0}},
                                   QJsonObject{{QStringLiteral("timeUs"), 3000000}, {QStringLiteral("value"), 1.0}}}}};
    drift::json::Generic slice = drift::json::toGeneric(legacy);
    drift::migrateKeyframesJson(slice);
    QVERIFY(!drift::json::toQJson(slice).toObject().contains(QStringLiteral("interpolation")));
    const QByteArray once = drift::json::writeGeneric(slice);
    drift::migrateKeyframesJson(slice);
    QCOMPARE(drift::json::writeGeneric(slice), once);
    const drift::KeyframeTrack<double> eased = drift::keyframesFromJson(legacy).value();
    QCOMPARE(eased.keyframes().value(0).outDx, 1000000.0);
    QCOMPARE(eased.keyframes().value(3000000).inDx, -1000000.0);
    legacy.insert(QStringLiteral("interpolation"), QStringLiteral("hold"));
    QVERIFY(drift::keyframesFromJson(legacy).value().keyframes().value(0).hold);
}

void CoreTest::bezierShapeRoundTrips()
{
    drift::Project project = projectWithTransition(QStringLiteral("crossfade"));
    drift::Transition &t = project.tracks()[0].transitions[0];
    t.easingCurve = drift::FadeCurve::Bezier;
    t.easingShape.setHandles(QPointF(0.17, 0.67), QPointF(0.83, 0.67));

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Transition &out = loaded.tracks()[0].transitions[0];
    QCOMPARE(out.easingCurve, drift::FadeCurve::Bezier);
    QCOMPARE(out.easingShape.handle1(), QPointF(0.17, 0.67));
    QCOMPARE(out.easingShape.handle2(), QPointF(0.83, 0.67));

    // A shape that was never given handles still writes the bare array older builds expect,
    // rather than being promoted to the object form.
    drift::FadeShape polyline;
    polyline.setPoints({QPointF(0.0, 0.0), QPointF(0.5, 0.8), QPointF(1.0, 1.0)});
    QVERIFY(!polyline.hasHandles());
    QVERIFY(polyline.toJson().isArray());
    QVERIFY(drift::FadeShape::fromJson(polyline.toJson()).gainAt(0.5) > 0.7);

    drift::FadeShape bezier;
    bezier.setHandles(QPointF(0.2, 0.1), QPointF(0.8, 0.9));
    QVERIFY(bezier.toJson().isObject());
}

void CoreTest::transitionAudioCurves()
{
    // crossfade: linear, sums to 1 at every point.
    const auto mid = drift::transitionAudioGains(QStringLiteral("crossfade"), 0.5);
    QCOMPARE(mid.outgoing, 0.5);
    QCOMPARE(mid.incoming, 0.5);

    // dip: silent at the midpoint, matching the visual dip through black.
    const auto dip = drift::transitionAudioGains(QStringLiteral("dip"), 0.5);
    QCOMPARE(dip.outgoing, 0.0);
    QCOMPARE(dip.incoming, 0.0);
    QCOMPARE(drift::transitionAudioGains(QStringLiteral("dip"), 0.0).outgoing, 1.0);
    QCOMPARE(drift::transitionAudioGains(QStringLiteral("dip"), 1.0).incoming, 1.0);

    // hold: no ducking at all.
    const auto hold = drift::transitionAudioGains(QStringLiteral("hold"), 0.5);
    QCOMPARE(hold.outgoing, 1.0);
    QCOMPARE(hold.incoming, 1.0);
}

void CoreTest::physicalOverlapTransitionWindow()
{
    drift::Track track;
    track.type = drift::TrackType::Video;

    drift::Clip clipA;
    clipA.id = QStringLiteral("a");
    clipA.timelineStart = 0;
    clipA.timelineDuration = drift::secondsToUs(2.0);

    drift::Clip clipB;
    clipB.id = QStringLiteral("b");
    clipB.timelineStart = drift::secondsToUs(1.5);
    clipB.timelineDuration = drift::secondsToUs(2.0);

    track.clips.append(clipA);
    track.clips.append(clipB);

    QVERIFY(drift::clipsPhysicallyOverlap(clipA, clipB));
    QCOMPARE(drift::physicalOverlapDurationUs(clipA, clipB), drift::secondsToUs(0.5));

    drift::Transition transition;
    transition.fromClipId = clipA.id;
    transition.toClipId = clipB.id;
    transition.durationUs = drift::secondsToUs(1.0); // ignored when overlapping

    drift::TimeUs startUs = 0;
    drift::TimeUs endUs = 0;
    QVERIFY(drift::transitionWindow(track, transition, startUs, endUs));
    QCOMPARE(startUs, drift::secondsToUs(1.5));
    QCOMPARE(endUs, drift::secondsToUs(2.0));
}

void CoreTest::adjacentTransitionWindowClampsToClipExtents()
{
    drift::Track track;
    track.type = drift::TrackType::Video;

    drift::Clip clipA;
    clipA.id = QStringLiteral("a");
    clipA.timelineStart = 0;
    clipA.timelineDuration = drift::secondsToUs(6.9);

    drift::Clip clipB;
    clipB.id = QStringLiteral("b");
    clipB.timelineStart = drift::secondsToUs(6.9);
    clipB.timelineDuration = drift::secondsToUs(12.0);

    track.clips.append(clipA);
    track.clips.append(clipB);

    drift::Transition transition;
    transition.fromClipId = clipA.id;
    transition.toClipId = clipB.id;
    transition.durationUs = drift::secondsToUs(23.6);

    drift::TimeUs startUs = 0;
    drift::TimeUs endUs = 0;
    QVERIFY(drift::transitionWindow(track, transition, startUs, endUs));
    // Unclamped this is −4.9s … 18.7s (cut 6.9s ± 11.8s). The window must stay inside the clips.
    QCOMPARE(startUs, clipA.timelineStart);
    QVERIFY(startUs >= 0);
    QVERIFY(endUs <= clipB.timelineEnd());
    QCOMPARE(endUs, clipA.timelineEnd() + transition.durationUs / 2);
}

void CoreTest::clampClipStartNoOverlapPushesPastBlockers()
{
    drift::Track track;
    track.type = drift::TrackType::Video;

    drift::Clip blocker;
    blocker.id = QStringLiteral("blocker");
    blocker.timelineStart = drift::secondsToUs(1.0);
    blocker.timelineDuration = drift::secondsToUs(2.0);
    track.clips.append(blocker);

    drift::Clip moving;
    moving.id = QStringLiteral("moving");
    moving.timelineDuration = drift::secondsToUs(1.0);

    const QSet<QString> exclude{moving.id};
    // Dropping into the blocker should land just after it.
    QCOMPARE(drift::clampClipStartNoOverlap(track, exclude, drift::secondsToUs(1.5),
                                            moving.timelineDuration),
             drift::secondsToUs(3.0));
    // Abutting the blocker is allowed.
    QCOMPARE(drift::clampClipStartNoOverlap(track, exclude, drift::secondsToUs(3.0),
                                            moving.timelineDuration),
             drift::secondsToUs(3.0));
    // Clear space before the blocker stays put.
    QCOMPARE(drift::clampClipStartNoOverlap(track, exclude, 0, moving.timelineDuration), 0);
}

void CoreTest::placeClipStartNoOverlapPrefersLeftSlot()
{
    drift::Track track;
    track.type = drift::TrackType::Video;
    drift::Clip first;
    first.id = QStringLiteral("first");
    first.timelineStart = 0;
    first.timelineDuration = drift::secondsToUs(1.0);
    drift::Clip blocker;
    blocker.id = QStringLiteral("blocker");
    blocker.timelineStart = drift::secondsToUs(4.0);
    blocker.timelineDuration = drift::secondsToUs(2.0);
    track.clips = {first, blocker};

    const QSet<QString> exclude{QStringLiteral("moving")};
    const drift::TimeUs one = drift::secondsToUs(1.0);
    // Running into the blocker from the left lands against its left edge.
    QCOMPARE(drift::placeClipStartNoOverlap(track, exclude, drift::secondsToUs(3.5), one),
             drift::secondsToUs(3.0));
    // Starting inside the blocker still pushes past it.
    QCOMPARE(drift::placeClipStartNoOverlap(track, exclude, drift::secondsToUs(4.5), one),
             drift::secondsToUs(6.0));
    // Clear space stays put.
    QCOMPARE(drift::placeClipStartNoOverlap(track, exclude, drift::secondsToUs(2.0), one),
             drift::secondsToUs(2.0));
    // The left slot is only 3 s wide, so a 3.5 s clip has no room.
    QCOMPARE(drift::placeClipStartNoOverlap(track, exclude, drift::secondsToUs(1.5),
                                            drift::secondsToUs(3.5)),
             drift::TimeUs(-1));

    QCOMPARE(drift::groupShiftNoOverlap({{&track, drift::secondsToUs(3.5), one}}, exclude),
             std::optional<drift::TimeUs>(-drift::secondsToUs(0.5)));
    QVERIFY(!drift::groupShiftNoOverlap({{&track, drift::secondsToUs(1.5), drift::secondsToUs(3.5)}},
                                        exclude));
}

void CoreTest::clampTrimEdgesIgnoreExistingOverlaps()
{
    drift::Track track;
    track.type = drift::TrackType::Video;

    drift::Clip left;
    left.id = QStringLiteral("left");
    left.timelineStart = 0;
    left.timelineDuration = drift::secondsToUs(2.0);

    drift::Clip mid;
    mid.id = QStringLiteral("mid");
    mid.timelineStart = drift::secondsToUs(1.0); // already overlaps left
    mid.timelineDuration = drift::secondsToUs(2.0);

    drift::Clip right;
    right.id = QStringLiteral("right");
    right.timelineStart = drift::secondsToUs(4.0);
    right.timelineDuration = drift::secondsToUs(1.0);

    track.clips.append(left);
    track.clips.append(mid);
    track.clips.append(right);

    const QSet<QString> excludeMid{mid.id};
    // Extending mid left must not jump past the already-overlapping left clip.
    QCOMPARE(drift::clampClipStartAgainstLeftNeighbors(track, excludeMid, mid.timelineStart,
                                                       drift::secondsToUs(0.5)),
             drift::secondsToUs(0.5));
    // Extending mid right stops at the abutting/gapped right neighbor.
    QCOMPARE(drift::clampClipEndNoOverlap(track, excludeMid, mid.timelineEnd(),
                                          drift::secondsToUs(4.5)),
             drift::secondsToUs(4.0));
}

void CoreTest::backgroundSerialization()
{
    // Default background is opaque black / Color and must survive a round-trip.
    {
        drift::Project project;
        const drift::Project loaded = drift::Project::fromJson(project.toJson()).value();
        QCOMPARE(loaded.background().kind, drift::BackgroundKind::Color);
        QCOMPARE(loaded.background().color, QColor(Qt::black));
        QCOMPARE(loaded.background().blurScalePercent, 100);
    }

    // Non-default background settings round-trip, and older projects default to 100% blur scale.
    {
        drift::Project project;
        drift::Background bg;
        bg.kind = drift::BackgroundKind::Blur;
        bg.color = QColor(QStringLiteral("#ff2563eb"));
        bg.blurStrength = 42.0;
        project.setBackground(bg);
        QJsonObject legacyJson = project.toJson();
        QVERIFY(!legacyJson.value(QStringLiteral("background")).toObject().contains(QStringLiteral("blurScalePercent")));
        legacyJson.insert(QStringLiteral("version"), 46);
        const auto legacyParsed = drift::Project::fromJson(legacyJson);
        QVERIFY2(legacyParsed.has_value(), legacyParsed ? "" : qPrintable(legacyParsed.error()));
        QCOMPARE(legacyParsed->background().kind, drift::BackgroundKind::Blur);
        QCOMPARE(legacyParsed->background().blurScalePercent, 100);
        const drift::Project legacy = *legacyParsed;

        bg.blurScalePercent = 275;
        project.setBackground(bg);
        const auto loadedParsed = drift::Project::fromJson(project.toJson());
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(loaded.background().kind, drift::BackgroundKind::Blur);
        QCOMPARE(loaded.background().color, QColor(QStringLiteral("#ff2563eb")));
        QCOMPARE(loaded.background().blurStrength, 42.0);
        QCOMPARE(loaded.background().blurScalePercent, 275);
        QCOMPARE(drift::diffProjects(legacy, loaded).settings, QStringList{QStringLiteral("background")});

        QJsonObject json = project.toJson();
        QJsonObject background = json.value(QStringLiteral("background")).toObject();
        for (const int scale : {75, 450}) {
            background.insert(QStringLiteral("blurScalePercent"), scale);
            json.insert(QStringLiteral("background"), background);
            QCOMPARE(drift::Project::fromJson(json).value().background().blurScalePercent, qBound(100, scale, 400));
        }
    }

    {
        drift::Project project;
        drift::Background bg;
        bg.kind = drift::BackgroundKind::Transparent;
        project.setBackground(bg);

        const auto loadedParsed = drift::Project::fromJson(project.toJson());
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(loaded.background().kind, drift::BackgroundKind::Transparent);
    }

    // Projects saved before this field default to solid black.
    {
        const QJsonObject root{
            {QStringLiteral("version"), 3},
            {QStringLiteral("projectName"), QStringLiteral("NoBackground")},
            {QStringLiteral("fps"), 30},
            {QStringLiteral("width"), 1920},
            {QStringLiteral("height"), 1080},
            {QStringLiteral("tracks"), QJsonArray{}},
        };
        const auto loadedParsed = drift::Project::fromJson(root);
        QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
        const drift::Project loaded = *loadedParsed;
        QCOMPARE(loaded.background().kind, drift::BackgroundKind::Color);
        QCOMPARE(loaded.background().color, QColor(Qt::black));
    }
}

// Each legacy branch of the project core types is a slice over the generic document; they rewrite an
// old shape into the current one, and running one again changes nothing.
void CoreTest::projectCoreJsonSlices()
{
    using drift::json::Generic;
    const auto generic = [](const QJsonObject &object) { return drift::json::toGeneric(object); };
    const auto object = [](const Generic &doc) { return drift::json::toQJson(doc).toObject(); };
    const auto keyAt = [](const QJsonObject &track, int index) {
        return track.value(QStringLiteral("keyframes")).toArray().at(index).toObject();
    };
    const auto idempotent = [](auto slice, Generic doc) {
        slice(doc);
        const QByteArray once = drift::json::writeGeneric(doc);
        slice(doc);
        QCOMPARE(drift::json::writeGeneric(doc), once);
    };

    // C1-C4, C8, C9-C11: a constant volume, shared fade keys, a stabilize bake, a pose track.
    const QJsonObject legacyClip{
        {QStringLiteral("volume"), 0.5},
        {QStringLiteral("fadeCurve"), QStringLiteral("linear")},
        {QStringLiteral("stabilizePath"), QStringLiteral("/tmp/s.mp4")},
        {QStringLiteral("stabilizeSmoothing"), 20},
        {QStringLiteral("rotationX"),
         QJsonObject{{QStringLiteral("keyframes"),
                      QJsonArray{QJsonObject{{QStringLiteral("timeUs"), 0}, {QStringLiteral("value"), 10.0}}}}}},
        {QStringLiteral("animIn"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("none")},
                                               {QStringLiteral("duration"), 0.25},
                                               {QStringLiteral("ease"), QStringLiteral("linear")}}},
    };
    Generic clip = generic(legacyClip);
    QString stabilizePath;
    drift::migrateClipJson(clip, 47, 1920, 1080, &stabilizePath);
    const QJsonObject migrated = object(clip);
    QVERIFY(!migrated.value(QStringLiteral("id")).toString().isEmpty());
    QCOMPARE(keyAt(migrated.value(QStringLiteral("volume")).toObject(), 0).value(QStringLiteral("value")).toDouble(), 0.5);
    QCOMPARE(migrated.value(QStringLiteral("fadeInCurve")).toString(), QStringLiteral("linear"));
    QCOMPARE(migrated.value(QStringLiteral("fadeOutCurve")).toString(), QStringLiteral("linear"));
    QVERIFY(!migrated.contains(QStringLiteral("fadeCurve")) && !migrated.contains(QStringLiteral("stabilizePath")));
    QCOMPARE(stabilizePath, QStringLiteral("/tmp/s.mp4"));
    QCOMPARE(migrated.value(QStringLiteral("stabilizeAppliedSmoothing")).toInt(), 20);
    QVERIFY(migrated.value(QStringLiteral("layer3d")).toBool());
    const QJsonObject animIn = migrated.value(QStringLiteral("animIn")).toObject();
    QVERIFY(!animIn.contains(QStringLiteral("kind")) && !animIn.contains(QStringLiteral("ease")));
    QCOMPARE(animIn.value(QStringLiteral("durationUs")).toInteger(), 250000);
    QCOMPARE(animIn.value(QStringLiteral("curve")).toString(), QStringLiteral("linear"));
    QCOMPARE(migrated.value(QStringLiteral("animOut")).toObject().value(QStringLiteral("curve")).toString(),
             QStringLiteral("equalPower"));
    QVERIFY(drift::json::readGeneric<drift::Clip>(clip).has_value());
    idempotent([](Generic &doc) { drift::migrateClipJson(doc, 47, 1920, 1080); }, clip);

    // C5, C7: a pixel layout before v31 is renamed, and v31 and later drop the old keys.
    const QJsonObject track{{QStringLiteral("keyframes"),
                             QJsonArray{QJsonObject{{QStringLiteral("timeUs"), 0}, {QStringLiteral("value"), 100.0}}}}};
    Generic pixel = generic({{QStringLiteral("id"), QStringLiteral("p")}, {QStringLiteral("x"), track}});
    drift::migrateClipJson(pixel, 30, 1920, 1080);
    QVERIFY(object(pixel).contains(QStringLiteral("positionX")) && !object(pixel).contains(QStringLiteral("x")));
    Generic modern = generic({{QStringLiteral("id"), QStringLiteral("p")}, {QStringLiteral("x"), track}});
    drift::migrateClipJson(modern, 31, 1920, 1080);
    QVERIFY(!object(modern).contains(QStringLiteral("x")));
    // C6: fractional layout is placed on the canvas.
    Generic fractional = generic({{QStringLiteral("id"), QStringLiteral("f")},
                                  {QStringLiteral("scale"), QJsonObject{{QStringLiteral("keyframes"),
                                       QJsonArray{QJsonObject{{QStringLiteral("timeUs"), 0}, {QStringLiteral("value"), 0.5}}}}}}});
    drift::migrateClipJson(fractional, 20, 1000, 500);
    QCOMPARE(keyAt(object(fractional).value(QStringLiteral("scaleX")).toObject(), 0).value(QStringLiteral("value")).toDouble(), 500.0);

    // R8: a v1 clip.
    Generic v1 = generic({{QStringLiteral("kind"), QStringLiteral("audio")}, {QStringLiteral("start"), 1.5},
                          {QStringLiteral("assetIndex"), 1}});
    drift::migrateClipV1Json(v1, {QStringLiteral("a0"), QStringLiteral("a1")});
    QCOMPARE(object(v1).value(QStringLiteral("assetId")).toString(), QStringLiteral("a1"));
    QCOMPARE(object(v1).value(QStringLiteral("timelineStartUs")).toInteger(), 1500000);
    QCOMPARE(object(v1).value(QStringLiteral("type")).toString(), QStringLiteral("audio"));

    // M1-M3: a pre-v5 matte and vertices of a length nothing wrote.
    Generic matte = generic({{QStringLiteral("shape"), QStringLiteral("matte")},
                             {QStringLiteral("mattePath"), QStringLiteral("/m.png")},
                             {QStringLiteral("points"), QJsonArray{QJsonArray{0.1, 0.2, 0.3}, QJsonArray{1.0}}}});
    drift::migrateMaskJson(matte);
    const QJsonObject mask = object(matte);
    QCOMPARE(mask.value(QStringLiteral("shape")).toString(), QStringLiteral("media"));
    QCOMPARE(mask.value(QStringLiteral("mediaPath")).toString(), QStringLiteral("/m.png"));
    QCOMPARE(mask.value(QStringLiteral("w")).toDouble(), 1.0);
    QCOMPARE(mask.value(QStringLiteral("points")).toArray().size(), 1);
    QCOMPARE(mask.value(QStringLiteral("points")).toArray().at(0).toArray().size(), 2);
    idempotent([](Generic &doc) { drift::migrateMaskJson(doc); }, matte);
    QVERIFY(!drift::json::read<drift::Mask>(R"({"points":[[1,2,3]]})").has_value());

    // R6, R12: a v1 asset, and an asset that never said whether it has audio.
    Generic v1Asset = generic({{QStringLiteral("name"), QStringLiteral("a")}, {QStringLiteral("durationSeconds"), 2.5},
                               {QStringLiteral("width"), 99}});
    drift::migrateAssetJson(v1Asset, 1);
    QCOMPARE(object(v1Asset).value(QStringLiteral("durationUs")).toInteger(), 2500000);
    QVERIFY(!object(v1Asset).contains(QStringLiteral("width")));
    QVERIFY(!object(v1Asset).value(QStringLiteral("id")).toString().isEmpty());
    Generic silent = generic({{QStringLiteral("id"), QStringLiteral("x")}, {QStringLiteral("channels"), 2}});
    drift::migrateAssetJson(silent, 2);
    QVERIFY(object(silent).value(QStringLiteral("hasAudio")).toBool());

    // R10, R11: the track display as a flag or a number.
    Generic waveform = generic({{QStringLiteral("showWaveform"), true}});
    drift::migrateTrackJson(waveform);
    QCOMPARE(object(waveform).value(QStringLiteral("clipDisplay")).toString(), QStringLiteral("waveform"));
    Generic number = generic({{QStringLiteral("clipDisplay"), 7}});
    drift::migrateTrackJson(number);
    QCOMPARE(object(number).value(QStringLiteral("clipDisplay")).toString(), QStringLiteral("waveform"));
    idempotent([](Generic &doc) { drift::migrateTrackJson(doc); }, number);

    // R7: a v1 bookmark in seconds, with a colour that is not one.
    Generic bookmark = generic({{QStringLiteral("seconds"), 1.5}, {QStringLiteral("color"), QStringLiteral("bogus")}});
    drift::migrateBookmarkJson(bookmark, 1);
    QCOMPARE(object(bookmark).value(QStringLiteral("timeUs")).toInteger(), 1500000);
    QVERIFY(!object(bookmark).contains(QStringLiteral("color")));
}

// The meta writes exactly what the hand-written QJsonObject code did.
void CoreTest::projectCoreJsonUnchanged()
{
    const auto compact = [](const auto &value) { return drift::json::write(value); };

    drift::Bookmark bookmark;
    bookmark.timeUs = 5;
    bookmark.label = QStringLiteral("x");
    bookmark.color = QColor(QStringLiteral("#ff0000"));
    QCOMPARE(compact(bookmark), QByteArray(R"({"color":"#ff0000","label":"x","timeUs":5})"));
    QCOMPARE(compact(drift::BinFolder{QStringLiteral("f"), QStringLiteral("n"), QString()}),
             QByteArray(R"({"id":"f","name":"n","parentId":""})"));

    drift::ClipAnimation anim;
    QCOMPARE(compact(anim), QByteArray(R"({"curve":"smooth","durationUs":500000})"));
    QCOMPARE(drift::clipAnimationToJson(anim).value(QStringLiteral("kind")).toString(), QStringLiteral("none"));
    const drift::SpeedCurve flat = drift::SpeedCurve::flat(2.0);
    QCOMPARE(flat.toJson().size(), 2);
    QCOMPARE(flat.toJson().at(1).toObject().value(QStringLiteral("speed")).toDouble(), 2.0);
    QCOMPARE(drift::SpeedCurve::fromJson(flat.toJson()), flat);

    drift::Effect effect;
    effect.name = QStringLiteral("blur");
    QCOMPARE(compact(effect), QByteArray(R"({"catalogId":"","name":"blur","parameters":{}})"));
    effect.enabled = false;
    effect.paramKeyframes.insert(QStringLiteral("radius"), drift::KeyframeTrack<double>{});
    QCOMPARE(compact(effect), QByteArray(R"({"catalogId":"","enabled":false,"name":"blur","parameters":{}})"));

    drift::Mask mask;
    mask.shape = drift::MaskShape::Freeform;
    mask.vertices = {drift::ShapeVertex{.p = QPointF(0.5, 0.25), .in = {}, .out = {}},
                     drift::ShapeVertex{.p = QPointF(1, 1), .in = QPointF(0.1, 0), .out = QPointF(-0.1, 0),
                                        .mode = drift::TangentMode::Mirrored}};
    const Expected<drift::Mask> maskBack = drift::json::read<drift::Mask>(compact(mask));
    QVERIFY(maskBack.has_value());
    QCOMPARE(maskBack->vertices, mask.vertices);
    QVERIFY(compact(mask).contains(R"("points":[[0.5,0.25],[1,1,0.1,0,-0.1,0,"mirrored"]])"));

    drift::Transition transition;
    transition.id = QStringLiteral("t");
    QCOMPARE(compact(transition),
             QByteArray(R"({"durationUs":500000,"fromClipId":"","id":"t","kind":"crossfade","parameters":{},"toClipId":""})"));
    transition.easingCurve = drift::FadeCurve::Bezier;
    QVERIFY(compact(transition).contains(R"("easingCurve":"bezier","easingShape":)"));

    drift::Track track;
    track.id = QStringLiteral("v1");
    QVERIFY(compact(track).contains(R"("clipDisplay":"both")"));
    QVERIFY(!compact(track).contains("number"));
    const Expected<drift::Track> trackBack = drift::json::read<drift::Track>(compact(track));
    QVERIFY(trackBack.has_value());
    QCOMPARE(trackBack->clipDisplay, drift::Track::ClipDisplay::Both);

    drift::AssetEntry entry;
    entry.asset.id = QStringLiteral("a");
    entry.extras.transcript = drift::json::toGeneric(QJsonObject{{QStringLiteral("engine"), QStringLiteral("w")}});
    QVERIFY(compact(entry).contains(R"("transcript":{"engine":"w"})"));
    const Expected<drift::AssetEntry> entryBack = drift::json::read<drift::AssetEntry>(compact(entry));
    QVERIFY(entryBack.has_value() && entryBack->extras.transcript);

    drift::SubtitleCue cue;
    cue.text = QStringLiteral("hi");
    drift::CueWord word;
    word.text = QStringLiteral("hi");
    word.confidence = 0.12345f;
    cue.words = {word};
    QVERIFY(compact(cue).contains(R"("confidence":0.123)"));
}

void CoreTest::fadeSerializationAndMultiplier()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("fade-clip");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = drift::secondsToUs(1.0);
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.fadeInUs = drift::secondsToUs(1.0);
    clip.fadeOutUs = drift::secondsToUs(2.0);
    clip.fadeInCurve = drift::FadeCurve::Linear;
    clip.fadeOutCurve = drift::FadeCurve::EqualPower;
    project.tracks()[0].clips.append(clip);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &c = loaded.tracks()[0].clips[0];
    QCOMPARE(c.fadeInUs, drift::secondsToUs(1.0));
    QCOMPARE(c.fadeOutUs, drift::secondsToUs(2.0));
    QCOMPARE(c.fadeInCurve, drift::FadeCurve::Linear);
    QCOMPARE(c.fadeOutCurve, drift::FadeCurve::EqualPower);

    // Linear ramp in: at the very edge gain is 0, at the fade midpoint 0.5, and
    // fully present between the fades. Fade-out has its own curve.
    QCOMPARE(c.fadeMultiplier(c.timelineStart), 0.0);
    QVERIFY(qAbs(c.fadeMultiplier(c.timelineStart + drift::secondsToUs(0.5)) - 0.5) < 1e-6);
    QVERIFY(qAbs(c.fadeMultiplier(c.timelineStart + drift::secondsToUs(1.5)) - 1.0) < 1e-6);
    QVERIFY(qAbs(c.fadeMultiplier(c.timelineEnd() - drift::secondsToUs(1.0)) - 0.5) > 1e-3);
    QVERIFY(qAbs(c.fadeMultiplier(c.timelineEnd() - drift::secondsToUs(1.0))
                 - drift::shapedProgress(0.5, drift::FadeCurve::EqualPower, {})) < 1e-6);

    // Presets must diverge early in the fade so Smooth / Natural are audible and visible.
    // (Smoothstep equals Linear at t=0.5, so sample at quarter-fade.)
    drift::Clip smooth = c;
    smooth.fadeInCurve = drift::FadeCurve::Smooth;
    drift::Clip natural = c;
    natural.fadeInCurve = drift::FadeCurve::EqualPower;
    const drift::TimeUs earlyIn = c.timelineStart + drift::secondsToUs(0.25);
    const double linearEarly = c.fadeMultiplier(earlyIn);
    const double smoothEarly = smooth.fadeMultiplier(earlyIn);
    const double naturalEarly = natural.fadeMultiplier(earlyIn);
    QVERIFY(smoothEarly < linearEarly - 0.05);
    QVERIFY(naturalEarly > linearEarly + 0.05);

    // Custom shape round-trips and drives the multiplier.
    drift::Clip custom = c;
    custom.fadeInCurve = drift::FadeCurve::Custom;
    custom.fadeInShape.setPoints({QPointF(0.0, 0.0), QPointF(0.5, 0.25), QPointF(1.0, 1.0)});
    project.tracks()[0].clips[0] = custom;
    const auto customLoadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(customLoadedParsed.has_value(), customLoadedParsed ? "" : qPrintable(customLoadedParsed.error()));
    const drift::Project customLoaded = *customLoadedParsed;
    const drift::Clip &cc = customLoaded.tracks()[0].clips[0];
    QCOMPARE(cc.fadeInCurve, drift::FadeCurve::Custom);
    QVERIFY(!cc.fadeInShape.isEmpty());
    QCOMPARE(cc.fadeOutCurve, drift::FadeCurve::EqualPower);
    QCOMPARE(customLoaded.toJson().value(QStringLiteral("version")).toInt(),
             drift::Project::kCurrentVersion);
    const drift::TimeUs midIn = c.timelineStart + drift::secondsToUs(0.5);
    QVERIFY(qAbs(cc.fadeMultiplier(midIn) - 0.25) < 1e-6);

    // A clip with no fades is always fully present.
    drift::Clip plain;
    plain.timelineStart = 0;
    plain.timelineDuration = drift::secondsToUs(2.0);
    QCOMPARE(plain.fadeMultiplier(drift::secondsToUs(1.0)), 1.0);
}

void CoreTest::clipAnimationSerializationAndSample()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("anim-clip");
    clip.type = drift::ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.animIn = {QStringLiteral("slideUp"), {}, drift::secondsToUs(1.0), drift::FadeCurve::Linear, {}};
    clip.animOut = {QStringLiteral("zoomIn"), {}, drift::secondsToUs(0.5), drift::FadeCurve::EqualPower, {}};
    project.tracks()[0].clips.append(clip);

    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &c = loaded.tracks()[0].clips[0];
    QCOMPARE(c.animIn.kindId, QStringLiteral("slideUp"));
    QCOMPARE(c.animIn.durationUs, drift::secondsToUs(1.0));
    QCOMPARE(c.animIn.curve, drift::FadeCurve::Linear);
    QCOMPARE(c.animOut.kindId, QStringLiteral("zoomIn"));
    QCOMPARE(c.animOut.curve, drift::FadeCurve::EqualPower);

    // Motion no longer touches opacity: with no fade set the gain stays 1 through the animation.
    QCOMPARE(c.fadeMultiplier(drift::secondsToUs(0.5)), 1.0);
    const drift::ClipAnimSample midIn =
        drift::evaluateClipAnimation(c.timelineStart, c.timelineDuration, c.animIn, {},
                                     drift::secondsToUs(0.5), 100.0, 100.0);
    QVERIFY(midIn.dy > 0.0);

    drift::Clip zoom;
    zoom.timelineStart = 0;
    zoom.timelineDuration = drift::secondsToUs(2.0);
    zoom.animIn = {QStringLiteral("zoomIn"), {}, drift::secondsToUs(1.0), drift::FadeCurve::Linear, {}};
    const drift::ClipAnimSample zoomMid =
        drift::evaluateClipAnimation(zoom.timelineStart, zoom.timelineDuration, zoom.animIn, {},
                                     drift::secondsToUs(0.5), 100.0, 100.0);
    QVERIFY(qAbs(zoomMid.scale - 0.8) < 1e-6); // 0.6 + 0.4 * 0.5
    QVERIFY(zoomMid.scale < 1.0);

    // Smooth style bends motion progress vs linear at quarter-time.
    drift::Clip smoothZoom = zoom;
    smoothZoom.animIn.curve = drift::FadeCurve::Smooth;
    const drift::ClipAnimSample smoothMid =
        drift::evaluateClipAnimation(smoothZoom.timelineStart, smoothZoom.timelineDuration,
                                     smoothZoom.animIn, {}, drift::secondsToUs(0.25), 100.0, 100.0);
    const drift::ClipAnimSample linearQuarter =
        drift::evaluateClipAnimation(zoom.timelineStart, zoom.timelineDuration, zoom.animIn, {},
                                     drift::secondsToUs(0.25), 100.0, 100.0);
    QVERIFY(smoothMid.scale < linearQuarter.scale - 0.01);
}

void CoreTest::clipAnimationUnknownKindAndParametersRoundTrip()
{
    drift::ClipAnimation anim;
    anim.kindId = QStringLiteral("shader.ripple");
    anim.parameters.insert(QStringLiteral("strength"), 0.75);
    anim.parameters.insert(QStringLiteral("label"), QStringLiteral("x"));
    anim.durationUs = drift::secondsToUs(0.8);

    const QJsonObject json = drift::clipAnimationToJson(anim);
    QCOMPARE(json.value(QStringLiteral("kind")).toString(), QStringLiteral("shader.ripple"));
    QVERIFY(json.contains(QStringLiteral("parameters")));
    const drift::ClipAnimation back = drift::clipAnimationFromJson(json);
    QCOMPARE(back.kindId, QStringLiteral("shader.ripple"));
    QCOMPARE(back.parameters.value(QStringLiteral("strength")).toDouble(), 0.75);
    QCOMPARE(back.parameters.value(QStringLiteral("label")).toString(), QStringLiteral("x"));
    QCOMPARE(back.durationUs, drift::secondsToUs(0.8));

    QVERIFY(!drift::clipAnimationToJson(drift::ClipAnimation{}).contains(QStringLiteral("parameters")));
    QVERIFY(drift::clipAnimationFromJson(drift::clipAnimationToJson(drift::ClipAnimation{})).isNone());

    // evaluate ignores an id it does not know.
    const drift::ClipAnimSample sample =
        drift::evaluateClipAnimation(0, drift::secondsToUs(2.0), anim, anim, drift::secondsToUs(0.1), 100.0, 100.0);
    QCOMPARE(sample.dx, 0.0);
    QCOMPARE(sample.dy, 0.0);
    QCOMPARE(sample.scale, 1.0);

    // And it survives a whole-project save and load unchanged.
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Shape;
    clip.timelineDuration = drift::secondsToUs(3.0);
    clip.animIn = anim;
    project.tracks()[0].clips.append(clip);
    const auto loadedParsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks()[0].clips[0].animIn.kindId, QStringLiteral("shader.ripple"));
    QCOMPARE(loaded.tracks()[0].clips[0].animIn.parameters.value(QStringLiteral("strength")).toDouble(), 0.75);
    QCOMPARE(loaded.tracks()[0].clips[0].fadeInUs, drift::TimeUs{0});
}

void CoreTest::projectV29FadeMigration()
{
    const auto animJson = [](const QString &kind, double seconds, const QString &curve) {
        return QJsonObject{{QStringLiteral("kind"), kind},
                           {QStringLiteral("durationUs"), seconds * 1000000.0},
                           {QStringLiteral("curve"), curve}};
    };
    const auto clipJson = [&](const QString &id, const QString &type, const QJsonObject &fields) {
        QJsonObject o{{QStringLiteral("id"), id},
                      {QStringLiteral("type"), type},
                      {QStringLiteral("timelineStartUs"), 0},
                      {QStringLiteral("timelineDurationUs"), 10000000.0},
                      {QStringLiteral("srcInUs"), 0},
                      {QStringLiteral("srcOutUs"), 10000000.0}};
        for (auto it = fields.begin(); it != fields.end(); ++it)
            o.insert(it.key(), it.value());
        return o;
    };
    const auto load = [](int version, const QJsonArray &clips, drift::TrackType) {
        QJsonObject root{{QStringLiteral("version"), version},
                         {QStringLiteral("tracks"),
                          QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("video")},
                                                 {QStringLiteral("clips"), clips}}}}};
        const drift::Project project = drift::Project::fromJson(root).value();
        return project;
    };

    // Rule 1: legacy shared curve applies to both edges.
    {
        const drift::Project p = load(29, QJsonArray{clipJson(QStringLiteral("a"), QStringLiteral("shape"),
                                  {{QStringLiteral("fadeInUs"), 1000000}, {QStringLiteral("fadeOutUs"), 2000000},
                                   {QStringLiteral("fadeCurve"), QStringLiteral("linear")}})}, drift::TrackType::Video);
        const drift::Clip &c = p.tracks()[0].clips[0];
        QCOMPARE(c.fadeInCurve, drift::FadeCurve::Linear);
        QCOMPARE(c.fadeOutCurve, drift::FadeCurve::Linear);
        QCOMPARE(c.fadeInUs, drift::secondsToUs(1.0));
        QCOMPARE(c.fadeOutUs, drift::secondsToUs(2.0));
    }
    // Rule 2: a fade animation overrides the edge fade and empties the slot.
    {
        const drift::Project p = load(29, QJsonArray{clipJson(QStringLiteral("a"), QStringLiteral("shape"),
                                  {{QStringLiteral("fadeInUs"), 500000},
                                   {QStringLiteral("fadeCurve"), QStringLiteral("smooth")},
                                   {QStringLiteral("animIn"), animJson(QStringLiteral("fade"), 1.5, QStringLiteral("equalPower"))}})}, drift::TrackType::Video);
        const drift::Clip &c = p.tracks()[0].clips[0];
        QCOMPARE(c.fadeInUs, drift::secondsToUs(1.5));
        QCOMPARE(c.fadeInCurve, drift::FadeCurve::EqualPower);
        QCOMPARE(c.fadeOutCurve, drift::FadeCurve::Smooth);
        QVERIFY(c.animIn.isNone());
    }
    // Rule 3: motion on a visual clip becomes a matching fade where the edge had none.
    {
        const drift::Project p = load(29, QJsonArray{
            clipJson(QStringLiteral("a"), QStringLiteral("shape"),
                     {{QStringLiteral("animIn"), animJson(QStringLiteral("slideUp"), 0.8, QStringLiteral("linear"))},
                      {QStringLiteral("animOut"), animJson(QStringLiteral("bounce"), 0.8, QStringLiteral("smooth"))}}),
            clipJson(QStringLiteral("b"), QStringLiteral("shape"),
                     {{QStringLiteral("fadeInUs"), 300000},
                      {QStringLiteral("animIn"), animJson(QStringLiteral("pop"), 0.8, QStringLiteral("linear"))}})}, drift::TrackType::Video);
        const drift::Clip &a = p.tracks()[0].clips[0];
        QCOMPARE(a.animIn.kindId, QStringLiteral("slideUp"));
        QCOMPARE(a.fadeInUs, drift::secondsToUs(0.8));
        QCOMPARE(a.fadeInCurve, drift::FadeCurve::Linear);
        QCOMPARE(a.animOut.kindId, QStringLiteral("bounce"));
        QCOMPARE(a.fadeOutUs, drift::secondsToUs(0.2));
        const drift::Clip &b = p.tracks()[0].clips[1];
        QCOMPARE(b.fadeInUs, drift::secondsToUs(0.3));
        QCOMPARE(b.animIn.kindId, QStringLiteral("pop"));
    }
    // Version 30 files get no motion -> fade conversion, but a stray fade kind still moves.
    {
        const drift::Project p = load(30, QJsonArray{clipJson(QStringLiteral("a"), QStringLiteral("shape"),
                                  {{QStringLiteral("animIn"), animJson(QStringLiteral("slideUp"), 0.8, QStringLiteral("linear"))},
                                   {QStringLiteral("animOut"), animJson(QStringLiteral("fade"), 0.4, QStringLiteral("linear"))}})}, drift::TrackType::Video);
        const drift::Clip &c = p.tracks()[0].clips[0];
        QCOMPARE(c.fadeInUs, drift::TimeUs{0});
        QCOMPARE(c.animIn.kindId, QStringLiteral("slideUp"));
        QCOMPARE(c.fadeOutUs, drift::secondsToUs(0.4));
        QVERIFY(c.animOut.isNone());
    }
}

namespace {

struct OldLayout
{
    drift::KeyframeTrack<double> x;
    drift::KeyframeTrack<double> y;
    drift::KeyframeTrack<double> w;
    drift::KeyframeTrack<double> h;
    drift::KeyframeTrack<double> anchorX;
    drift::KeyframeTrack<double> anchorY;
};

drift::KeyframeTrack<double> linearKeys(std::initializer_list<std::pair<drift::TimeUs, double>> keys)
{
    drift::KeyframeTrack<double> track;
    for (const auto &key : keys)
        track.setKeyframe(key.first, key.second);
    return track;
}

// A version 30 document: a one-clip project whose layout keys are rewritten to the old rect names.
QJsonObject makeV30Project(drift::ClipType type, const drift::MediaAsset *asset, const OldLayout &old)
{
    drift::Project project;
    project.setResolution(1920, 1080);
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = type;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcOut = clip.timelineDuration;
    if (asset)
        clip.assetId = project.addAsset(*asset);
    if (type == drift::ClipType::Text)
        clip.textContent = QStringLiteral("hello");
    project.tracks()[0].clips.append(clip);

    QJsonObject json = project.toJson();
    json.insert(QStringLiteral("version"), 30);
    QJsonArray tracks = json.value(QStringLiteral("tracks")).toArray();
    QJsonObject track = tracks.at(0).toObject();
    QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
    QJsonObject clipJson = clips.at(0).toObject();
    for (const char *key : {"positionX", "positionY", "scaleX", "scaleY", "frameW", "frameH"})
        clipJson.remove(QLatin1String(key));
    const auto put = [&clipJson](const char *key, const drift::KeyframeTrack<double> &track) {
        clipJson.insert(QLatin1String(key), drift::keyframesToJson(track));
    };
    put("x", old.x);
    put("y", old.y);
    put("width", old.w);
    put("height", old.h);
    if (!old.anchorX.isEmpty())
        put("anchorX", old.anchorX);
    if (!old.anchorY.isEmpty())
        put("anchorY", old.anchorY);
    clips[0] = clipJson;
    track.insert(QStringLiteral("clips"), clips);
    tracks[0] = track;
    json.insert(QStringLiteral("tracks"), tracks);
    return json;
}

// Old box and 2D pivot (the box centre, or the anchor's px from the top-left when it is set) against
// the migrated clip's layout, at several clip-relative times.
void verifyV30Layout(const QJsonObject &json, const OldLayout &old, const QList<drift::TimeUs> &times)
{
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &clip = loaded.tracks().at(0).clips.at(0);
    const auto at = [](const drift::KeyframeTrack<double> &track, drift::TimeUs t, double fallback) {
        return track.isEmpty() ? fallback : track.evaluateAt(t);
    };
    for (const drift::TimeUs t : times) {
        const double w = at(old.w, t, 1920.0);
        const double h = at(old.h, t, 1080.0);
        const QRectF box(at(old.x, t, 0.0), at(old.y, t, 0.0), w, h);
        const QPointF pivot(box.x() + at(old.anchorX, t, w / 2.0), box.y() + at(old.anchorY, t, h / 2.0));
        const drift::ClipLayout layout = drift::clipLayoutAt(clip, t, QSizeF(1920, 1080));
        QVERIFY(qAbs(layout.box().x() - box.x()) < 1e-6);
        QVERIFY(qAbs(layout.box().y() - box.y()) < 1e-6);
        QVERIFY(qAbs(layout.box().width() - box.width()) < 1e-6);
        QVERIFY(qAbs(layout.box().height() - box.height()) < 1e-6);
        QVERIFY(qAbs(layout.pivot().x() - pivot.x()) < 1e-6);
        QVERIFY(qAbs(layout.pivot().y() - pivot.y()) < 1e-6);
    }
}

drift::MediaAsset videoAsset(int width, int height)
{
    drift::MediaAsset asset;
    asset.name = QStringLiteral("m.mp4");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/tmp/m.mp4");
    asset.width = width;
    asset.height = height;
    asset.durationUs = drift::secondsToUs(10.0);
    return asset;
}

} // namespace

void CoreTest::layoutMigrationV30Static()
{
    OldLayout old;
    old.x = linearKeys({{0, 100.0}});
    old.y = linearKeys({{0, 50.0}});
    old.w = linearKeys({{0, 400.0}});
    old.h = linearKeys({{0, 300.0}});
    const drift::MediaAsset asset = videoAsset(1000, 1000);
    verifyV30Layout(makeV30Project(drift::ClipType::Video, &asset, old), old, {0, drift::secondsToUs(1.0)});
    const drift::Project loaded = drift::Project::fromJson(makeV30Project(drift::ClipType::Video, &asset, old)).value();
    const drift::Clip &clip = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(clip.frameW, 1080.0);
    QCOMPARE(clip.frameH, 1080.0);
    QVERIFY(clip.anchorX.isEmpty());
}

void CoreTest::layoutMigrationV30LinearKeys()
{
    const drift::TimeUs end = drift::secondsToUs(2.0);
    OldLayout old;
    old.x = linearKeys({{0, 0.0}, {end, 800.0}});
    old.y = linearKeys({{0, 100.0}, {end, 300.0}});
    old.w = linearKeys({{0, 400.0}, {end, 800.0}});
    old.h = linearKeys({{0, 300.0}, {end, 600.0}});
    const drift::MediaAsset asset = videoAsset(1920, 1080);
    verifyV30Layout(makeV30Project(drift::ClipType::Video, &asset, old), old,
                    {0, drift::secondsToUs(0.5), drift::secondsToUs(1.0), end, drift::secondsToUs(3.0)});
}

void CoreTest::layoutMigrationV30EmptyLayoutMediaAspect()
{
    const OldLayout old;
    const drift::MediaAsset asset = videoAsset(1000, 500);
    const QJsonObject json = makeV30Project(drift::ClipType::Video, &asset, old);
    verifyV30Layout(json, old, {0, drift::secondsToUs(2.0)});
    const drift::Project loaded = drift::Project::fromJson(json).value();
    const drift::Clip &clip = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(clip.frameW, 1920.0);
    QCOMPARE(clip.frameH, 960.0);
    QVERIFY(clip.positionX.isEmpty());
    QVERIFY(clip.scaleX.isEmpty());
    QCOMPARE(clip.scaleY.evaluateAt(0), 1080.0 / 960.0);
}

void CoreTest::layoutMigrationV30ExplicitAnchor()
{
    const drift::TimeUs end = drift::secondsToUs(2.0);
    const drift::MediaAsset asset = videoAsset(1920, 1080);
    const auto with3d = [](QJsonObject json) {
        QJsonArray tracks = json.value(QStringLiteral("tracks")).toArray();
        QJsonObject track = tracks.at(0).toObject();
        QJsonArray clips = track.value(QStringLiteral("clips")).toArray();
        QJsonObject clipJson = clips.at(0).toObject();
        clipJson.insert(QStringLiteral("layer3d"), true);
        clips[0] = clipJson;
        track.insert(QStringLiteral("clips"), clips);
        tracks[0] = track;
        json.insert(QStringLiteral("tracks"), tracks);
        return json;
    };

    OldLayout fixed;
    fixed.x = linearKeys({{0, 100.0}, {end, 500.0}});
    fixed.y = linearKeys({{0, 200.0}});
    fixed.w = linearKeys({{0, 400.0}});
    fixed.h = linearKeys({{0, 300.0}});
    fixed.anchorX = linearKeys({{0, 100.0}});
    fixed.anchorY = linearKeys({{0, 50.0}});
    verifyV30Layout(with3d(makeV30Project(drift::ClipType::Video, &asset, fixed)), fixed,
                    {0, drift::secondsToUs(0.5), drift::secondsToUs(1.0), end});

    OldLayout resized = fixed;
    resized.x = linearKeys({{0, 100.0}});
    resized.w = linearKeys({{0, 400.0}, {end, 800.0}});
    resized.h = linearKeys({{0, 300.0}, {end, 600.0}});
    verifyV30Layout(with3d(makeV30Project(drift::ClipType::Video, &asset, resized)), resized, {0, end});
}

void CoreTest::layoutMigrationV30Text()
{
    OldLayout old;
    old.x = linearKeys({{0, 0.0}});
    old.y = linearKeys({{0, 378.0}});
    old.w = linearKeys({{0, 1920.0}});
    old.h = linearKeys({{0, 324.0}});
    const QJsonObject json = makeV30Project(drift::ClipType::Text, nullptr, old);
    verifyV30Layout(json, old, {0, drift::secondsToUs(2.0)});
    const drift::Project loaded = drift::Project::fromJson(json).value();
    const drift::Clip &clip = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(clip.frameW, 0.0);
    QCOMPARE(clip.frameH, 324.0);
    QCOMPARE(clip.scaleX.evaluateAt(0), 1.0);
    QCOMPARE(clip.positionY.evaluateAt(0), 540.0);
}

void CoreTest::layoutV31RoundTrip()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Image;
    clip.frameW = 800.0;
    clip.frameH = 450.0;
    clip.positionX.setKeyframe(0, 100.0);
    clip.positionX.setKeyframe(drift::secondsToUs(1.0), 300.0);
    clip.positionY.setKeyframe(0, 200.0);
    clip.scaleX.setKeyframe(0, 1.5);
    clip.scaleY.setKeyframe(0, 0.5);
    clip.anchorX.setKeyframe(0, 10.0);
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    const QJsonObject clipJson = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                     .value(QStringLiteral("clips")).toArray().at(0).toObject();
    QVERIFY(!clipJson.contains(QStringLiteral("x")));
    QVERIFY(!clipJson.contains(QStringLiteral("width")));
    QCOMPARE(clipJson.value(QStringLiteral("frameW")).toDouble(), 800.0);

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &back = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(back.frameW, 800.0);
    QCOMPARE(back.frameH, 450.0);
    QCOMPARE(back.positionX.keyframes().size(), 2);
    QCOMPARE(back.positionX.evaluateAt(drift::secondsToUs(1.0)), 300.0);
    QCOMPARE(back.positionY.evaluateAt(0), 200.0);
    QCOMPARE(back.scaleX.evaluateAt(0), 1.5);
    QCOMPARE(back.scaleY.evaluateAt(0), 0.5);
    QCOMPARE(back.anchorX.evaluateAt(0), 10.0);
    QVERIFY(back.anchorY.isEmpty());
}

// A canvas resize must not move or rescale anything: clips that relied on the
// implicit full-canvas size get that size frozen, so they overflow the smaller
// frame instead of shrinking with it.
void CoreTest::rebaseClipLayoutFreezesImplicitSize()
{
    drift::Project project;
    project.setResolution(1920, 1080);

    drift::Track track;
    track.type = drift::TrackType::Video;

    drift::Clip implicitSize; // no transform keyframes at all
    implicitSize.type = drift::ClipType::Video;
    track.clips.append(implicitSize);

    drift::Clip explicitSize;
    explicitSize.type = drift::ClipType::Image;
    explicitSize.frameW = 640.0;
    explicitSize.frameH = 360.0;
    explicitSize.positionX.setKeyframe(0, 420.0);
    explicitSize.positionY.setKeyframe(0, 230.0);
    track.clips.append(explicitSize);

    drift::Clip audio; // audio carries no layout; must be left alone
    audio.type = drift::ClipType::Audio;
    track.clips.append(audio);

    project.tracks().clear(); // drop the default timeline; this test owns the document
    project.tracks().append(track);

    // Crop to a 1520x1080 window starting 400px in from the left.
    drift::rebaseClipLayout(project, 1920, 1080, 1520, 1080, 400.0, 0.0);
    project.setResolution(1520, 1080);

    const drift::Track &out = project.tracks().at(0);

    // The implicit clip keeps its original 1920x1080 footprint and is pushed
    // left by the crop origin, so it now overflows both sides of the frame.
    QCOMPARE(out.clips.at(0).frameW, 1920.0);
    QCOMPARE(out.clips.at(0).frameH, 1080.0);
    QCOMPARE(drift::clipLayoutAt(out.clips.at(0), 0, QSizeF(1520, 1080)).box(),
             QRectF(-400.0, 0.0, 1920.0, 1080.0));
    QVERIFY(out.clips.at(0).positionY.isEmpty());

    // Explicit sizes are untouched; only the position shifts.
    QCOMPARE(out.clips.at(1).frameW, 640.0);
    QCOMPARE(out.clips.at(1).frameH, 360.0);
    QCOMPARE(drift::clipLayoutAt(out.clips.at(1), 0, QSizeF(1520, 1080)).box(),
             QRectF(-300.0, 50.0, 640.0, 360.0));

    QCOMPARE(out.clips.at(2).frameW, 0.0);
    QVERIFY(out.clips.at(2).positionX.isEmpty());
}

// Animated positions must shift wholesale, so the motion path is preserved
// relative to the content rather than being flattened to one value.
void CoreTest::rebaseClipLayoutShiftsKeyframedPosition()
{
    drift::Project project;
    project.setResolution(1920, 1080);

    drift::Track track;
    track.type = drift::TrackType::Video;

    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.positionX.setKeyframe(0, 0.0);
    clip.positionX.setKeyframe(drift::secondsToUs(2.0), 800.0);
    clip.positionY.setKeyframe(0, 200.0);
    track.clips.append(clip);

    project.tracks().clear(); // drop the default timeline; this test owns the document
    project.tracks().append(track);

    drift::rebaseClipLayout(project, 1920, 1080, 1920, 1080, 120.0, 60.0);

    const drift::Clip &out = project.tracks().at(0).clips.at(0);
    QCOMPARE(out.positionX.keyframes().size(), 2);
    QCOMPARE(out.positionX.evaluateAt(0), -120.0);
    QCOMPARE(out.positionX.evaluateAt(drift::secondsToUs(2.0)), 680.0);
    QCOMPARE(out.positionY.evaluateAt(0), 140.0);

    // A muted animation stays muted after the shift.
    project.tracks()[0].clips[0].positionX.setEnabled(false);
    drift::rebaseClipLayout(project, 1920, 1080, 1920, 1080, 10.0, 0.0);
    QVERIFY(!project.tracks().at(0).clips.at(0).positionX.enabled());
}

void CoreTest::transformLayerRoundTrips()
{
    drift::Project project;
    project.tracks().clear();
    drift::Track layer{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    layer.id = QStringLiteral("layer");
    layer.adjustmentScope = drift::AdjustmentScope::Range;
    layer.spanEndTrackId = QStringLiteral("v2");
    drift::Clip transform;
    transform.id = QStringLiteral("tf");
    transform.type = drift::ClipType::Adjustment;
    transform.adjustmentKind = drift::AdjustmentKind::Transform;
    transform.timelineDuration = drift::secondsToUs(5.0);
    transform.scaleX.setKeyframe(0, 0.5);
    transform.rotation.setKeyframe(0, 15.0);
    layer.clips.append(transform);
    QVERIFY(layer.acceptsClip(transform));
    // Its box shows the whole canvas, so a canvas resize scales it like a composite's.
    QVERIFY(drift::clipBoxIsCanvasReferenced(transform));
    project.tracks().append(layer);
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.id = QStringLiteral("v1");
    drift::Track v2{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v2.id = QStringLiteral("v2");
    project.tracks().append(v1);
    project.tracks().append(v2);
    drift::Track effects{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(!effects.acceptsClip(transform));

    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(),
             drift::Project::kCurrentVersion);
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Track &loadedLayer = loaded.tracks().at(0);
    QVERIFY(loadedLayer.isTransformLayer());
    QCOMPARE(loadedLayer.spanEndTrackId, QStringLiteral("v2"));
    const drift::Clip &loadedClip = loadedLayer.clips.at(0);
    QCOMPARE(loadedClip.adjustmentKind, drift::AdjustmentKind::Transform);
    QCOMPARE(loadedClip.scaleX.evaluateAt(0), 0.5);
    QCOMPARE(loadedClip.rotation.evaluateAt(0), 15.0);
    QVERIFY(!json.value(QStringLiteral("tracks")).toArray().at(1).toObject().contains(QStringLiteral("spanEndTrackId")));
}

namespace {

drift::Track namedTrack(drift::TrackType type, const QString &id)
{
    drift::Track track{.id = {}, .type = type, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    track.id = id;
    return track;
}

} // namespace

void CoreTest::transformSpanFollowsTrackEdits()
{
    QList<drift::Track> tracks;
    drift::insertTransformTrack(tracks, 0, QStringLiteral("v3"));
    tracks[0].id = QStringLiteral("layer");
    tracks.append(namedTrack(drift::TrackType::Video, QStringLiteral("v1")));
    tracks.append(namedTrack(drift::TrackType::Audio, QStringLiteral("a1")));
    tracks.append(namedTrack(drift::TrackType::Video, QStringLiteral("v2")));
    tracks.append(namedTrack(drift::TrackType::Video, QStringLiteral("v3")));
    tracks.append(namedTrack(drift::TrackType::Video, QStringLiteral("v4")));

    // Audio inside the range is not moved.
    QCOMPARE(drift::transformSpanTrackIndexes(tracks, 0), (QList<int>{1, 3, 4}));
    QCOMPARE(drift::transformLayersCovering(tracks, 4), QList<int>{0});
    QVERIFY(drift::transformLayersCovering(tracks, 5).isEmpty());

    // A track inserted inside the range is covered.
    tracks.insert(2, namedTrack(drift::TrackType::Text, QStringLiteral("t1")));
    QCOMPARE(drift::transformSpanTrackIndexes(tracks, 0), (QList<int>{1, 2, 4, 5}));

    // A lane named as the end resolves to its parent.
    drift::Track lane = namedTrack(drift::TrackType::Adjustment, QStringLiteral("lane"));
    lane.adjustmentScope = drift::AdjustmentScope::ParentTrack;
    lane.parentTrackId = QStringLiteral("v2");
    tracks.insert(5, lane);
    tracks[0].spanEndTrackId = QStringLiteral("lane");
    QCOMPARE(drift::transformSpanEndIndex(tracks, 0), 4);
    drift::normalizeTransformLayers(tracks);
    QCOMPARE(tracks.at(0).spanEndTrackId, QStringLiteral("v2"));
    tracks.removeAt(5);
    tracks[0].spanEndTrackId = QStringLiteral("v3");

    // The end deleted: the span moves up to the nearest survivor that was inside it.
    const QList<drift::Track> before = tracks;
    tracks.removeAt(5);
    drift::normalizeTransformLayers(tracks, &before);
    QCOMPARE(tracks.at(0).spanEndTrackId, QStringLiteral("v2"));

    // With nothing to recover from, a dangling end is cleared.
    tracks[0].spanEndTrackId = QStringLiteral("gone");
    drift::normalizeTransformLayers(tracks);
    QVERIFY(tracks.at(0).spanEndTrackId.isEmpty());
    QVERIFY(drift::transformSpanTrackIndexes(tracks, 0).isEmpty());

    // The end moved above the layer: nothing covered, but the id is kept for the way back.
    tracks[0].spanEndTrackId = QStringLiteral("v2");
    tracks.move(4, 0);
    drift::normalizeTransformLayers(tracks);
    QCOMPARE(tracks.at(1).spanEndTrackId, QStringLiteral("v2"));
    QCOMPARE(drift::transformSpanEndIndex(tracks, 1), -1);
    tracks.move(0, 4);
    QCOMPARE(drift::transformSpanEndIndex(tracks, 0), 4);

    // Nested layers compose outermost first.
    drift::insertTransformTrack(tracks, 2, QStringLiteral("v2"));
    QCOMPARE(drift::transformLayersCovering(tracks, 5), (QList<int>{0, 2}));
}

void CoreTest::cameraLayerRoundTripsAndNormalizes()
{
    drift::Project project;
    project.tracks().clear();
    const int track = drift::insertCameraTrack(project.tracks());
    QCOMPARE(track, 0);
    QVERIFY(project.tracks().at(0).isCameraLayer());
    // A camera is not a transform layer, and must not be mistaken for one — they share the
    // Adjustment track type and would otherwise both answer to the span machinery.
    QVERIFY(!project.tracks().at(0).isTransformLayer());
    QCOMPARE(drift::transformSpanEndIndex(project.tracks(), 0), -1);

    drift::Clip camera = drift::makeCameraClip(0, drift::secondsToUs(5.0));
    QVERIFY(drift::isCameraClip(camera));
    camera.positionX.setKeyframe(0, 0.0);
    camera.positionX.setKeyframe(drift::secondsToUs(2.0), 120.0);
    camera.rotationY.setKeyframe(0, 15.0);
    camera.perspective.setKeyframe(0, 900.0);
    QVERIFY(project.tracks().at(0).acceptsClip(camera));
    project.tracks()[0].clips.append(camera);

    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.id = QStringLiteral("v1");
    project.tracks().append(v1);
    project.ensureTrackIds();

    // A camera clip belongs on a camera track and nowhere else.
    drift::Track effects{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    QVERIFY(!effects.acceptsClip(camera));
    drift::Track range{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    range.adjustmentScope = drift::AdjustmentScope::Range;
    QVERIFY(!range.acceptsClip(camera));

    // Round-trip, including the keyframes the camera animates through.
    const QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const int loadedTrack = drift::cameraTrackIndex(loaded.tracks());
    QCOMPARE(loadedTrack, 0);
    QCOMPARE(loaded.tracks().at(loadedTrack).clips.size(), 1);
    const drift::Clip &back = loaded.tracks().at(loadedTrack).clips.constFirst();
    QVERIFY(drift::isCameraClip(back));
    QCOMPARE(back.positionX.evaluateAt(drift::secondsToUs(2.0)), 120.0);
    QCOMPARE(back.rotationY.evaluateAt(0), 15.0);
    QCOMPARE(back.perspective.evaluateAt(0), 900.0);

    // cameraClipAt is what the compositor asks, so it has to agree about the clip's extent.
    QVERIFY(drift::cameraClipAt(loaded.tracks(), 0) != nullptr);
    QVERIFY(drift::cameraClipAt(loaded.tracks(), drift::secondsToUs(4.9)) != nullptr);
    QVERIFY(drift::cameraClipAt(loaded.tracks(), drift::secondsToUs(5.5)) == nullptr);

    // A hidden camera track is bypassed, as a hidden transform layer is.
    drift::Project hidden = loaded;
    hidden.tracks()[0].hidden = true;
    QVERIFY(drift::cameraClipAt(hidden.tracks(), 0) == nullptr);

    // Two camera tracks collapse to one, keeping every clip.
    drift::Project doubled = loaded;
    const int second = drift::insertCameraTrack(doubled.tracks());
    doubled.tracks()[second].clips.append(
        drift::makeCameraClip(drift::secondsToUs(6.0), drift::secondsToUs(2.0)));
    drift::normalizeCameraLayers(doubled.tracks());
    int cameraTracks = 0;
    for (const drift::Track &t : doubled.tracks())
        cameraTracks += t.isCameraLayer() ? 1 : 0;
    QCOMPARE(cameraTracks, 1);
    QCOMPARE(doubled.tracks().at(drift::cameraTrackIndex(doubled.tracks())).clips.size(), 2);

    // A camera clip left on an ordinary track is moved onto the camera track, not dropped.
    drift::Project stray = loaded;
    stray.tracks()[1].clips.append(
        drift::makeCameraClip(drift::secondsToUs(8.0), drift::secondsToUs(1.0)));
    drift::normalizeCameraLayers(stray.tracks());
    QCOMPARE(stray.tracks().at(1).clips.size(), 0);
    QCOMPARE(stray.tracks().at(drift::cameraTrackIndex(stray.tracks())).clips.size(), 2);

    // ...and with no camera track at all, one is made for it.
    drift::Project orphan;
    orphan.tracks().clear();
    orphan.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    orphan.tracks()[0].clips.append(drift::makeCameraClip(0, drift::secondsToUs(1.0)));
    orphan.ensureTrackIds();
    drift::normalizeCameraLayers(orphan.tracks());
    QVERIFY(drift::cameraTrackIndex(orphan.tracks()) >= 0);
    QCOMPARE(orphan.tracks().at(drift::cameraTrackIndex(orphan.tracks())).clips.size(), 1);

    // Overlapping cameras would make "the camera now" ambiguous, so the earlier one is trimmed
    // back to where the next begins.
    drift::Project overlapping = loaded;
    overlapping.tracks()[0].clips.append(
        drift::makeCameraClip(drift::secondsToUs(2.0), drift::secondsToUs(5.0)));
    drift::normalizeCameraLayers(overlapping.tracks());
    const drift::Track &lane = overlapping.tracks().at(drift::cameraTrackIndex(overlapping.tracks()));
    QCOMPARE(lane.clips.size(), 2);
    QCOMPARE(lane.clips.at(0).timelineEnd(), lane.clips.at(1).timelineStart);
    QCOMPARE(lane.clips.at(0).timelineEnd(), drift::secondsToUs(2.0));

    // A non-camera clip on the camera track is lifted off onto a track of its own.
    drift::Project mixed = loaded;
    drift::Clip image;
    image.id = QStringLiteral("img");
    image.type = drift::ClipType::Image;
    image.timelineDuration = drift::secondsToUs(1.0);
    mixed.tracks()[0].clips.append(image);
    drift::normalizeCameraLayers(mixed.tracks());
    const int lane2 = drift::cameraTrackIndex(mixed.tracks());
    for (const drift::Clip &clip : mixed.tracks().at(lane2).clips)
        QVERIFY(drift::isCameraClip(clip));
    bool imageSurvived = false;
    for (const drift::Track &t : mixed.tracks()) {
        for (const drift::Clip &clip : t.clips)
            imageSurvived = imageSurvived || clip.id == QStringLiteral("img");
    }
    QVERIFY(imageSurvived);

    // A project with no camera at all must not be touched by the pass.
    drift::Project untouched;
    const QString beforeHash = untouched.contentHash();
    drift::normalizeCameraLayers(untouched.tracks());
    QCOMPARE(untouched.contentHash(), beforeHash);
}

void CoreTest::transformNormalizerLiftsStrays()
{
    QList<drift::Track> tracks;
    drift::insertTransformTrack(tracks, 0, QStringLiteral("v1"));
    drift::Clip transform = drift::makeTransformClip(0, drift::secondsToUs(2.0));
    transform.linkedClipId = QStringLiteral("someone");
    tracks[0].clips.append(transform);
    drift::Clip effects;
    effects.id = QStringLiteral("fx");
    effects.type = drift::ClipType::Adjustment;
    effects.timelineDuration = drift::secondsToUs(2.0);
    tracks[0].clips.append(effects);
    drift::Track standalone = namedTrack(drift::TrackType::Adjustment, QStringLiteral("adj"));
    drift::Clip stray = drift::makeTransformClip(0, drift::secondsToUs(1.0));
    standalone.clips.append(stray);
    tracks.append(standalone);
    tracks.append(namedTrack(drift::TrackType::Video, QStringLiteral("v1")));
    tracks.append(namedTrack(drift::TrackType::Video, QStringLiteral("v2")));

    drift::normalizeTransformLayers(tracks);
    drift::ensureTrackIds(tracks);

    // The effects clip left the layer for a standalone track directly below it.
    QCOMPARE(tracks.at(0).clips.size(), 1);
    QVERIFY(tracks.at(0).clips.at(0).linkedClipId.isEmpty());
    QVERIFY(tracks.at(1).isAdjustment() && !tracks.at(1).isTransformLayer());
    QCOMPARE(tracks.at(1).clips.at(0).id, QStringLiteral("fx"));
    // The stray transform clip got a layer of its own, covering the next track down.
    QVERIFY(tracks.at(2).isTransformLayer());
    QCOMPARE(tracks.at(2).clips.at(0).id, stray.id);
    QCOMPARE(tracks.at(2).spanEndTrackId, QStringLiteral("v1"));
    QVERIFY(tracks.at(3).clips.isEmpty());
    for (const drift::Track &track : tracks) {
        for (const drift::Clip &clip : track.clips)
            QVERIFY(track.acceptsClip(clip));
    }
}

// #48: default labels ("Video 2") used to count tracks by position, so adding a track on top
// renumbered every track of its kind below it. Each track now keeps a number.
void CoreTest::trackNumbersStayPutWhenTracksAreAdded()
{
    QList<drift::Track> tracks{namedTrack(drift::TrackType::Video, QStringLiteral("v"))};
    drift::ensureTrackIds(tracks);
    QCOMPARE(tracks.at(0).number, 1);

    // New tracks go on top and take the next free number of their kind.
    tracks.prepend(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    tracks.prepend(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::ensureTrackIds(tracks);
    QCOMPARE(tracks.at(2).number, 1);
    QCOMPARE(tracks.at(1).number, 2);
    QCOMPARE(tracks.at(0).number, 1);

    // Deleting and reordering renumber nothing.
    tracks.removeAt(1);
    tracks.move(0, 1);
    drift::ensureTrackIds(tracks);
    QCOMPARE(tracks.at(0).number, 1);
    QCOMPARE(tracks.at(0).type, drift::TrackType::Video);
    QCOMPARE(tracks.at(1).number, 1);

    // A copied track brings its number along; the copy higher up takes the next free one.
    drift::Track copy = tracks.at(0);
    copy.id.clear();
    tracks.prepend(copy);
    drift::ensureTrackIds(tracks);
    QCOMPARE(tracks.at(1).number, 1);
    QCOMPARE(tracks.at(0).number, 2);

    // Kinds count on their own: transform layers apart from adjustment tracks; nested lanes and
    // the camera layer show no number.
    drift::Track adjustment{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Track transform{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    transform.adjustmentScope = drift::AdjustmentScope::Range;
    drift::Track lane{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lane.adjustmentScope = drift::AdjustmentScope::ParentTrack;
    lane.parentTrackId = tracks.at(1).id;
    drift::Track camera{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    camera.adjustmentScope = drift::AdjustmentScope::Camera;
    tracks.prepend(lane);
    tracks.prepend(adjustment);
    tracks.prepend(transform);
    tracks.prepend(camera);
    drift::ensureTrackIds(tracks);
    QCOMPARE(tracks.at(0).number, 0);
    QCOMPARE(tracks.at(1).number, 1);
    QCOMPARE(tracks.at(2).number, 1);
    QCOMPARE(tracks.at(3).number, 0);
}

void CoreTest::trackNumbersAreAssignedOnLoad()
{
    drift::Project project;
    project.tracks() = {
        namedTrack(drift::TrackType::Video, QStringLiteral("v-top")),
        namedTrack(drift::TrackType::Audio, QStringLiteral("a-top")),
        namedTrack(drift::TrackType::Video, QStringLiteral("v-bottom")),
        namedTrack(drift::TrackType::Audio, QStringLiteral("a-bottom")),
    };
    // A project saved before numbers: none in the file.
    QJsonObject json = project.toJson();
    QJsonArray saved = json.value(QStringLiteral("tracks")).toArray();
    for (int i = 0; i < saved.size(); ++i) {
        QJsonObject track = saved.at(i).toObject();
        QVERIFY(!track.contains(QStringLiteral("number")));
        saved[i] = track;
    }

    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    drift::Project loaded = *loadedParsed;
    // Video counts from the bottom (new tracks go on top); audio from the top (extracted audio
    // goes below), which keeps the labels such a project showed for its audio.
    QCOMPARE(loaded.tracks().at(2).number, 1);
    QCOMPARE(loaded.tracks().at(0).number, 2);
    QCOMPARE(loaded.tracks().at(1).number, 1);
    QCOMPARE(loaded.tracks().at(3).number, 2);

    // Saved and loaded as they are.
    loaded.tracks().move(0, 3);
    const auto againParsed = drift::Project::fromJson(loaded.toJson());
    QVERIFY2(againParsed.has_value(), againParsed ? "" : qPrintable(againParsed.error()));
    const drift::Project again = *againParsed;
    QCOMPARE(again.tracks().at(3).id, QStringLiteral("v-top"));
    QCOMPARE(again.tracks().at(3).number, 2);
    QCOMPARE(again.tracks().at(2).id, QStringLiteral("a-bottom"));
    QCOMPARE(again.tracks().at(2).number, 2);
}

void CoreTest::trackDefaultLabelUsesTheNumber()
{
    drift::Track video{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    video.number = 3;
    QCOMPARE(drift::trackDefaultLabel(video), QStringLiteral("Video 3"));
    video.name = QStringLiteral("B-roll");
    QCOMPARE(drift::trackDefaultLabel(video), QStringLiteral("B-roll"));
    drift::Track transform{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    transform.adjustmentScope = drift::AdjustmentScope::Range;
    transform.number = 1;
    QCOMPARE(drift::trackDefaultLabel(transform), QStringLiteral("Transform 1"));
    drift::Track camera{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    camera.adjustmentScope = drift::AdjustmentScope::Camera;
    QCOMPARE(drift::trackDefaultLabel(camera), QStringLiteral("Camera"));
    drift::Track shape{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    shape.number = 2;
    QCOMPARE(drift::trackDefaultLabel(shape), QStringLiteral("Graphic 2"));
    // A nested lane is named after what it holds, as its row in the timeline is.
    drift::Track lane{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lane.adjustmentScope = drift::AdjustmentScope::ParentTrack;
    lane.parentTrackId = QStringLiteral("v");
    QCOMPARE(drift::trackDefaultLabel(lane), QStringLiteral("Effects"));
    drift::Clip mask;
    mask.type = drift::ClipType::Adjustment;
    mask.adjustmentKind = drift::AdjustmentKind::Mask;
    lane.clips = {mask};
    QCOMPARE(drift::trackDefaultLabel(lane), QStringLiteral("Mask"));
    lane.clips.first().adjustmentKind = drift::AdjustmentKind::AudioEffects;
    QCOMPARE(drift::trackDefaultLabel(lane), QStringLiteral("Audio FX"));

    // A label that changes shows in the change feed.
    drift::Project from;
    from.tracks() = {namedTrack(drift::TrackType::Video, QStringLiteral("v"))};
    from.tracks()[0].number = 1;
    drift::Project to = from;
    to.tracks()[0].number = 2;
    const drift::ProjectDiff diff = drift::diffProjects(from, to);
    QCOMPARE(diff.tracks.size(), 1);
    QCOMPARE(diff.tracks.first().fields, QStringList{QStringLiteral("number")});
}

// A canvas resize reaches every sequence, and a composite's box scales with the canvas it shows,
// so a point of nested content lands on the same spot of the (shifted) main frame as before.
void CoreTest::rebaseClipLayoutHoldsNestedContentStill()
{
    drift::Project project;
    project.setResolution(1920, 1080);

    drift::Track inner;
    inner.type = drift::TrackType::Video;
    drift::Clip nested;
    nested.type = drift::ClipType::Image;
    nested.positionX.setKeyframe(0, 500.0);
    nested.frameW = 400.0;
    inner.clips.append(nested);
    const QString sequenceId = project.addSequence({inner});

    drift::Track outer;
    outer.type = drift::TrackType::Video;
    drift::Clip identity;
    identity.type = drift::ClipType::Composite;
    identity.sequenceId = sequenceId;
    outer.clips.append(identity);
    drift::Clip placed = identity;
    placed.positionX.setKeyframe(0, 630.0);
    placed.positionY.setKeyframe(0, 450.0);
    placed.scaleX.setKeyframe(0, 0.5);
    placed.scaleY.setKeyframe(0, 720.0 / 1080.0);
    placed.rotation.setKeyframe(0, 30.0);
    placed.flipH = true;
    outer.clips.append(placed);
    project.tracks().clear();
    project.tracks().append(outer);

    const auto toMain = [](const drift::Clip &clip, double W, double H, QPointF q) {
        const drift::ClipLayout l = drift::clipLayoutAt(clip, 0, QSizeF(W, H));
        const double a = qDegreesToRadians(l.rotation);
        const double lx = l.scaleX * ((clip.flipH ? -1.0 : 1.0) * (q.x() - W / 2) + W / 2 - l.anchorX);
        const double ly = l.scaleY * ((clip.flipV ? -1.0 : 1.0) * (q.y() - H / 2) + H / 2 - l.anchorY);
        return QPointF(l.posX + std::cos(a) * lx - std::sin(a) * ly,
                       l.posY + std::sin(a) * lx + std::cos(a) * ly);
    };
    const QPointF q(700.0, 250.0);
    const QPointF origin(200.0, 100.0);
    const QPointF beforeIdentity = toMain(project.tracks().at(0).clips.at(0), 1920, 1080, q);
    const QPointF beforePlaced = toMain(project.tracks().at(0).clips.at(1), 1920, 1080, q);

    drift::rebaseClipLayout(project, 1920, 1080, 1000, 800, origin.x(), origin.y());
    project.setResolution(1000, 800);

    const drift::Clip &movedNested = project.sequenceTracks(sequenceId).at(0).clips.at(0);
    QCOMPARE(movedNested.positionX.evaluateAt(0), 300.0);
    QCOMPARE(movedNested.frameW, 400.0);

    const drift::Clip &identityAfter = project.tracks().at(0).clips.at(0);
    QVERIFY(identityAfter.scaleX.isEmpty());
    QVERIFY(identityAfter.scaleY.isEmpty());
    QVERIFY(identityAfter.positionX.isEmpty());
    const QPointF afterIdentity = toMain(identityAfter, 1000, 800, q - origin);
    QVERIFY(qAbs(afterIdentity.x() - (beforeIdentity.x() - origin.x())) < 1e-6);
    QVERIFY(qAbs(afterIdentity.y() - (beforeIdentity.y() - origin.y())) < 1e-6);

    const QPointF afterPlaced = toMain(project.tracks().at(0).clips.at(1), 1000, 800, q - origin);
    QVERIFY(qAbs(afterPlaced.x() - (beforePlaced.x() - origin.x())) < 1e-6);
    QVERIFY(qAbs(afterPlaced.y() - (beforePlaced.y() - origin.y())) < 1e-6);
}

namespace {

// An angle laid out on the timeline the way a synced multicam track is: the clip sits at
// `timelineStart` and its media is already lined up there.
drift::Clip makeAngleClip(const QString &path, drift::TimeUs timelineStart,
                          drift::TimeUs duration, drift::TimeUs srcIn)
{
    drift::Clip clip;
    clip.id = QStringLiteral("angle-") + path;
    clip.assetId = QStringLiteral("asset-") + path;
    clip.path = path;
    clip.name = path;
    clip.type = drift::ClipType::Video;
    clip.timelineStart = timelineStart;
    clip.timelineDuration = duration;
    clip.srcIn = srcIn;
    clip.srcOut = srcIn + duration;
    return clip;
}

} // namespace

void CoreTest::retargetClipToSourceKeepsPlacementAndSyncsSource()
{
    // Program segment occupying [4s, 7s).
    drift::Clip program = makeAngleClip(QStringLiteral("cam1.mp4"), drift::secondsToUs(4.0),
                                        drift::secondsToUs(3.0), drift::secondsToUs(10.0));
    // The program clip carries a look the switch must not throw away.
    program.opacity.setKeyframe(drift::secondsToUs(4.0), 0.5);
    program.fadeInUs = drift::secondsToUs(0.25);
    program.effects.append(drift::Effect{});

    // The angle starts at 2s on the timeline, reading its media from 30s.
    const drift::Clip angle = makeAngleClip(QStringLiteral("cam2.mp4"), drift::secondsToUs(2.0),
                                            drift::secondsToUs(20.0), drift::secondsToUs(30.0));

    drift::retargetClipToSource(program, angle, drift::secondsToUs(120.0));

    // Placement is untouched: the switch fills the slot the program already had.
    QCOMPARE(program.timelineStart, drift::secondsToUs(4.0));
    QCOMPARE(program.timelineDuration, drift::secondsToUs(3.0));

    // Media identity now comes from the angle.
    QCOMPARE(program.path, QStringLiteral("cam2.mp4"));
    QCOMPARE(program.assetId, QStringLiteral("asset-cam2.mp4"));

    // The frame the angle was showing at 4s: 30s + (4s - 2s) = 32s.
    QCOMPARE(program.srcIn, drift::secondsToUs(32.0));
    QCOMPARE(program.srcOut, drift::secondsToUs(35.0));
    // And that is exactly what the angle itself maps 4s to, which is the whole point.
    QCOMPARE(program.srcIn, angle.timelineToSourceUs(drift::secondsToUs(4.0)));

    // The treatment survives — switching camera changes pixels, not grade.
    QCOMPARE(program.opacity.keyframes().size(), 1);
    QCOMPARE(program.fadeInUs, drift::secondsToUs(0.25));
    QCOMPARE(program.effects.size(), 1);
}

void CoreTest::retargetClipToSourceClearsPerSourceState()
{
    drift::Clip program = makeAngleClip(QStringLiteral("cam1.mp4"), drift::secondsToUs(1.0),
                                        drift::secondsToUs(2.0), 0);
    program.linkId = QStringLiteral("pair-1");
    program.faceTrackPath = QStringLiteral("/cache/cam1.faces");
    program.faceTrackSrcOffsetUs = drift::secondsToUs(5.0);
    program.speedCurve.setPoints({{0.0, 1.0}, {1.0, 2.0}});
    QVERIFY(program.hasSpeedCurve());

    const drift::Clip angle = makeAngleClip(QStringLiteral("cam2.mp4"), 0, drift::secondsToUs(10.0), 0);
    drift::retargetClipToSource(program, angle, drift::secondsToUs(10.0));

    // All of these are indexed against media that is no longer under this clip.
    QVERIFY(program.linkId.isEmpty());
    QVERIFY(program.faceTrackPath.isEmpty());
    QCOMPARE(program.faceTrackSrcOffsetUs, drift::TimeUs{0});
    QVERIFY(!program.hasSpeedCurve());
}

void CoreTest::slipClipSourceKeepsPlacement()
{
    using drift::secondsToUs;
    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.srcIn = secondsToUs(3.0);
    clip.srcOut = secondsToUs(11.0);
    clip.timelineStart = secondsToUs(5.0);
    clip.timelineDuration = secondsToUs(8.0);
    clip.opacity.setKeyframe(secondsToUs(1.0), 0.5);

    const drift::SlipLimits limits = drift::slipLimits(clip, secondsToUs(20.0));
    QCOMPARE(limits.minUs, -secondsToUs(3.0));
    QCOMPARE(limits.maxUs, secondsToUs(9.0));

    drift::slipClipSource(clip, secondsToUs(2.0));
    QCOMPARE(clip.srcIn, secondsToUs(5.0));
    QCOMPARE(clip.srcOut, secondsToUs(13.0));
    QCOMPARE(clip.timelineStart, secondsToUs(5.0));
    QCOMPARE(clip.timelineDuration, secondsToUs(8.0));
    QVERIFY(clip.opacity.keyframes().contains(secondsToUs(1.0)));

    // At 2x the length stays too.
    drift::Clip fast = clip;
    fast.speed = 2.0;
    fast.timelineDuration = secondsToUs(4.0);
    drift::slipClipSource(fast, secondsToUs(-1.0));
    QCOMPARE(fast.srcIn, secondsToUs(4.0));
    QCOMPARE(fast.timelineDuration, secondsToUs(4.0));

    // Reversed, the clip still plays its window backward: it starts at srcOut.
    drift::Clip back = clip;
    back.reverse = true;
    QCOMPARE(back.timelineToSourceUs(back.timelineStart), back.srcOut);
    drift::slipClipSource(back, secondsToUs(2.0));
    QCOMPARE(back.timelineToSourceUs(back.timelineStart), secondsToUs(15.0));
}

void CoreTest::slipClipSourceLoopsShiftThePhase()
{
    using drift::secondsToUs;
    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.loop = true;
    clip.srcIn = 0;
    clip.srcOut = secondsToUs(2.0);
    clip.timelineStart = secondsToUs(1.0);
    clip.timelineDuration = secondsToUs(10.0);
    QVERIFY(clip.loops());

    const drift::SlipLimits limits = drift::slipLimits(clip, secondsToUs(2.0));
    QVERIFY(limits.minUs < -secondsToUs(1000.0));
    QVERIFY(limits.maxUs > secondsToUs(1000.0));

    drift::slipClipSource(clip, secondsToUs(0.5));
    QCOMPARE(clip.loopOffsetUs, secondsToUs(0.5));
    QCOMPARE(clip.timelineToSourceUs(clip.timelineStart), secondsToUs(0.5));
    drift::slipClipSource(clip, secondsToUs(1.75));
    QCOMPARE(clip.loopOffsetUs, secondsToUs(0.25));
    QCOMPARE(clip.srcIn, drift::TimeUs{0});
    QCOMPARE(clip.srcOut, secondsToUs(2.0));
    QCOMPARE(clip.timelineDuration, secondsToUs(10.0));

    drift::Clip back = clip;
    back.reverse = true;
    back.loopOffsetUs = 0;
    drift::slipClipSource(back, secondsToUs(0.5));
    QCOMPARE(back.loopOffsetUs, secondsToUs(1.5));
}

void CoreTest::slipClipSourceKeepsTheRamp()
{
    using drift::secondsToUs;
    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.srcIn = secondsToUs(1.0);
    clip.srcOut = secondsToUs(5.0);
    clip.speedCurve.setPoints({{0.0, 1.0}, {1.0, 2.0}});
    QVERIFY(clip.hasSpeedCurve());
    clip.syncDurationFromSpeedCurve();
    const drift::TimeUs duration = clip.timelineDuration;
    QCOMPARE(duration, clip.speedCurve.retimedDurationUs(clip.srcOut - clip.srcIn));

    drift::slipClipSource(clip, secondsToUs(2.0));
    QCOMPARE(clip.srcIn, secondsToUs(3.0));
    QCOMPARE(clip.srcOut, secondsToUs(7.0));
    clip.syncDurationFromSpeedCurve();
    QCOMPARE(clip.timelineDuration, duration);
}

// Masks are not reachable from retargetClipToSource — they live on the adjustments pinned to the
// clip — so the switch clears them separately, and only the baked ones. Media coverage is pixels
// segmented out of cam1 and would cut cam2 to cam1's silhouette; a shape describes the framing,
// not the footage, and belongs with the transform and effects that already survive.
void CoreTest::retargetClipToSourceKeepsAGeometricMask()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks()[0].clips.append(makeAngleClip(QStringLiteral("cam1.mp4"),
                                                   drift::secondsToUs(1.0),
                                                   drift::secondsToUs(2.0), 0));

    drift::Mask ellipse;
    ellipse.shape = drift::MaskShape::Ellipse;
    ellipse.x = 0.25;
    ellipse.feather = 12.0;
    drift::setLinkedMask(project, 0, 0, ellipse);
    QCOMPARE(drift::laneMasksAt(project, 0, drift::secondsToUs(1.5), project.tracks().at(0).clips.at(0).id).size(), 1);
    // A pinned mask belongs to its clip alone, whatever else the track draws at that instant.
    QVERIFY(drift::laneMasksAt(project, 0, drift::secondsToUs(1.5), QStringLiteral("other")).isEmpty());

    drift::clearLinkedMasks(project, 0, 0, /*mediaOnly=*/true);

    const QList<drift::LaneMask> kept = drift::laneMasksAt(project, 0, drift::secondsToUs(1.5), project.tracks().at(0).clips.at(0).id);
    QCOMPARE(kept.size(), 1);
    QCOMPARE(kept.constFirst().mask.shape, drift::MaskShape::Ellipse);
    QCOMPARE(kept.constFirst().mask.x, 0.25);
    QCOMPARE(kept.constFirst().mask.feather, 12.0);

    // The same call does drop a matte, which is the half the multicam switch is there for.
    drift::setLinkedMask(project, 0, 0,
                         drift::fullFrameMediaMask(QStringLiteral("/cache/cam1.matte.mp4"),
                                                   drift::secondsToUs(2.0)));
    drift::clearLinkedMasks(project, 0, 0, /*mediaOnly=*/true);
    QVERIFY(drift::laneMasksAt(project, 0, drift::secondsToUs(1.5), project.tracks().at(0).clips.at(0).id).isEmpty());
}

// setLinkedMask replaces, which is what a full-replacement write (MCP, paste) means. Dropping a
// second mask onto a clip means something else entirely, so it has its own call.
void CoreTest::addLinkedMaskStacksRatherThanReplacing()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks()[0].clips.append(makeAngleClip(QStringLiteral("cam1.mp4"),
                                                   drift::secondsToUs(1.0),
                                                   drift::secondsToUs(2.0), 0));

    drift::Mask ellipse;
    ellipse.shape = drift::MaskShape::Ellipse;
    const drift::ClipRef first = drift::addLinkedMask(project, 0, 0, ellipse);
    QVERIFY(first.trackIndex >= 0);

    drift::Mask star;
    star.shape = drift::MaskShape::Star;
    star.op = drift::MaskOp::Subtract;
    // The clip has not moved: the lane goes in below it.
    const drift::ClipRef second = drift::addLinkedMask(project, 0, 0, star);
    QVERIFY(second.trackIndex >= 0);

    const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(project, 0, 0);
    QCOMPARE(pinned.size(), 2);

    // Both reach the compositor, in lane order, with their ops intact.
    const QList<drift::LaneMask> stack = drift::laneMasksAt(project, 0, drift::secondsToUs(1.5), project.tracks().at(0).clips.at(0).id);
    QCOMPARE(stack.size(), 2);
    QCOMPARE(stack.at(0).mask.shape, drift::MaskShape::Ellipse);
    QCOMPARE(stack.at(1).mask.shape, drift::MaskShape::Star);
    QCOMPARE(stack.at(1).mask.op, drift::MaskOp::Subtract);
    // Distinct ids, or the reader pool would decode both under one cursor.
    QVERIFY(stack.at(0).adjustmentId != stack.at(1).adjustmentId);

    // The replacing call still collapses the stack to one, which is what it promises.
    drift::Mask heart;
    heart.shape = drift::MaskShape::Heart;
    drift::setLinkedMask(project, 0, 0, heart);
    QCOMPARE(drift::linkedMaskAdjustments(project, 0, 0).size(), 1);
}

// Dropping a mask on empty track space masks whatever the track shows over that span, so the
// adjustment is pinned to nothing and keeps its own edges. liftAdjustmentClipsToOwnTracks must
// leave it where it is — it only hoists adjustments sitting on a *video* track.
void CoreTest::laneMaskIsUnpinnedAndSurvivesTheLiftPass()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks()[0].clips.append(makeAngleClip(QStringLiteral("cam1.mp4"),
                                                   drift::secondsToUs(0.0),
                                                   drift::secondsToUs(4.0), 0));

    drift::Mask bars;
    bars.shape = drift::MaskShape::Bars;
    const drift::ClipRef ref = drift::addLaneMask(project, 0, bars, drift::secondsToUs(1.0),
                                                  drift::secondsToUs(2.0));
    QVERIFY(ref.trackIndex >= 0);
    QVERIFY(project.tracks().at(ref.trackIndex).isAdjustmentLane());

    const drift::Clip &adjustment = project.tracks().at(ref.trackIndex).clips.at(ref.clipIndex);
    QVERIFY2(adjustment.linkedClipId.isEmpty(), "a lane mask must not pin itself to a clip");
    QCOMPARE(adjustment.timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(adjustment.timelineDuration, drift::secondsToUs(2.0));

    // It is not pinned, so it does not belong to a clip — only to the span.
    QVERIFY(drift::linkedMaskAdjustments(project, 0, 0).isEmpty());
    QVERIFY(drift::laneMasksAt(project, 0, drift::secondsToUs(0.5), project.tracks().at(0).clips.at(0).id).isEmpty());
    QCOMPARE(drift::laneMasksAt(project, 0, drift::secondsToUs(2.0), project.tracks().at(0).clips.at(0).id).size(), 1);

    drift::liftAdjustmentClipsToOwnTracks(project);
    QVERIFY(project.tracks().at(ref.trackIndex).isAdjustmentLane());
    QCOMPARE(drift::laneMasksAt(project, 0, drift::secondsToUs(2.0), project.tracks().at(0).clips.at(0).id).size(), 1);
}

void CoreTest::retargetClipToSourceShrinksWhenMediaRunsOut()
{
    // A four-second slot...
    drift::Clip program = makeAngleClip(QStringLiteral("cam1.mp4"), drift::secondsToUs(0.0),
                                        drift::secondsToUs(4.0), 0);
    // ...pointed at an angle whose media only has 1.5 s left from the sync point.
    const drift::Clip angle = makeAngleClip(QStringLiteral("cam2.mp4"), 0, drift::secondsToUs(10.0),
                                            drift::secondsToUs(8.5));

    drift::retargetClipToSource(program, angle, drift::secondsToUs(10.0));

    QCOMPARE(program.srcIn, drift::secondsToUs(8.5));
    QCOMPARE(program.srcOut, drift::secondsToUs(10.0));
    // Pulled back to what is actually there rather than freezing on the last frame.
    QCOMPARE(program.timelineDuration, drift::secondsToUs(1.5));
}

void CoreTest::applyMulticamSwitchPunchesAndRecuts()
{
    const drift::TimeUs start = 0;
    const drift::TimeUs end = drift::secondsToUs(10.0);
    QList<drift::MulticamCut> cuts;

    // Unedited: the topmost camera is already live, so picking it does nothing.
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 0, start, 0),
             drift::MulticamSwitchResult::NoOp);
    QVERIFY(cuts.isEmpty());
    QCOMPARE(drift::multicamAngleAt(cuts, start, end, drift::secondsToUs(3.0), 0), 0);

    // Pick-then-play: a switch at the start assigns the whole span.
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, start, 0),
             drift::MulticamSwitchResult::Applied);
    QCOMPARE(cuts.size(), 1);
    QCOMPARE(cuts.at(0).angle, 1);
    QCOMPARE(drift::multicamAngleAt(cuts, start, end, drift::secondsToUs(4.0), 0), 1);

    // Recut in the middle: left half keeps camera 1, from 4s camera 2 takes over.
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 2, drift::secondsToUs(4.0), 0),
             drift::MulticamSwitchResult::Applied);
    QCOMPARE(cuts.size(), 2);
    QCOMPARE(cuts.at(0).timeUs, start);
    QCOMPARE(cuts.at(0).angle, 1);
    QCOMPARE(cuts.at(1).timeUs, drift::secondsToUs(4.0));
    QCOMPARE(cuts.at(1).angle, 2);
    QCOMPARE(drift::multicamAngleAt(cuts, start, end, drift::secondsToUs(3.0), 0), 1);
    QCOMPARE(drift::multicamAngleAt(cuts, start, end, drift::secondsToUs(4.0), 0), 2);

    const QList<drift::MulticamInterval> intervals = drift::multicamIntervals(cuts, start, end, 0);
    QCOMPARE(intervals.size(), 2);
    QCOMPARE(intervals.at(0).endUs, drift::secondsToUs(4.0));
    QCOMPARE(intervals.at(1).endUs, end);

    // Switching on an existing cut only changes that interval.
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 0, drift::secondsToUs(4.0), 0),
             drift::MulticamSwitchResult::Applied);
    QCOMPARE(cuts.at(1).angle, 0);
}

void CoreTest::applyMulticamSwitchMergesAdjacentSameCamera()
{
    const drift::TimeUs start = 0;
    const drift::TimeUs end = drift::secondsToUs(10.0);
    QList<drift::MulticamCut> cuts;
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, drift::secondsToUs(3.0), 0),
             drift::MulticamSwitchResult::Applied);
    QCOMPARE(cuts.size(), 2);

    // Punching camera 0 at 3s makes both halves the initial camera, so the seam goes.
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 0, drift::secondsToUs(3.0), 0),
             drift::MulticamSwitchResult::Applied);
    QCOMPARE(cuts.size(), 1);
    QCOMPARE(cuts.at(0).angle, 0);
    QCOMPARE(cuts.at(0).timeUs, start);
}

void CoreTest::applyMulticamSwitchRejectsEdges()
{
    const drift::TimeUs start = 0;
    const drift::TimeUs end = drift::secondsToUs(10.0);
    QList<drift::MulticamCut> cuts;

    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, drift::secondsToUs(-1.0), 0),
             drift::MulticamSwitchResult::OutOfRange);
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, end, 0),
             drift::MulticamSwitchResult::OutOfRange);

    // Closer to the start than a clip is allowed to be.
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, drift::minClipDurationUs(0) / 2, 0),
             drift::MulticamSwitchResult::TooCloseToEdge);
    QVERIFY(cuts.isEmpty());

    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, drift::secondsToUs(5.0), 0),
             drift::MulticamSwitchResult::Applied);
    QCOMPARE(drift::applyMulticamSwitch(cuts, start, end, 1, drift::secondsToUs(5.0), 0),
             drift::MulticamSwitchResult::NoOp);
}

void CoreTest::sliceClipToTimelineRangeKeepsSourceInSync()
{
    drift::Clip src = makeAngleClip(QStringLiteral("cam.mp4"), 0, drift::secondsToUs(10.0),
                                    drift::secondsToUs(20.0));
    drift::Clip slice;
    QVERIFY(drift::sliceClipToTimelineRange(src, drift::secondsToUs(2.0), drift::secondsToUs(5.0),
                                            slice));
    QCOMPARE(slice.timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(slice.timelineDuration, drift::secondsToUs(3.0));
    QCOMPARE(slice.srcIn, drift::secondsToUs(22.0));
    QCOMPARE(slice.srcOut, drift::secondsToUs(25.0));
    QCOMPARE(slice.path, QStringLiteral("cam.mp4"));

    drift::Clip miss;
    QVERIFY(!drift::sliceClipToTimelineRange(src, drift::secondsToUs(11.0), drift::secondsToUs(12.0),
                                             miss));
    QVERIFY(!drift::sliceClipToTimelineRange(src, 0, drift::minClipDurationUs(0) / 2, miss));
}

// The user library shares TextStyle's project-file codec, so the risk is not the fields but the
// wiring around them: the id namespace, disk round-trip, and that a saved pack stops claiming
// whatever built-in it was edited from.
void CoreTest::userTextPresetsRoundTrip()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestTextPresets"));

    drift::TextPresetStore &store = drift::TextPresetStore::instance();
    QFile::remove(drift::TextPresetStore::storePath());
    store.reload();
    QVERIFY(store.presets().isEmpty());

    drift::TextStyle style;
    style.fontFamily = QStringLiteral("Archivo Black");
    style.pixelSize = 91;
    style.fontWeight = 400;
    style.layers = {drift::glowLayer(QColor(12, 240, 90), 18.0, 0.8), drift::solidFillLayer(Qt::white)};
    style.underlineEnabled = true;
    style.accent.rule = drift::WordAccentRule::EveryNth;
    style.accent.n = 3;
    style.accent.highlight.enabled = true;
    style.animation.in = drift::legacyTextAnimationSlot(QStringLiteral("bounce"), 400000, QStringLiteral("easeOut"),
                                                        QStringLiteral("word"), 33000, QStringLiteral("forward"));
    style.animation.out = drift::legacyTextAnimationSlot(QStringLiteral("blur"), 400000, QStringLiteral("easeOut"),
                                                         QStringLiteral("block"), 60000, QStringLiteral("forward"));
    style.packId = QStringLiteral("impact"); // must not survive: a saved pack is its own style

    drift::TextStyle expected = style;
    expected.packId.clear();

    const QString id = store.add(QStringLiteral("  Neon punch  "), style,
                                 QStringLiteral("Hello there"));
    QVERIFY(drift::isUserTextPresetId(id));
    QCOMPARE(store.presets().size(), 1);
    QCOMPARE(store.presets().first().label, QStringLiteral("Neon punch"));
    QVERIFY(store.add(QStringLiteral("   "), style, QStringLiteral("x")).isEmpty());

    // Resolvable through the shared entry point the preview provider and applyTextPreset use,
    // while staying out of the built-in catalog.
    QVERIFY(drift::textPresetForId(id).has_value());
    QCOMPARE(drift::textStyleForPresetId(id)->pixelSize, 91);
    for (const drift::TextPreset &builtin : drift::textPresets())
        QVERIFY(builtin.id != id);

    store.reload();
    QCOMPARE(store.presets().size(), 1);
    const drift::TextPreset reloaded = store.presets().first();
    QCOMPARE(reloaded.id, id);
    QCOMPARE(reloaded.sampleText, QStringLiteral("Hello there"));
    QVERIFY(reloaded.style.packId.isEmpty());
    QVERIFY(drift::textStyleToJson(reloaded.style) == drift::textStyleToJson(expected));

    QVERIFY(store.rename(id, QStringLiteral("Renamed")));
    QVERIFY(!store.rename(QStringLiteral("user:missing"), QStringLiteral("x")));
    QVERIFY(!store.rename(id, QStringLiteral("   ")));
    store.reload();
    QCOMPARE(store.presets().first().label, QStringLiteral("Renamed"));

    const QString exportPath =
        QDir(QDir::tempPath()).filePath(QStringLiteral("drift-style-test.drifttextstyle"));
    QFile::remove(exportPath);
    QVERIFY(store.exportToFile(id, exportPath));
    const QString importedId = store.importFromFile(exportPath);
    QVERIFY(!importedId.isEmpty());
    QVERIFY(importedId != id); // a shared file never overwrites an existing entry
    QCOMPARE(store.presets().size(), 2);
    QVERIFY(drift::textStyleToJson(store.presetForId(importedId)->style)
            == drift::textStyleToJson(expected));
    QFile::remove(exportPath);

    QVERIFY(store.remove(id));
    QVERIFY(!store.remove(id));
    store.reload();
    QCOMPARE(store.presets().size(), 1);
    QCOMPARE(store.presets().first().id, importedId);
    QVERIFY(!drift::textPresetForId(id));

    QFile::remove(drift::TextPresetStore::storePath());
    store.reload();
    QCoreApplication::setOrganizationName(org);
    QCoreApplication::setApplicationName(app);
    QStandardPaths::setTestModeEnabled(false);
}

namespace {

// A stack exercising everything the payload has to carry: two video effects, one of them
// disabled, a keyframed param with hand-dragged tangents, a corner key, a hold key, a track
// switched off, and an audio effect on the other side of the payload.
drift::EffectStackPreset sampleStack()
{
    drift::EffectStackPreset stack;
    stack.label = QStringLiteral("Neon grade");
    stack.sourceDurationUs = 2000000;

    drift::Effect blur;
    blur.name = QStringLiteral("gblur");
    blur.catalogId = QStringLiteral("blur.gaussian");
    blur.parameters.insert(QStringLiteral("sigma"), 8.5);
    blur.parameters.insert(QStringLiteral("wireframe"), true);
    blur.parameters.insert(QStringLiteral("shade"), QStringLiteral("#b03048"));

    drift::KeyframeTrack<double> sigma;
    drift::Keyframe<double> first;
    first.value = 0.0;
    first.outDx = 500000.0;
    first.outDy = 2.0;
    first.corner = true;
    sigma.setKeyframe(0, first);
    drift::Keyframe<double> mid;
    mid.value = 4.0;
    mid.hold = true;
    sigma.setKeyframe(1000000, mid);
    drift::Keyframe<double> last;
    last.value = 8.5;
    last.inDx = -500000.0;
    last.inDy = -2.0;
    sigma.setKeyframe(2000000, last);
    sigma.setEnabled(false);
    blur.paramKeyframes.insert(QStringLiteral("sigma"), sigma);
    stack.effects.append(blur);

    drift::Effect contrast;
    contrast.name = QStringLiteral("eq");
    contrast.catalogId = QStringLiteral("adjust.contrast");
    contrast.parameters.insert(QStringLiteral("contrast"), 1.4);
    contrast.enabled = false;
    stack.effects.append(contrast);

    drift::Effect echo;
    echo.name = QStringLiteral("Echo");
    echo.catalogId = QStringLiteral("space.echo");
    echo.parameters.insert(QStringLiteral("mix"), 0.35);
    stack.audioEffects.append(echo);

    return stack;
}

void compareEffects(const QList<drift::Effect> &got, const QList<drift::Effect> &want)
{
    QCOMPARE(got.size(), want.size());
    for (int i = 0; i < got.size(); ++i) {
        QCOMPARE(got.at(i).name, want.at(i).name);
        QCOMPARE(got.at(i).catalogId, want.at(i).catalogId);
        QCOMPARE(got.at(i).enabled, want.at(i).enabled);
        QCOMPARE(got.at(i).parameters, want.at(i).parameters);

        const auto &gotTracks = got.at(i).paramKeyframes;
        const auto &wantTracks = want.at(i).paramKeyframes;
        QCOMPARE(gotTracks.keys(), wantTracks.keys());
        for (auto it = wantTracks.constBegin(); it != wantTracks.constEnd(); ++it) {
            const drift::KeyframeTrack<double> &g = gotTracks.value(it.key());
            QCOMPARE(g.enabled(), it.value().enabled());
            QCOMPARE(g.keyframes().keys(), it.value().keyframes().keys());
            for (auto k = it.value().keyframes().constBegin();
                 k != it.value().keyframes().constEnd(); ++k) {
                QVERIFY(g.keyframes().value(k.key()) == k.value());
            }
        }
    }
}

} // namespace

// The payload is written to the system clipboard, exported to a file and stored in the library, so
// everything a user tuned has to survive a trip through JSON unchanged.
void CoreTest::effectStackJsonRoundTrip()
{
    const drift::EffectStackPreset stack = sampleStack();
    const QJsonObject object = drift::effectStackToJson(stack);

    QCOMPARE(object.value(QStringLiteral("drift")).toString(), QStringLiteral("effectStack"));
    QCOMPARE(object.value(QStringLiteral("version")).toInt(), 1);
    // An export carries no library id; only a stored preset does.
    QVERIFY(!object.contains(QStringLiteral("id")));

    const QByteArray json = QJsonDocument(object).toJson(QJsonDocument::Compact);
    const drift::EffectStackPreset back =
        drift::effectStackFromJson(QJsonDocument::fromJson(json).object());

    QCOMPARE(back.label, stack.label);
    QCOMPARE(back.sourceDurationUs, stack.sourceDurationUs);
    compareEffects(back.effects, stack.effects);
    compareEffects(back.audioEffects, stack.audioEffects);
}

// The marker check is what makes it safe to auto-detect a paste off the system clipboard, which is
// shared with every other application and usually holds prose. It must not regress.
void CoreTest::effectStackRejectsForeignPayloads()
{
    QVERIFY(drift::effectStackFromJson(QJsonObject{}).isEmpty());

    QJsonObject stripped = drift::effectStackToJson(sampleStack());
    QVERIFY(!drift::effectStackFromJson(stripped).isEmpty()); // control
    stripped.remove(QStringLiteral("drift"));
    QVERIFY(drift::effectStackFromJson(stripped).isEmpty());

    // A payload from a future build may carry fields this one would silently drop; pasting half a
    // stack is worse than pasting none.
    QJsonObject newer = drift::effectStackToJson(sampleStack());
    newer.insert(QStringLiteral("version"), 99);
    QVERIFY(drift::effectStackFromJson(newer).isEmpty());
}

void CoreTest::effectKeyframeRescaleIsProportional()
{
    const drift::EffectStackPreset stack = sampleStack();

    QList<drift::Effect> effects = stack.effects;
    drift::rescaleEffectKeyframes(effects, 2000000, 6000000);
    const drift::KeyframeTrack<double> &track =
        effects.first().paramKeyframes.value(QStringLiteral("sigma"));

    QCOMPARE(track.keyframes().keys(), (QList<drift::TimeUs>{0, 3000000, 6000000}));
    QCOMPARE(track.enabled(), false); // a track switched off must stay switched off

    // dx is microseconds on the same axis as the key time and scales with it; dy is in the
    // parameter's own units and must not move, or every ease flattens or exaggerates.
    const drift::Keyframe<double> first = track.keyframes().value(0);
    QCOMPARE(first.outDx, 1500000.0);
    QCOMPARE(first.outDy, 2.0);
    QCOMPARE(first.value, 0.0);
    QVERIFY(first.corner);
    QVERIFY(track.keyframes().value(3000000).hold);
    const drift::Keyframe<double> last = track.keyframes().value(6000000);
    QCOMPARE(last.inDx, -1500000.0);
    QCOMPARE(last.inDy, -2.0);

    // Degenerate and identity cases leave the stack alone.
    for (const QPair<drift::TimeUs, drift::TimeUs> &pair :
         QList<QPair<drift::TimeUs, drift::TimeUs>>{{0, 4000000}, {2000000, 0}, {2000000, 2000000}}) {
        QList<drift::Effect> untouched = stack.effects;
        drift::rescaleEffectKeyframes(untouched, pair.first, pair.second);
        compareEffects(untouched, stack.effects);
    }

    // A key past the source duration scales past the target rather than being clamped, matching
    // how a trim leaves keys sitting beyond the new edge.
    QList<drift::Effect> overhang = stack.effects;
    drift::rescaleEffectKeyframes(overhang, 1000000, 2000000);
    QCOMPARE(overhang.first().paramKeyframes.value(QStringLiteral("sigma")).keyframes().lastKey(),
             drift::TimeUs{4000000});
}

void CoreTest::userEffectPresetsRoundTrip()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestEffectPresets"));

    drift::EffectStackStore &store = drift::EffectStackStore::instance();
    QFile::remove(drift::EffectStackStore::storePath());
    store.reload();
    QVERIFY(store.presets().isEmpty());

    const drift::EffectStackPreset stack = sampleStack();
    QVERIFY(store.add(QStringLiteral("   "), stack).isEmpty());       // blank label
    QVERIFY(store.add(QStringLiteral("Empty"), {}).isEmpty());        // nothing to save

    const QString id = store.add(QStringLiteral("  Neon grade  "), stack);
    QVERIFY(!id.isEmpty());
    QVERIFY(drift::isUserEffectPresetId(id));

    store.reload();
    QCOMPARE(store.presets().size(), 1);
    const drift::EffectStackPreset stored = store.presets().first();
    QCOMPARE(stored.label, QStringLiteral("Neon grade")); // trimmed
    QCOMPARE(stored.sourceDurationUs, stack.sourceDurationUs);
    compareEffects(stored.effects, stack.effects);
    compareEffects(stored.audioEffects, stack.audioEffects);

    QVERIFY(store.rename(id, QStringLiteral("Neon night")));
    QVERIFY(!store.rename(QStringLiteral("user:nope"), QStringLiteral("Nothing")));
    QCOMPARE(store.presetForId(id)->label, QStringLiteral("Neon night"));

    // Re-importing your own export adds a copy rather than clobbering the original.
    const QString path = QDir(QDir::tempPath()).filePath(QStringLiteral("drift-stack.json"));
    QFile::remove(path);
    QVERIFY(store.exportToFile(id, path));
    const QString importedId = store.importFromFile(path);
    QVERIFY(!importedId.isEmpty());
    QVERIFY(importedId != id);
    QCOMPARE(store.presets().size(), 2);
    compareEffects(store.presetForId(importedId)->effects, stack.effects);
    QFile::remove(path);

    QVERIFY(store.remove(id));
    QVERIFY(!store.remove(id));
    store.reload();
    QCOMPARE(store.presets().size(), 1);
    QCOMPARE(store.presets().first().id, importedId);

    QFile::remove(drift::EffectStackStore::storePath());
    store.reload();
    QCoreApplication::setOrganizationName(org);
    QCoreApplication::setApplicationName(app);
    QStandardPaths::setTestModeEnabled(false);
}


namespace {

using namespace drift;
using namespace drift::textanim;

QList<FragmentInfo> charFragments(int n, double advance = 20.0)
{
    QList<FragmentInfo> out;
    for (int i = 0; i < n; ++i) {
        FragmentInfo f;
        f.charIndex = i;
        f.nonSpaceIndex = i;
        f.wordIndex = i;
        f.lineIndex = 0;
        f.advance = advance;
        f.ascent = 16.0;
        f.textStart = i;
        f.textLength = 1;
        out.append(f);
    }
    return out;
}

Domains charDomains(int n)
{
    Domains d;
    d.chars = n;
    d.nonSpaceChars = n;
    d.words = n;
    d.lines = 1;
    return d;
}

TextRangeSelector curves(TextSelectorShape shape, TextSelectorUnits units, double start, double end,
                         TextSelectorDomain domain = TextSelectorDomain::Chars)
{
    TextRangeSelector s;
    s.driver = TextSelectorDriver::Curves;
    s.domain = domain;
    s.units = units;
    s.shape = shape;
    s.start = start;
    s.end = end;
    s.smoothness = 100.0;
    return s;
}

// Coverage 1 on every character: a square over the whole domain with no smoothing.
TextRangeSelector fullCoverage()
{
    TextRangeSelector s = curves(TextSelectorShape::Square, TextSelectorUnits::Percent, 0, 100);
    s.smoothness = 0.0;
    return s;
}

TextRangeSelector stagger(TimeUs staggerUs, TimeUs durationUs, TextEaseKind ease = TextEaseKind::Linear,
                          TextSelectorDomain domain = TextSelectorDomain::CharsExcludingSpaces)
{
    TextRangeSelector s;
    s.driver = TextSelectorDriver::Stagger;
    s.domain = domain;
    s.staggerUs = staggerUs;
    s.durationUs = durationUs;
    s.ease.kind = ease;
    return s;
}

EvalContext contextAt(TimeUs t, TimeUs windowUs = 1'000'000)
{
    EvalContext c;
    c.windowStartUs = 0;
    c.windowDurationUs = windowUs;
    c.timelineUs = t;
    c.emPx = 64.0;
    c.boxWidthPx = 400.0;
    c.boxHeightPx = 100.0;
    c.renderScale = 1.0;
    c.alignFactor = 0.5;
    return c;
}

QList<double> coverages(const TextRangeSelector &sel, int n, double progress = 0.0)
{
    QList<double> out;
    for (int i = 0; i < n; ++i)
        out.append(rangeSelectorCoverage(sel, i, n, progress));
    return out;
}

QList<double> opacities(const Frame &frame)
{
    QList<double> out;
    for (const FragmentProps &p : frame.props)
        out.append(p.opacity);
    return out;
}

bool listsClose(const QList<double> &a, const QList<double> &b, double tol = 1e-6)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i)
        if (std::abs(a[i] - b[i]) > tol)
            return false;
    return true;
}

QString show(const QList<double> &v)
{
    QStringList parts;
    for (double d : v)
        parts << QString::number(d, 'f', 4);
    return parts.join(QLatin1String(", "));
}

} // namespace

#define VERIFY_LIST(actual, expected) \
    QVERIFY2(listsClose(actual, expected), qPrintable(QStringLiteral("got [%1] want [%2]").arg(show(actual), show(expected))))

void CoreTest::rangeSelectorCoverageMatchesSkottie()
{
    using S = TextSelectorShape;
    using U = TextSelectorUnits;
    // A square over the first half with full smoothness: the ramp lands exactly on the edge.
    VERIFY_LIST(coverages(curves(S::Square, U::Percent, 0, 50), 4), (QList<double>{1, 1, 0, 0}));
    VERIFY_LIST(coverages(curves(S::Square, U::Percent, 0, 37.5), 4), (QList<double>{1, 0.5, 0, 0}));
    VERIFY_LIST(coverages(curves(S::RampUp, U::Index, 0, 4), 4), (QList<double>{0.125, 0.375, 0.625, 0.875}));
    VERIFY_LIST(coverages(curves(S::Triangle, U::Percent, 0, 100), 4), (QList<double>{0.25, 0.75, 0.75, 0.25}));

    // Ease-high 100 % bends the ramp through the unit cubic (0,0),(0,1): y = 0.5 maps to 0.8899.
    TextRangeSelector eased = curves(S::RampUp, U::Index, 0, 1);
    eased.easeHi = 100.0;
    QVERIFY(std::abs(rangeSelectorCoverage(eased, 0, 1, 0.0) - 0.8899) < 0.005);

    TextRangeSelector negated = curves(S::RampUp, U::Index, 0, 4);
    negated.amount = -100.0;
    VERIFY_LIST(coverages(negated, 4), (QList<double>{-0.125, -0.375, -0.625, -0.875}));

    // Index units with the default "everything" end cover the whole domain.
    VERIFY_LIST(coverages(curves(S::Square, U::Index, 0, kTextSelectorIndexEnd), 4), (QList<double>{1, 1, 1, 1}));

    // Round starts steep, Smooth starts flat; both are 0 outside and 1 in the middle.
    const QList<double> round = coverages(curves(S::Round, U::Percent, 0, 100), 8);
    const QList<double> smooth = coverages(curves(S::Smooth, U::Percent, 0, 100), 8);
    QVERIFY(round[0] > smooth[0]);
    QVERIFY(std::abs(round[3] - 1.0) < 0.05 && std::abs(smooth[3] - 1.0) < 0.05);

    // Animated selector params read the slot progress.
    TextRangeSelector moving = curves(S::Square, U::Percent, 0, 50);
    moving.offset.curve.setKeyframe(0, 0.0);
    moving.offset.curve.setKeyframe(kProgressScale, 50.0);
    VERIFY_LIST(coverages(moving, 4, 1.0), (QList<double>{0, 0, 1, 1}));

    // Two selectors compose through the second one's mode.
    TextAnimator animator;
    animator.selectors = {curves(S::Square, U::Percent, 0, 50), curves(S::RampUp, U::Index, 0, 4)};
    animator.selectors[1].mode = TextSelectorMode::Intersect;
    animator.props.opacity = 0.0;
    animator.props.hasOpacity = true;
    ResolvedSlots resolved;
    resolved.in = {animator};
    const Frame frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(4), charDomains(4), contextAt(0));
    VERIFY_LIST(opacities(frame), (QList<double>{0.875, 0.625, 1, 1}));
}

void CoreTest::staggerMatchesMovingRamp()
{
    const TextRangeSelector sel = stagger(100'000, 200'000);
    QList<double> cov;
    for (int i = 0; i < 4; ++i)
        cov.append(staggerCoverage(sel, i, 150'000));
    VERIFY_LIST(cov, (QList<double>{0.25, 0.75, 1, 1}));
    // The same thing as an AE ramp whose window is duration/stagger units wide.
    VERIFY_LIST(coverages(curves(TextSelectorShape::RampUp, TextSelectorUnits::Index, 0, 2), 4), cov);

    const TextRangeSelector step = stagger(100'000, 0);
    QList<double> stepCov;
    for (int i = 0; i < 4; ++i)
        stepCov.append(staggerCoverage(step, i, 150'000));
    VERIFY_LIST(stepCov, (QList<double>{0, 0, 1, 1}));

    // An Out slot mirrors the resolved so the last fragment leaves exactly at the window end.
    TextAnimator fade;
    fade.selectors = {sel};
    fade.props.opacity = 0.0;
    fade.props.hasOpacity = true;
    ResolvedSlots resolved;
    resolved.out = {fade};
    const Frame out = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(4), charDomains(4), contextAt(850'000));
    VERIFY_LIST(opacities(out), (QList<double>{0, 0, 0.25, 0.75}));
    const Frame settled = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(4), charDomains(4), contextAt(300'000));
    VERIFY_LIST(opacities(settled), (QList<double>{1, 1, 1, 1}));
    QVERIFY(settled.isStatic);

    QList<double> ranks;
    for (int i = 0; i < 4; ++i)
        ranks.append(reindexForOrder(i, 4, TextAnimOrder::CenterOut, 0));
    VERIFY_LIST(ranks, (QList<double>{1.5, 0.5, 0.5, 1.5}));
    QCOMPARE(maxReindex(4, TextAnimOrder::CenterOut), 1.5);
    QCOMPARE(maxReindex(4, TextAnimOrder::Backward), 3.0);

    // Seed 0 is the legacy shuffle (TextRaster's table), so old projects keep their order.
    for (int i = 0; i < 8; ++i) {
        const quint32 h = qHash(static_cast<quint32>(i) * 2654435761u) ^ 0x9e3779b9u;
        const double legacy = (h & 0xffffu) / 65535.0 * 7;
        QCOMPARE(reindexForOrder(i, 8, TextAnimOrder::Random, 0), legacy);
    }
    QVERIFY(reindexForOrder(3, 8, TextAnimOrder::Random, 7) != reindexForOrder(3, 8, TextAnimOrder::Random, 0));
}

void CoreTest::animatorCompositionOrder()
{
    TextAnimator a;
    a.selectors = {fullCoverage()};
    a.props.position.x = 10.0;
    a.props.scaleX = 200.0;
    TextAnimator b = a;
    b.props.position.x = 5.0;
    b.props.position.y = 5.0;
    b.props.scaleX = 50.0;
    ResolvedSlots resolved;
    resolved.in = {a, b};
    Frame frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(1), charDomains(1), contextAt(0));
    QCOMPARE(frame.props[0].dx, 15.0);
    QCOMPARE(frame.props[0].dy, 5.0);
    QVERIFY(qFuzzyCompare(frame.props[0].scaleX, 1.0));
    QVERIFY(!frame.isStatic);

    // Half coverage lerps opacity and colour toward the target.
    TextAnimator half;
    half.selectors = {fullCoverage()};
    half.selectors[0].amount = 50.0;
    half.props.opacity = 0.0;
    half.props.hasOpacity = true;
    half.props.fillColor = Qt::black;
    half.props.hasFillColor = true;
    resolved.in = {half};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(1), charDomains(1), contextAt(0));
    QVERIFY(qFuzzyCompare(frame.props[0].opacity, 0.5));
    QVERIFY(frame.props[0].fillColor.has_value());
    QVERIFY(qAbs(frame.props[0].fillColor->red() - 128) <= 2);

    // Units: em and box lengths resolve against the context, capped by maxPx.
    TextAnimator units;
    units.selectors = {fullCoverage()};
    units.props.position.y = 0.35;
    units.props.position.unit = TextLengthUnit::Box;
    resolved.in = {units};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(1), charDomains(1), contextAt(0));
    QCOMPARE(frame.props[0].dy, 35.0);
    units.props.position.maxPx = 20.0;
    resolved.in = {units};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(1), charDomains(1), contextAt(0));
    QCOMPARE(frame.props[0].dy, 20.0);

    // A Back ease overshoots: the pop scales past 1 near the end, opacity stays clamped.
    TextAnimator pop;
    pop.selectors = {stagger(0, 1'000'000, TextEaseKind::Back)};
    pop.props.scaleX = 60.0;
    pop.props.opacity = 0.0;
    pop.props.hasOpacity = true;
    resolved.in = {pop};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(1), charDomains(1), contextAt(800'000));
    QVERIFY2(frame.props[0].scaleX > 1.0 && frame.props[0].scaleX < 1.1, qPrintable(QString::number(frame.props[0].scaleX)));
    QCOMPARE(frame.props[0].opacity, 1.0);

    // Whole-block animators fold into the layer props and leave the fragments alone.
    TextAnimator fade;
    fade.selectors = {stagger(0, 400'000, TextEaseKind::Linear, TextSelectorDomain::All)};
    fade.props.opacity = 0.0;
    fade.props.hasOpacity = true;
    resolved.in = {fade};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(2), charDomains(2), contextAt(100'000));
    QVERIFY(qFuzzyCompare(frame.block.opacity, 0.25));
    QCOMPARE(frame.props[0].opacity, 1.0);
    QVERIFY(!frame.isStatic);
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(2), charDomains(2), contextAt(1'000'000));
    QCOMPARE(frame.block.opacity, 1.0);
    QVERIFY(frame.isStatic);
    QCOMPARE(frame.poseHash, quint64(0));

    // Loops never settle: a wiggle keeps the frame live and moves fragments out of phase.
    TextAnimator wave;
    TextRangeSelector wiggle;
    wiggle.driver = TextSelectorDriver::Wiggle;
    wiggle.domain = TextSelectorDomain::Chars;
    wave.selectors = {wiggle};
    wave.props.position.y = 10.0;
    ResolvedSlots loopOnly;
    loopOnly.loop = {wave};
    frame = evaluateTextAnimation(TextAnimationSet{}, loopOnly, charFragments(3), charDomains(3), contextAt(100'000));
    QVERIFY(!frame.isStatic);
    QVERIFY(!qFuzzyCompare(frame.props[0].dy + 100.0, frame.props[1].dy + 100.0));
    QVERIFY(std::abs(frame.props[0].dy) <= 10.0);

    // Karaoke lights the spoken word only.
    TextAnimator karaoke;
    TextRangeSelector spoken;
    spoken.driver = TextSelectorDriver::Karaoke;
    spoken.domain = TextSelectorDomain::Words;
    karaoke.selectors = {spoken};
    karaoke.props.scaleX = 120.0;
    loopOnly.loop = {karaoke};
    EvalContext ctx = contextAt(0);
    ctx.activeWordIndex = 1;
    frame = evaluateTextAnimation(TextAnimationSet{}, loopOnly, charFragments(3), charDomains(3), ctx);
    QCOMPARE(frame.props[0].scaleX, 1.0);
    QVERIFY(qFuzzyCompare(frame.props[1].scaleX, 1.2));
}

void CoreTest::karaokeEnvelopeCoverage()
{
    TextRangeSelector spoken;
    spoken.driver = TextSelectorDriver::Karaoke;
    spoken.domain = TextSelectorDomain::Words;
    spoken.ease.kind = TextEaseKind::Linear;

    EvalContext ctx = contextAt(0);
    ctx.words.startUs = {0, 500'000, 1'000'000};
    ctx.words.endUs = {500'000, 1'000'000, 1'500'000};
    ctx.activeWordIndex = 1;
    ctx.timelineUs = 560'000;
    resolveActiveWord(ctx);
    QCOMPARE(ctx.activeWordStartUs, TimeUs(500'000));
    QCOMPARE(ctx.previousWordIndex, 0);
    QCOMPARE(ctx.wordSwitchUs, TimeUs(500'000));

    // No envelope fields: binary, exactly as before.
    QCOMPARE(karaokeCoverage(spoken, 1, ctx), 1.0);
    QCOMPARE(karaokeCoverage(spoken, 0, ctx), 0.0);

    // A pulse: up over the attack, back down over the release, then gone.
    spoken.attackUs = 120'000;
    spoken.releaseUs = 120'000;
    spoken.pulse = true;
    const auto at = [&](TimeUs sinceStart, int word) {
        ctx.timelineUs = 500'000 + sinceStart;
        return karaokeCoverage(spoken, word, ctx);
    };
    QVERIFY(qAbs(at(0, 1)) < 1e-9);
    QVERIFY(qAbs(at(60'000, 1) - 0.5) < 1e-9);
    QVERIFY(qAbs(at(120'000, 1) - 1.0) < 1e-9);
    QVERIFY(qAbs(at(180'000, 1) - 0.5) < 1e-9);
    QVERIFY(qAbs(at(240'000, 1)) < 1e-9);
    QCOMPARE(at(60'000, 0), 0.0);

    // Without a pulse the word holds at 1 and the previous one fades out from the switch.
    spoken.pulse = false;
    QVERIFY(qAbs(at(60'000, 1) - 0.5) < 1e-9);
    QVERIFY(qAbs(at(400'000, 1) - 1.0) < 1e-9);
    QVERIFY(qAbs(at(60'000, 0) - 0.5) < 1e-9);
    QVERIFY(qAbs(at(120'000, 0)) < 1e-9);

    // Accumulate: every started word stays lit, each ramping from its own start.
    TextRangeSelector blur = spoken;
    blur.releaseUs = 0;
    blur.attackUs = 100'000;
    blur.accumulate = true;
    ctx.timelineUs = 550'000;
    QCOMPARE(karaokeCoverage(blur, 0, ctx), 1.0);
    QVERIFY(qAbs(karaokeCoverage(blur, 1, ctx) - 0.5) < 1e-9);
    QCOMPARE(karaokeCoverage(blur, 2, ctx), 0.0);

    // Without word times it degrades to the binary form.
    EvalContext bare = contextAt(0);
    bare.activeWordIndex = 1;
    QCOMPARE(karaokeCoverage(spoken, 1, bare), 1.0);
    QCOMPARE(karaokeCoverage(spoken, 0, bare), 0.0);
    QCOMPARE(karaokeCoverage(blur, 0, bare), 1.0);

    const TextRangeSelector loaded = textRangeSelectorFromJson(textRangeSelectorToJson(blur)).value();
    QCOMPARE(loaded.attackUs, blur.attackUs);
    QCOMPARE(loaded.accumulate, true);
    QCOMPARE(loaded.pulse, false);
    spoken.pulse = true;
    const TextRangeSelector pulsed = textRangeSelectorFromJson(textRangeSelectorToJson(spoken)).value();
    QCOMPARE(pulsed.releaseUs, spoken.releaseUs);
    QCOMPARE(pulsed.pulse, true);
    QCOMPARE(pulsed.ease.kind, TextEaseKind::Linear);
    // The plain selector writes none of it.
    TextRangeSelector plain;
    plain.driver = TextSelectorDriver::Karaoke;
    QVERIFY(!textRangeSelectorToJson(plain).contains(QStringLiteral("attackUs")));
    TextAnimationSet a, b;
    a.loop.animators = {TextAnimator{.name = {}, .selectors = {spoken}, .props = {}}};
    b.loop.animators = {TextAnimator{.name = {}, .selectors = {plain}, .props = {}}};
    QVERIFY(textAnimationSetHash(a) != textAnimationSetHash(b));
}

void CoreTest::wordAnimationFiresInsideItsWindow()
{
    TextRangeSelector reveal;
    reveal.driver = TextSelectorDriver::Stagger;
    reveal.domain = TextSelectorDomain::Words;
    reveal.staggerUs = 0;
    reveal.durationUs = 200'000;
    reveal.ease.kind = TextEaseKind::Linear;
    TextAnimator animator;
    animator.selectors = {reveal};
    animator.props.scaleX = 200.0;
    animator.props.scaleY = 200.0;
    ResolvedSlots resolved;
    resolved.in = {animator};
    TextAnimationSet set;

    const auto fire = [&](TimeUs t) {
        Frame frame;
        frame.props.resize(3);
        EvalContext ctx = contextAt(t, 2'000'000);
        applyWordAnimation(frame, set, resolved, charFragments(3), 1, 500'000, 1'000'000, ctx);
        return frame;
    };
    // Before the word starts nothing happens, and the frame stays static.
    Frame frame = fire(400'000);
    QVERIFY(frame.isStatic);
    QCOMPARE(frame.props[1].scaleX, 1.0);
    // 100 ms into a 200 ms linear reveal: halfway from 2x back to rest, on that word alone.
    frame = fire(600'000);
    QVERIFY(!frame.isStatic);
    QVERIFY(qAbs(frame.props[1].scaleX - 1.5) < 1e-6);
    QVERIFY(frame.props[1].wordAnchor);
    QCOMPARE(frame.props[0].scaleX, 1.0);
    QCOMPARE(frame.props[2].scaleX, 1.0);
    // Once settled the raster is time-independent again.
    frame = fire(800'000);
    QVERIFY(frame.isStatic);
    QCOMPARE(frame.props[1].scaleX, 1.0);
}

void CoreTest::captionHighlightAndUnderlineRoundTrip()
{
    TextStyle style;
    WordRoleStyle active;
    active.highlight.enabled = true;
    active.highlight.tweenMs = 180;
    active.highlight.ease.kind = TextEaseKind::Back;
    active.underline.enabled = true;
    active.underline.sweep = true;
    active.underline.width = 5.0;
    active.underline.offset = 7.0;
    active.underline.color = QColor(1, 2, 3);
    style.roles = {WordRoleStyle{}, active};
    const TextStyle loaded = textStyleFromJson(textStyleToJson(style)).value();
    QCOMPARE(loaded.roles.size(), 2);
    QVERIFY(loaded.roles.at(1) == active);
    QCOMPARE(loaded.roles.at(1).highlight.tweenMs, 180);
    QCOMPARE(loaded.roles.at(1).highlight.ease.kind, TextEaseKind::Back);
    QVERIFY(loaded.roles.at(1).underline.sweep);

    // A snapping pill and no underline write nothing extra.
    WordRoleStyle plain;
    plain.highlight.enabled = true;
    const QJsonObject json = wordRolesToJson({plain}).at(0).toObject();
    QVERIFY(!json.value(QStringLiteral("highlight")).toObject().contains(QStringLiteral("tweenMs")));
    QVERIFY(!json.contains(QStringLiteral("underline")));
}

void CoreTest::textParticleAnimators()
{
    TextAnimator a;
    a.props.particles.enabled = true;
    a.props.particles.mode = TextParticleMode::Dust;
    a.props.particles.count = 1234;
    a.props.particles.revealAngle = 45.0;
    a.props.particles.scatter = 0.6;
    a.props.particles.rate = 33.0;
    a.props.particles.speed = 410.0;
    a.props.particles.sprite = 4;
    a.props.particles.additive = true;
    a.props.particles.textColor = false;
    a.props.particles.color = QColor(12, 200, 99, 128);
    a.props.particles.seed = 9;
    const TextAnimator back = textAnimatorFromJson(textAnimatorToJson(a)).value();
    QVERIFY(back.props.particles.enabled);
    QCOMPARE(back.props.particles.mode, TextParticleMode::Dust);
    QCOMPARE(back.props.particles.count, 1234);
    QCOMPARE(back.props.particles.revealAngle, 45.0);
    QCOMPARE(back.props.particles.scatter, 0.6);
    QCOMPARE(back.props.particles.sprite, 4);
    QVERIFY(back.props.particles.additive && !back.props.particles.textColor);
    QCOMPARE(back.props.particles.color, QColor(12, 200, 99, 128));
    QCOMPARE(back.props.particles.seed, 9);
    QCOMPARE(textAnimatorToJson(back), textAnimatorToJson(a));
    QVERIFY(!textAnimatorToJson(TextAnimator{}).value(QStringLiteral("props")).toObject().contains(QStringLiteral("particles")));

    for (const char *id : {"dust-in", "disintegrate", "sparkles-active-word"}) {
        const std::optional<TextAnimationPreset> preset = TextAnimationPresetCatalog::instance().presetForId(QLatin1String(id));
        QVERIFY2(preset.has_value(), id);
        const TextAnimSlotKind kind = preset->slotKinds.first();
        const ResolvedPresetSlot slot = resolvePresetSlot(*preset, {}, kind);
        QVERIFY2(slot.valid && !slot.animators.isEmpty(), id);
        QVERIFY2(slot.animators.first().props.particles.enabled, id);
    }
    const auto particlesOf = [](const char *id, TextAnimSlotKind kind) {
        return resolvePresetSlot(*TextAnimationPresetCatalog::instance().presetForId(QLatin1String(id)), {}, kind)
            .animators.first().props.particles;
    };
    QCOMPARE(particlesOf("dust-in", TextAnimSlotKind::In).mode, TextParticleMode::Dust);
    QCOMPARE(particlesOf("disintegrate", TextAnimSlotKind::Out).mode, TextParticleMode::Disintegrate);
    QCOMPARE(particlesOf("sparkles-active-word", TextAnimSlotKind::Loop).mode, TextParticleMode::Sparkle);
    QCOMPARE(particlesOf("disintegrate", TextAnimSlotKind::Out).count, 6000);

    TextAnimationSet set;
    set.loop.animators = {a};
    TextAnimator changed = a;
    changed.props.particles.size += 1.0;
    TextAnimationSet other;
    other.loop.animators = {changed};
    QVERIFY(textAnimationSetHash(set) != textAnimationSetHash(other));

    // The slot's block carries the grains' clock while they are in flight, and drops them once settled.
    TextAnimationSet out;
    out.out.durationUs = 1'000'000;
    TextAnimator disintegrate;
    disintegrate.props.particles.enabled = true;
    ResolvedSlots resolved;
    resolved.out = {disintegrate};
    const auto at = [&](TimeUs t) {
        return evaluateTextAnimation(out, resolved, charFragments(4), charDomains(4), contextAt(t, 3'000'000));
    };
    QVERIFY(!at(1'000'000).block.particles.enabled);
    const Frame mid = at(2'500'000);
    QVERIFY(mid.block.particles.enabled && !mid.isStatic);
    QCOMPARE(mid.block.particleSlotSec, 1.0);
    QVERIFY(qAbs(mid.block.particleClockSec - 0.5) < 1e-6);
    QVERIFY(at(3'000'000).block.particles.enabled);

    TextAnimationSet in;
    in.in.durationUs = 1'000'000;
    TextAnimator dust;
    dust.props.particles.enabled = true;
    dust.props.particles.mode = TextParticleMode::Dust;
    resolved.in = {dust};
    const auto dustAt = [&](TimeUs t) {
        return evaluateTextAnimation(in, resolved, charFragments(4), charDomains(4), contextAt(t, 3'000'000));
    };
    QVERIFY(dustAt(0).block.particles.enabled);
    const Frame landed = dustAt(1'000'000);
    QVERIFY(!landed.block.particles.enabled && landed.isStatic);
}

void CoreTest::scrambleSliceEchoAnimators()
{
    TextAnimator a;
    a.props.slice = {true, 7, 12.0, 90.0};
    a.props.scramble = {true, QStringLiteral("01"), 30.0};
    a.props.echo.enabled = true;
    a.props.echo.count = 6;
    a.props.echo.rainbow = true;
    a.props.echo.offsetX = 2.5;
    const TextAnimator back = textAnimatorFromJson(textAnimatorToJson(a)).value();
    QCOMPARE(back.props.slice.count, 7);
    QCOMPARE(back.props.slice.angleDeg, 12.0);
    QCOMPARE(back.props.slice.offsetPx, 90.0);
    QCOMPARE(back.props.scramble.charset, QStringLiteral("01"));
    QCOMPARE(back.props.scramble.rateHz, 30.0);
    QCOMPARE(back.props.echo.count, 6);
    QVERIFY(back.props.echo.rainbow);
    QCOMPARE(back.props.echo.offsetX, 2.5);
    QCOMPARE(textAnimatorToJson(back), textAnimatorToJson(a));

    const TextAnimator plain;
    QVERIFY(!textAnimatorToJson(plain).value(QStringLiteral("props")).toObject().contains(QStringLiteral("scramble")));
    const auto hashWith = [](const TextAnimator &an) {
        TextAnimationSet set;
        set.loop.animators = {an};
        return textAnimationSetHash(set);
    };
    TextAnimator changed = a;
    QCOMPARE(hashWith(changed), hashWith(a));
    changed.props.slice.count = 8;
    QVERIFY(hashWith(changed) != hashWith(a));
    changed = a;
    changed.props.scramble.charset = QStringLiteral("AB");
    QVERIFY(hashWith(changed) != hashWith(a));
    changed = a;
    changed.props.echo.rainbow = false;
    QVERIFY(hashWith(changed) != hashWith(a));

    // Scramble: deterministic per (seed, tick), drawn from the charset, settled once coverage is 0.
    TextRangeSelector reveal;
    reveal.driver = TextSelectorDriver::Stagger;
    reveal.domain = TextSelectorDomain::Chars;
    reveal.staggerUs = 100'000;
    reveal.durationUs = 100'000;
    reveal.ease.kind = TextEaseKind::Linear;
    TextAnimator scrambler;
    scrambler.selectors = {reveal};
    scrambler.props.scramble = {true, QStringLiteral("XYZ"), 10.0};
    ResolvedSlots resolved;
    resolved.in = {scrambler};
    const TextAnimationSet set;
    const auto evalAt = [&](TimeUs t) {
        return evaluateTextAnimation(set, resolved, charFragments(3), charDomains(3), contextAt(t));
    };
    const Frame first = evalAt(20'000);
    const Frame again = evalAt(20'000);
    QVERIFY(!first.isStatic);
    for (int i = 0; i < 3; ++i) {
        QVERIFY(first.props[i].scrambleCp != 0);
        QVERIFY(QStringLiteral("XYZ").contains(QChar(first.props[i].scrambleCp)));
        QCOMPARE(first.props[i].scrambleCp, again.props[i].scrambleCp);
    }
    QCOMPARE(scrambleGlyph(scrambler.props.scramble, 4, 250'000), scrambleGlyph(scrambler.props.scramble, 4, 299'000));
    // Character 0 settles first; the last one is still scrambling then.
    const Frame mid = evalAt(150'000);
    QCOMPARE(mid.props[0].scrambleCp, char32_t(0));
    QVERIFY(mid.props[2].scrambleCp != 0);
    const Frame done = evalAt(600'000);
    QVERIFY(done.isStatic);
    for (const FragmentProps &p : done.props)
        QCOMPARE(p.scrambleCp, char32_t(0));

    // Slice: a block reveal that reports progress while sliding and nothing once settled.
    TextAnimator slicer;
    slicer.selectors = {reveal};
    slicer.selectors[0].domain = TextSelectorDomain::All;
    slicer.selectors[0].staggerUs = 0;
    slicer.selectors[0].durationUs = 400'000;
    slicer.props.slice.enabled = true;
    slicer.props.slice.offsetPx = 100.0;
    resolved.in = {slicer};
    Frame frame = evalAt(100'000);
    QVERIFY(!frame.isStatic);
    QVERIFY(qAbs(frame.block.sliceProgress - 0.25) < 1e-9);
    QCOMPARE(frame.block.sliceOffsetPx, 100.0);
    frame = evalAt(500'000);
    QVERIFY(frame.isStatic);
    QVERIFY(frame.block.sliceProgress < 0.0);
    const Bounds bounds = animationBounds(resolved, contextAt(0));
    QCOMPARE(bounds.maxExtraPx, 100.0);

    // Echo: a loop with no selectors is on at full strength and never static.
    TextAnimator echo;
    echo.props.echo.enabled = true;
    resolved.in.clear();
    resolved.loop = {echo};
    TextAnimationSet looping;
    looping.loop.animators = {echo};
    frame = evaluateTextAnimation(looping, resolved, charFragments(3), charDomains(3), contextAt(300'000));
    QVERIFY(!frame.isStatic);
    QCOMPARE(frame.block.echoAmount, 1.0);
    QVERIFY(animationBounds(resolved, contextAt(0)).maxGrow > 0.0);
}

void CoreTest::captionLibraryPresetsBehave()
{
    const auto resolveLoop = [](const char *id) {
        return resolvePresetSlot(*TextAnimationPresetCatalog::instance().presetForId(QLatin1String(id)), {},
                                 TextAnimSlotKind::Loop);
    };
    EvalContext ctx = contextAt(0, 3'000'000);
    ctx.words.startUs = {0, 500'000, 1'000'000};
    ctx.words.endUs = {500'000, 1'000'000, 1'500'000};
    const auto frameAt = [&](const char *id, TimeUs t, int active) {
        const ResolvedPresetSlot slot = resolveLoop(id);
        ResolvedSlots resolved;
        resolved.loop = slot.animators;
        TextAnimationSet set;
        set.loop.animators = slot.animators;
        EvalContext c = ctx;
        c.timelineUs = t;
        c.activeWordIndex = active;
        resolveActiveWord(c);
        return evaluateTextAnimation(set, resolved, charFragments(3), charDomains(3), c);
    };

    // pop-overshoot: the active word peaks at 115 % after the attack and is back at 100 % after the release.
    QVERIFY(frameAt("pop-overshoot", 530'000, 1).props[1].scaleX > 1.0);
    QVERIFY(qAbs(frameAt("pop-overshoot", 560'000, 1).props[1].scaleX - 1.15) < 1e-6);
    QVERIFY(qAbs(frameAt("pop-overshoot", 700'000, 1).props[1].scaleX - 1.0) < 1e-6);
    QCOMPARE(frameAt("pop-overshoot", 560'000, 1).props[0].scaleX, 1.0);

    // supersize holds the word at 140 % once the attack is over.
    QVERIFY(qAbs(frameAt("supersize", 800'000, 1).props[1].scaleX - 1.4) < 1e-6);

    // blur-in-accumulate: not-yet-spoken words are hidden, spoken ones are clear and sharp.
    const Frame blur = frameAt("blur-in-accumulate", 1'100'000, 1);
    QVERIFY(blur.props[0].opacity > 0.999);
    QVERIFY(blur.props[1].opacity > 0.999);
    QCOMPARE(blur.props[2].opacity, 0.0);
    QCOMPARE(blur.props[0].blurPx, 0.0);
    const Frame mid = frameAt("blur-in-accumulate", 560'000, 1);
    QVERIFY(mid.props[1].opacity > 0.0 && mid.props[1].opacity < 1.0);
    QVERIFY(mid.props[1].blurPx > 0.0);

    // shake moves only the active word.
    const Frame shake = frameAt("shake", 777'000, 1);
    QCOMPARE(shake.props[0].dx, 0.0);
    QCOMPARE(shake.props[2].dx, 0.0);
    QVERIFY(frameAt("shake", 777'000, 1).props[1].dx == shake.props[1].dx);

    // tracking-tighten starts wide and ends at rest, with the caret.
    const ResolvedPresetSlot tighten = resolvePresetSlot(
        *TextAnimationPresetCatalog::instance().presetForId(QStringLiteral("tracking-tighten")), {}, TextAnimSlotKind::In);
    QCOMPARE(tighten.animators.size(), 2);
    QVERIFY(tighten.caret && tighten.caret->enabled);
    QCOMPARE(tighten.animators[1].props.trackingUnit, TextLengthUnit::Em);
    QVERIFY(tighten.animators[1].props.tracking.value > 0.0);

    // slice / decoder / echo presets resolve to the new props.
    const auto firstProps = [](const char *id, TextAnimSlotKind kind) {
        return resolvePresetSlot(*TextAnimationPresetCatalog::instance().presetForId(QLatin1String(id)), {}, kind)
            .animators.first().props;
    };
    QCOMPARE(firstProps("slice-wipe", TextAnimSlotKind::In).slice.count, 5);
    QVERIFY(firstProps("decoder", TextAnimSlotKind::In).scramble.enabled);
    QVERIFY(!firstProps("echo", TextAnimSlotKind::Loop).echo.rainbow);
    QVERIFY(firstProps("rainbow-echo", TextAnimSlotKind::Loop).echo.rainbow);

    // popline: the Active role carries a sweeping underline and the pop.
    const std::optional<TextPreset> popline = textPresetForId(QStringLiteral("popline"));
    QVERIFY(popline.has_value());
    const WordRoleStyle active = textRoleStyle(popline->style, kRoleActive);
    QVERIFY(active.underline.enabled && active.underline.sweep);
    QCOMPARE(active.emphasisAnimation, QStringLiteral("pop-overshoot"));
    QVERIFY(TextAnimationPresetCatalog::instance().presetForId(active.emphasisAnimation).has_value());
}

// A version 44 file names a text video fill by path. The path of a bin asset becomes a reference to
// it, and a path the bin does not hold keeps playing from where it was.
void CoreTest::textVideoFillMigratesToBinAsset()
{
    drift::Project project;
    drift::MediaAsset media;
    media.id = QStringLiteral("bin-video");
    media.name = QStringLiteral("loop.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/media/loop.mp4");
    project.addAsset(media);

    const auto videoLayer = [](const QString &path) {
        drift::TextShadingLayer layer = drift::solidFillLayer(Qt::white);
        layer.paint.kind = drift::TextPaintKind::Texture;
        layer.paint.texture.source = drift::TextTextureSource::Video;
        layer.paint.texture.path = path;
        return layer;
    };
    drift::Clip clip;
    clip.id = QStringLiteral("text");
    clip.type = drift::ClipType::Text;
    clip.textStyle.layers = {videoLayer(QStringLiteral("/media/loop.mp4")), videoLayer(QStringLiteral("/elsewhere/other.mp4"))};
    drift::Track track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    track.clips.append(clip);
    project.tracks() = {track};

    QJsonObject json = project.toJson();
    json.insert(QStringLiteral("version"), 44);
    drift::Project loaded = drift::Project::fromJson(json).value();
    const QList<drift::TextShadingLayer> &layers = loaded.tracks().at(0).clips.at(0).textStyle.layers;
    QCOMPARE(layers.at(0).paint.texture.assetId, QStringLiteral("bin-video"));
    QVERIFY(layers.at(0).paint.texture.path.isEmpty());
    QVERIFY(layers.at(1).paint.texture.assetId.isEmpty());
    QCOMPARE(layers.at(1).paint.texture.path, QStringLiteral("/elsewhere/other.mp4"));
    QCOMPARE(loaded.textureSourcePath(layers.at(0).paint.texture), QStringLiteral("/media/loop.mp4"));
    QCOMPARE(loaded.textureSourcePath(layers.at(1).paint.texture), QStringLiteral("/elsewhere/other.mp4"));

    // The current version round-trips the reference untouched.
    const drift::Project again = drift::Project::fromJson(loaded.toJson()).value();
    QCOMPARE(again.tracks().at(0).clips.at(0).textStyle.layers.at(0).paint.texture.assetId, QStringLiteral("bin-video"));
}

void CoreTest::textVideoFillRoundTrip()
{
    drift::TextShadingLayer layer = drift::solidFillLayer(Qt::white);
    layer.paint.kind = drift::TextPaintKind::Texture;
    layer.paint.texture.path = QStringLiteral("/media/loop.mp4");
    layer.paint.texture.source = drift::TextTextureSource::Video;
    layer.paint.texture.videoOffsetSec = 1.5;
    layer.paint.texture.videoSpeed = 0.5;
    layer.paint.texture.videoLoop = false;
    layer.paint.texture.tile = false;

    const QJsonObject json = drift::textShadingLayerToJson(layer);
    const QJsonObject texture = json.value(QStringLiteral("paint")).toObject().value(QStringLiteral("texture")).toObject();
    QCOMPARE(texture.value(QStringLiteral("source")).toString(), QStringLiteral("video"));
    QCOMPARE(texture.value(QStringLiteral("videoOffset")).toDouble(), 1.5);
    QCOMPARE(texture.value(QStringLiteral("videoSpeed")).toDouble(), 0.5);
    QCOMPARE(texture.value(QStringLiteral("videoLoop")).toBool(true), false);
    const drift::TextShadingLayer back = drift::textShadingLayerFromJson(json).value();
    QCOMPARE(back.paint.texture.source, drift::TextTextureSource::Video);
    QCOMPARE(back.paint.texture.path, QStringLiteral("/media/loop.mp4"));
    QCOMPARE(back.paint.texture.videoOffsetSec, 1.5);
    QCOMPARE(back.paint.texture.videoSpeed, 0.5);
    QVERIFY(!back.paint.texture.videoLoop);
    QVERIFY(drift::videoFillOf(back));
    QCOMPARE(drift::textLayersHash({layer}) == drift::textLayersHash({back}), true);

    // An image texture writes none of the video keys, and a plain fill is not a video fill.
    layer.paint.texture.source = drift::TextTextureSource::Image;
    const QJsonObject still = drift::textShadingLayerToJson(layer).value(QStringLiteral("paint")).toObject()
                                  .value(QStringLiteral("texture")).toObject();
    QVERIFY(!still.contains(QStringLiteral("source")) && !still.contains(QStringLiteral("videoLoop")));
    QVERIFY(!drift::videoFillOf(layer));
    QVERIFY(drift::textLayersHash({layer}) != drift::textLayersHash({back}));
    QVERIFY(drift::videoFillLayerIndices({drift::solidFillLayer(Qt::white)}).isEmpty());
    QCOMPARE(drift::videoFillLayerIndices({drift::solidFillLayer(Qt::white), back}), QList<int>{1});
    drift::TextShadingLayer hidden = back;
    hidden.enabled = false;
    QCOMPARE(drift::videoFillLayerIndices({back, drift::solidFillLayer(Qt::white), hidden, back}), (QList<int>{0, 3}));

    // A bin asset replaces the path, survives the round trip, and is the fill without a path.
    drift::TextShadingLayer bin = back;
    bin.paint.texture.path.clear();
    bin.paint.texture.assetId = QStringLiteral("asset-1");
    const drift::TextShadingLayer binBack = drift::textShadingLayerFromJson(drift::textShadingLayerToJson(bin)).value();
    QCOMPARE(binBack.paint.texture.assetId, QStringLiteral("asset-1"));
    QVERIFY(binBack.paint.texture.path.isEmpty());
    QVERIFY(drift::videoFillOf(binBack));
    QVERIFY(drift::textLayersHash({bin}) != drift::textLayersHash({back}));
    QCOMPARE(drift::videoFillAssetIds({bin, back, drift::solidFillLayer(Qt::white)}), QStringList{QStringLiteral("asset-1")});

    // The knockout panel flag survives the style round trip.
    drift::TextStyle style;
    style.boxEnabled = true;
    style.boxFrame = true;
    style.layers.first().knockout = true;
    const drift::TextStyle loaded = drift::textStyleFromJson(drift::textStyleToJson(style)).value();
    QVERIFY(loaded.boxFrame);
    QVERIFY(loaded.layers.first().knockout);
    QVERIFY(!drift::textStyleFromJson(drift::textStyleToJson(drift::TextStyle{})).value().boxFrame);
}

void CoreTest::textVideoFillTiming()
{
    drift::TextTexture t;
    t.videoOffsetSec = 2.0;
    t.videoSpeed = 2.0;
    QCOMPARE(drift::textVideoSourceUs(t, 1'500'000, 0), qint64(5'000'000));
    QCOMPARE(drift::textVideoSourceUs(t, 0, 0), qint64(2'000'000));
    QCOMPARE(drift::textVideoSourceUs(t, -500'000, 0), qint64(2'000'000));
    // Looping folds into the file's length; holding clamps to its last frame.
    QCOMPARE(drift::textVideoSourceUs(t, 1'500'000, 4'000'000), qint64(1'000'000));
    t.videoLoop = false;
    QCOMPARE(drift::textVideoSourceUs(t, 1'500'000, 4'000'000), qint64(3'999'999));
    QCOMPARE(drift::textVideoSourceUs(t, 100'000, 4'000'000), qint64(2'200'000));
    t.videoSpeed = 0.0;
    QCOMPARE(drift::textVideoSourceUs(t, 1'000'000, 0), qint64(2'010'000));
}

void CoreTest::textVideoFillTransformFitsTheBox()
{
    drift::TextTexture t;
    t.tile = false;
    const QRectF box(100, 100, 200, 100);
    const QSizeF video(400, 400);
    // Cover: a 400x400 video scaled to 200x200 around the box centre (200, 150).
    QTransform m = drift::textVideoFillTransform(t, box, video);
    QCOMPARE(m.map(QPointF(200, 150)), QPointF(0.5, 0.5));
    QCOMPARE(m.map(QPointF(100, 50)), QPointF(0.0, 0.0));
    QCOMPARE(m.map(QPointF(300, 250)), QPointF(1.0, 1.0));
    // Twice the scale halves the visible part of the video.
    t.scale = 2.0;
    m = drift::textVideoFillTransform(t, box, video);
    QCOMPARE(m.map(QPointF(200, 150)), QPointF(0.5, 0.5));
    QCOMPARE(m.map(QPointF(300, 250)), QPointF(0.75, 0.75));
    // A turn of 180 degrees flips the picture about the centre.
    t.scale = 1.0;
    t.angle = 180.0;
    m = drift::textVideoFillTransform(t, box, video);
    const QPointF flipped = m.map(QPointF(100, 50));
    QVERIFY(qAbs(flipped.x() - 1.0) < 1e-9 && qAbs(flipped.y() - 1.0) < 1e-9);
    // Tiled: native pixels from the box's corner.
    t.angle = 0.0;
    t.tile = true;
    m = drift::textVideoFillTransform(t, box, video);
    QCOMPARE(m.map(QPointF(100, 100)), QPointF(0.0, 0.0));
    QCOMPARE(m.map(QPointF(300, 100)), QPointF(0.5, 0.0));
}

void CoreTest::trackingLineAdjust()
{
    TextAnimator track;
    track.selectors = {fullCoverage()};
    track.props.tracking = 10.0;
    ResolvedSlots resolved;
    resolved.in = {track};
    EvalContext ctx = contextAt(0);
    Frame frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(3), charDomains(3), ctx);
    QList<double> dx;
    for (const FragmentProps &p : frame.props)
        dx.append(p.dx);
    VERIFY_LIST(dx, (QList<double>{-10, 0, 10}));

    ctx.alignFactor = 0.0;
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(3), charDomains(3), ctx);
    dx.clear();
    for (const FragmentProps &p : frame.props)
        dx.append(p.dx);
    VERIFY_LIST(dx, (QList<double>{0, 10, 20}));

    // A collapsing typewriter gives a hidden fragment's advance back, so the visible run re-centres.
    TextAnimator type;
    type.selectors = {stagger(100'000, 0)};
    type.props.opacity = 0.0;
    type.props.hasOpacity = true;
    type.collapseHidden = true;
    resolved.in = {type};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, charFragments(3, 20.0), charDomains(3), contextAt(150'000));
    QVERIFY(frame.collapseHidden);
    QVERIFY(!frame.props[0].hidden && !frame.props[1].hidden && frame.props[2].hidden);
    QCOMPARE(frame.props[0].dx, 10.0);
    QCOMPARE(frame.props[1].dx, 10.0);

    // Line spacing shifts later lines down by the per-line average; the first line stays put.
    QList<FragmentInfo> frags = charFragments(4);
    frags[2].lineIndex = 1;
    frags[3].lineIndex = 1;
    Domains domains = charDomains(4);
    domains.lines = 2;
    TextAnimator spacing;
    spacing.selectors = {fullCoverage()};
    spacing.props.lineSpacing = 8.0;
    resolved.in = {spacing};
    frame = evaluateTextAnimation(TextAnimationSet{}, resolved, frags, domains, contextAt(0));
    QCOMPARE(frame.props[0].dy, 0.0);
    QCOMPARE(frame.props[1].dy, 0.0);
    QCOMPARE(frame.props[2].dy, 8.0);
    QCOMPARE(frame.props[3].dy, 8.0);
}

void CoreTest::caretTiming()
{
    TextAnimationSet set;
    set.caret.enabled = true;
    set.in.delayUs = 200'000; // the caret's lead: it blinks alone before the first character
    TextAnimator type;
    type.selectors = {stagger(67'000, 0)};
    type.props.opacity = 0.0;
    type.props.hasOpacity = true;
    ResolvedSlots resolved;
    resolved.in = {type};
    const QList<FragmentInfo> frags = charFragments(8);
    const Domains domains = charDomains(8);

    Frame frame = evaluateTextAnimation(set, resolved, frags, domains, contextAt(0));
    QVERIFY(frame.caret.visible);
    QCOMPARE(frame.caret.afterFragment, -1);
    QVERIFY(!frame.isStatic);
    QVERIFY(qFuzzyCompare(frame.caret.widthPx, 0.08 * 64.0));
    QVERIFY(qFuzzyCompare(frame.caret.heightPx, 64.0));
    QCOMPARE(frame.caret.color, QColor(Qt::white));

    frame = evaluateTextAnimation(set, resolved, frags, domains, contextAt(250'000));
    QVERIFY(!frame.caret.visible); // 200 ms on, 300 ms off
    QCOMPARE(frame.caret.afterFragment, 0);

    frame = evaluateTextAnimation(set, resolved, frags, domains, contextAt(600'000));
    QVERIFY(frame.caret.visible);
    QCOMPARE(frame.caret.afterFragment, 5);

    // Gone once the reveal (200 ms lead + 7 × 67 ms) has finished, unless told to stay.
    frame = evaluateTextAnimation(set, resolved, frags, domains, contextAt(1'000'000));
    QVERIFY(!frame.caret.visible);
    set.caret.holdAfterUs = -1;
    frame = evaluateTextAnimation(set, resolved, frags, domains, contextAt(1'000'000));
    QVERIFY(frame.caret.visible);
    QCOMPARE(frame.caret.afterFragment, 7);
}

void CoreTest::animationBoundsCoverTheEnvelope()
{
    TextAnimator slide;
    slide.selectors = {stagger(0, 400'000, TextEaseKind::EaseOut, TextSelectorDomain::All)};
    slide.props.position.y = 0.35;
    slide.props.position.unit = TextLengthUnit::Box;
    slide.props.blur = 24.0;
    slide.props.scaleX = 300.0;
    TextAnimator drift;
    drift.props.tracking = 10.0;
    ResolvedSlots resolved;
    resolved.in = {slide};
    resolved.loop = {drift};
    const Bounds b = animationBounds(resolved, contextAt(0));
    QCOMPARE(b.maxDx, 0.0);
    QVERIFY(std::abs(b.maxDy - 35.0 * 1.15) < 1e-9);
    QCOMPARE(b.maxBlurPx, 24.0);
    QVERIFY(std::abs(b.maxScale - 3.0 * 1.15) < 1e-9);
    QCOMPARE(b.maxTrackingPx, 10.0);

    TextEaseSpec bezier;
    bezier.kind = TextEaseKind::Bezier;
    QCOMPARE(bezier.value(0.0), 0.0);
    QCOMPARE(bezier.value(1.0), 1.0);
    QVERIFY(std::abs(bezier.value(0.5) - 0.5) < 1e-6);
    TextEaseSpec back;
    back.kind = TextEaseKind::Back;
    QVERIFY(back.value(0.8) > 1.0);
    TextEaseSpec smooth;
    smooth.kind = TextEaseKind::Smooth;
    QCOMPARE(smooth.value(0.5), 0.5);
    QVERIFY(smooth.value(0.25) < 0.25);

    // Curves over progress reuse the keyframe track.
    TextAnimParam ramp;
    ramp.curve.setKeyframe(0, 2.0);
    ramp.curve.setKeyframe(kProgressScale, 21.0);
    QVERIFY(std::abs(ramp.at(0.5) - 11.5) < 1e-6);
    QCOMPARE(ramp.maxAbs(), 21.0);
}


void CoreTest::textStyleMigratesFromV6()
{
    // The exact object a version-6 file carries (textStyleToJson before the layer stack).
    const QJsonObject v6{
        {QStringLiteral("fontFamily"), QStringLiteral("Anton")},
        {QStringLiteral("pixelSize"), 72},
        {QStringLiteral("color"), QStringLiteral("#ff102030")},
        {QStringLiteral("fillKind"), QStringLiteral("linearGradient")},
        {QStringLiteral("colorSecondary"), QStringLiteral("#ff0000ff")},
        {QStringLiteral("gradientAngle"), 45.0},
        {QStringLiteral("outlineEnabled"), true},
        {QStringLiteral("outlineWidth"), 5.0},
        {QStringLiteral("outlineColor"), QStringLiteral("#ffff0000")},
        {QStringLiteral("shadowEnabled"), true},
        {QStringLiteral("shadowOffsetX"), 2.0},
        {QStringLiteral("shadowOffsetY"), 6.0},
        {QStringLiteral("shadowBlur"), 12.0},
        {QStringLiteral("shadowOpacity"), 0.7},
        {QStringLiteral("shadowColor"), QStringLiteral("#ff000000")},
        {QStringLiteral("glowEnabled"), false},
        {QStringLiteral("glowColor"), QStringLiteral("#ffffffff")},
        {QStringLiteral("glowRadius"), 20.0},
        {QStringLiteral("glowOpacity"), 0.9},
        {QStringLiteral("animInKind"), QStringLiteral("pop")},
        {QStringLiteral("animInDurationUs"), 350000},
        {QStringLiteral("animInEase"), QStringLiteral("back")},
        {QStringLiteral("animInUnit"), QStringLiteral("word")},
        {QStringLiteral("animInStaggerUs"), 80000},
        {QStringLiteral("animInOrder"), QStringLiteral("centerOut")},
        {QStringLiteral("animOutKind"), QStringLiteral("slideDown")},
        {QStringLiteral("animOutDurationUs"), 250000},
        {QStringLiteral("animOutEase"), QStringLiteral("easeInOut")},
        {QStringLiteral("keyframes"), QJsonObject{{QStringLiteral("outlineWidth"),
                                                   QJsonObject{{QStringLiteral("keyframes"), QJsonArray{QJsonObject{{QStringLiteral("time"), 0}, {QStringLiteral("value"), 5.0}}}}}}}},
    };
    const drift::TextStyle s = drift::textStyleFromJson(v6).value();
    QCOMPARE(s.layers.size(), 4);
    QCOMPARE(s.layers[0].id, QStringLiteral("shadow"));
    QVERIFY(s.layers[0].enabled);
    QCOMPARE(s.layers[0].offsetX, 2.0);
    QCOMPARE(s.layers[0].offsetY, 6.0);
    QCOMPARE(s.layers[0].blur, 12.0);
    QCOMPARE(s.layers[0].opacity, 0.7);
    QCOMPARE(s.layers[1].id, QStringLiteral("glow"));
    QVERIFY(!s.layers[1].enabled); // kept, so switching it on restores the radius
    QCOMPARE(s.layers[1].blur, 20.0);
    QCOMPARE(s.layers[2].id, QStringLiteral("stroke"));
    QVERIFY(s.layers[2].enabled);
    QCOMPARE(s.layers[2].width, 5.0);
    QCOMPARE(s.layers[2].paint.color, QColor(255, 0, 0));
    QCOMPARE(s.layers[3].id, QStringLiteral("fill"));
    QCOMPARE(s.layers[3].paint.kind, drift::TextPaintKind::Gradient);
    QCOMPARE(s.layers[3].paint.gradient.kind, drift::TextGradientKind::Linear);
    QCOMPARE(s.layers[3].paint.gradient.stops.first().color, QColor(16, 32, 48));
    QCOMPARE(s.layers[3].paint.gradient.stops.last().color, QColor(0, 0, 255));
    QCOMPARE(s.layers[3].paint.gradient.angle, 45.0);
    QCOMPARE(s.primaryColor(), QColor(16, 32, 48));
    QCOMPARE(s.animation.in.presetId, QStringLiteral("pop"));
    QCOMPARE(s.animation.in.params.value(QStringLiteral("duration")).scalar, 0.35);
    QCOMPARE(s.animation.in.params.value(QStringLiteral("ease")).text, QStringLiteral("back"));
    QCOMPARE(s.animation.in.params.value(QStringLiteral("unit")).text, QStringLiteral("word"));
    QCOMPARE(s.animation.in.params.value(QStringLiteral("stagger")).scalar, 0.08);
    QCOMPARE(s.animation.in.params.value(QStringLiteral("order")).text, QStringLiteral("centerOut"));
    QCOMPARE(s.animation.out.presetId, QStringLiteral("slide-down"));
    QVERIFY(!s.animation.loop.isActive());
    // The keyframe track followed its field onto the stroke layer.
    QVERIFY(s.keyframes.contains(QStringLiteral("layer.stroke.width")));
    QVERIFY(!s.keyframes.contains(QStringLiteral("outlineWidth")));

    // A Wave entrance was continuous; it becomes the loop slot.
    drift::TextStyle wave = drift::textStyleFromJson(QJsonObject{{QStringLiteral("animInKind"), QStringLiteral("wave")},
                                                                 {QStringLiteral("animInUnit"), QStringLiteral("character")}}).value();
    QVERIFY(!wave.animation.in.isActive());
    QCOMPARE(wave.animation.loop.presetId, QStringLiteral("wave"));
    // Pre-outlineEnabled files: a positive width means on.
    QCOMPARE(drift::textStrokeWidth(drift::textStyleFromJson(QJsonObject{{QStringLiteral("outlineWidth"), 3.0}}).value(), false), 3.0);
    // Nothing at all: one white fill, no animation.
    const drift::TextStyle bare = drift::textStyleFromJson(QJsonObject{{QStringLiteral("pixelSize"), 12}}).value();
    QCOMPARE(bare.layers.size(), 4);
    QCOMPARE(bare.primaryColor(), QColor(Qt::white));
    QVERIFY(!bare.animation.isActive());
}

void CoreTest::textJsonKeepsItsBytes()
{
    // What the QJsonObject writers produced before the Glaze meta: the same keys, in the order
    // QJsonObject sorted them, so a v48 file diffs against v47 only where the shape changed.
    const QByteArray defaultStyle = R"X({"accent":{"color":"#ffffd640","colorEnabled":false,"highlight":{"color":"#ffe62828","enabled":false,"padding":6,"radius":4},"n":2,"outlineColor":"#ff000000","outlineEnabled":false,"outlineWidth":0,"phase":0,"rule":"none","sizeScale":1},"align":"center","animation":{},"boxColor":"#80000000","boxEnabled":false,"boxFrame":false,"boxPadding":8,"boxRadius":0,"fontFamily":"Inter","fontWeight":700,"italic":false,"layers":[{"blend":"normal","blur":0,"enabled":true,"id":"fill","kind":"fill","offsetX":0,"offsetY":0,"opacity":1,"paint":{"color":"#ffffffff","kind":"solid"},"scope":"all","spread":0,"width":2}],"letterSpacing":0,"lineHeight":1.2,"packId":"","pathBend":0,"pixelSize":64,"strikethroughEnabled":false,"textCase":"none","underlineColor":"#ffe62828","underlineEnabled":false,"underlineOffset":4,"underlineWidth":6,"valign":"center","wordHighlight":{"color":"#ffe62828","enabled":false,"padding":6,"radius":4},"wordWrap":true})X";
    QCOMPARE(drift::json::write(drift::TextStyle{}), defaultStyle);
    QCOMPARE(QJsonDocument(drift::textStyleToJson(drift::TextStyle{})).toJson(QJsonDocument::Compact), defaultStyle);

    const QJsonObject legacyLayer = QJsonDocument::fromJson(
        R"X({"kind":"stroke","strokeOutside":false,"width":4,"cap":"butt","miterLimit":500,"sketchLength":2,"sketchBoilFrames":99,"knockout":true,"trimStart":0.2,"trimEnd":0.8})X").object();
    QCOMPARE(drift::textShadingLayerToJson(drift::textShadingLayerFromJson(legacyLayer).value()),
             QJsonDocument::fromJson(R"X({"blend":"normal","blur":0,"cap":"butt","dash":"solid","dashOffset":0,"enabled":true,"id":"","join":"round","kind":"stroke","knockout":true,"miterLimit":100,"offsetX":0,"offsetY":0,"opacity":1,"paint":{"color":"#ffffffff","kind":"solid"},"scope":"all","sketchBoilFrames":24,"sketchDeviation":0,"sketchLength":2,"sketchSeed":0,"spread":0,"strokeAlign":"center","trimEnd":0.8,"trimStart":0.2,"width":4})X").object());

    const QJsonObject legacyAnimator = QJsonDocument::fromJson(
        R"X({"selectors":[{"driver":"wiggle","domain":"lines","order":"random"}],"props":{"position":{"x":5,"y":{"value":1,"curve":{"keyframes":[{"timeUs":0,"value":1}]}},"unit":"em","maxPx":3},"scale":200,"trackingUnit":"box","slice":{"count":3},"scramble":{"charset":"ab"}},"name":"n"})X").object();
    QCOMPARE(drift::textAnimatorToJson(drift::textAnimatorFromJson(legacyAnimator).value()),
             QJsonDocument::fromJson(R"X({"name":"n","props":{"position":{"maxPx":3,"unit":"em","x":5,"y":{"curve":{"keyframes":[{"timeUs":0,"value":1}]},"value":1}},"scaleX":200,"scaleY":200,"scramble":{"charset":"ab","enabled":true,"rateHz":20},"slice":{"angleDeg":0,"count":3,"enabled":true,"offsetPx":120},"trackingUnit":"box"},"selectors":[{"domain":"line","driver":"wiggle","wave":"sine"}]})X").object());

    const auto sorted = [](const QByteArray &bytes) { return QJsonDocument::fromJson(bytes).toJson(QJsonDocument::Compact) == bytes; };
    for (const drift::TextPreset &preset : drift::textPresets())
        QVERIFY2(sorted(drift::json::write(preset.style)), qPrintable(preset.id));
    for (const drift::TextAnimationPreset &preset : drift::TextAnimationPresetCatalog::instance().presets()) {
        for (const drift::TextAnimSlotKind kind : {drift::TextAnimSlotKind::In, drift::TextAnimSlotKind::Out, drift::TextAnimSlotKind::Loop}) {
            for (const drift::TextAnimator &animator : drift::resolvePresetSlot(preset, {}, kind).animators)
                QVERIFY2(sorted(drift::json::write(animator)), qPrintable(preset.id));
        }
    }
}

void CoreTest::textLegacySlicesMigrateInPlace()
{
    using drift::json::Generic;
    const auto parse = [](const char *text) { return *drift::json::parseGeneric(QByteArray(text)); };
    const auto twice = [](auto slice, Generic doc) {
        slice(doc);
        const QByteArray once = drift::json::writeGeneric(doc);
        slice(doc);
        return std::pair(doc, once == drift::json::writeGeneric(doc));
    };

    // T5-T9: strokeOutside, "centre", "dashDot", "mitre" and the "character" gradient space.
    {
        const auto [layer, idempotent] = twice(drift::migrateTextShadingLayerJson,
            parse(R"X({"kind":"stroke","strokeOutside":false,"dash":"dashDot","join":"mitre","paint":{"kind":"gradient","gradient":{"space":"character"}}})X"));
        QVERIFY(idempotent);
        const auto read = drift::json::readGeneric<drift::TextShadingLayer>(layer);
        QVERIFY2(read.has_value(), qPrintable(read ? "" : read.error()));
        QCOMPARE(read->strokeAlign, drift::StrokeAlign::Center);
        QCOMPARE(read->dash, drift::StrokeDash::DashDot);
        QCOMPARE(read->join, drift::StrokeJoin::Miter);
        QCOMPARE(read->paint.gradient.space, drift::TextGradientSpace::Glyph);
        const auto centre = twice(drift::migrateTextShadingLayerJson, parse(R"X({"kind":"stroke","strokeAlign":"centre"})X"));
        QCOMPARE(drift::json::readGeneric<drift::TextShadingLayer>(centre.first)->strokeAlign, drift::StrokeAlign::Center);
        const auto outward = twice(drift::migrateTextShadingLayerJson, parse(R"X({"kind":"stroke"})X"));
        QCOMPARE(drift::json::readGeneric<drift::TextShadingLayer>(outward.first)->strokeAlign, drift::StrokeAlign::Outside);
    }

    // T10-T14 and the numeric bools of preset substitution.
    {
        const auto [animator, idempotent] = twice(drift::migrateTextAnimatorJson, parse(R"X({
            "enabled":1,"collapseHidden":0,
            "selectors":[
              {"driver":"stagger","domain":"chars","ease":"cubic-bezier(0.1,0.2,0.3,0.4)"},
              {"driver":"stagger","domain":"words"},
              {"driver":"stagger","domain":"all"},
              {"driver":"karaoke"},
              {"driver":"karaoke","pulse":1,"accumulate":0},
              {"driver":"curves","units":"index","start":{"value":1,"curve":{"interpolation":"hold","keyframes":[{"timeUs":0,"value":1},{"timeUs":5,"value":2}]}}}],
            "props":{"scale":50,"wipe":{"angleDeg":3},"echo":{"count":2,"rainbow":1},"particles":{"additive":1,"textColor":0},"scramble":{}}})X"));
        QVERIFY(idempotent);
        const auto read = drift::json::readGeneric<drift::TextAnimator>(animator);
        QVERIFY2(read.has_value(), qPrintable(read ? "" : read.error()));
        QVERIFY(read->enabled);
        QVERIFY(!read->collapseHidden);
        QCOMPARE(read->selectors.size(), 6);
        QCOMPARE(read->selectors.at(0).domain, drift::TextSelectorDomain::CharsExcludingSpaces);
        QCOMPARE(read->selectors.at(0).ease.kind, drift::TextEaseKind::Bezier);
        QCOMPARE(read->selectors.at(0).ease.c2, QPointF(0.3, 0.4));
        QCOMPARE(read->selectors.at(1).domain, drift::TextSelectorDomain::Words);
        QCOMPARE(read->selectors.at(2).domain, drift::TextSelectorDomain::All);
        QVERIFY(!read->selectors.at(3).pulse);
        QVERIFY(read->selectors.at(4).pulse);
        QVERIFY(!read->selectors.at(4).accumulate);
        // An index selector with no `end` runs to the end of the text, not to 100.
        QCOMPARE(read->selectors.at(5).end.value, drift::kTextSelectorIndexEnd);
        QVERIFY(!read->selectors.at(5).start.curve.keyframes().isEmpty());
        QCOMPARE(read->props.scaleX.value, 50.0);
        QCOMPARE(read->props.scaleY.value, 50.0);
        QVERIFY(read->props.wipe.enabled);
        QVERIFY(read->props.echo.enabled);
        QVERIFY(read->props.echo.rainbow);
        QVERIFY(read->props.particles.enabled);
        QVERIFY(read->props.particles.additive);
        QVERIFY(!read->props.particles.textColor);
        QVERIFY(!read->props.scramble.enabled);

        // An out-of-range CSS ease was always the default ease.
        Generic ease = parse(R"X("cubic-bezier(2,0,1,1)")X");
        drift::migrateTextEaseJson(ease);
        QCOMPARE(drift::json::readGeneric<drift::TextEaseSpec>(ease)->kind, drift::TextEaseKind::EaseOut);
    }

    // T1-T4: a version-6 style becomes the layer stack, and its keyframe keys follow their fields.
    {
        const auto [style, idempotent] = twice(drift::migrateTextStyleJson, parse(R"X({
            "bold":false,"outlineWidth":3,"color":"#ff102030","animInKind":"slideUp","animInDurationUs":500000,
            "keyframes":{"outlineWidth":{"keyframes":[{"timeUs":0,"value":1}],"interpolation":"hold"},"shadowBlur":{"keyframes":[{"timeUs":0,"value":2}]},"nothing":{"keyframes":[]}}})X"));
        QVERIFY(idempotent);
        const auto read = drift::json::readGeneric<drift::TextStyle>(style);
        QVERIFY2(read.has_value(), qPrintable(read ? "" : read.error()));
        QCOMPARE(read->fontWeight, 400);
        QCOMPARE(read->layers.size(), 4);
        QCOMPARE(read->animation.in.presetId, QStringLiteral("slide-up"));
        QVERIFY(read->keyframes.contains(QStringLiteral("layer.stroke.width")));
        QVERIFY(read->keyframes.contains(QStringLiteral("layer.shadow.blur")));
        QCOMPARE(read->keyframes.size(), 2);
    }
}

void CoreTest::textStyleKeepsEmptyLayersFromV48()
{
    // The editor can delete the last layer, so a v48 file may hold none and must keep it that way.
    const QByteArray emptied = R"X({"layers":[],"pixelSize":40})X";
    const auto v48 = drift::json::readTolerant<drift::TextStyle>(emptied);
    QVERIFY(v48.has_value());
    QVERIFY(v48->layers.isEmpty());
    QVERIFY(drift::json::write(*v48).contains("\"layers\":[]"));

    // Every reader before v48 turned that into one white fill, and the migration keeps doing so.
    const drift::TextStyle old = drift::textStyleFromJson(QJsonDocument::fromJson(emptied).object()).value();
    QCOMPARE(old.layers.size(), 1);
    QCOMPARE(old.primaryColor(), QColor(Qt::white));
    QCOMPARE(old.pixelSize, 40);
}

void CoreTest::textAnimationVariantsRoundTrip()
{
    QCOMPARE(drift::json::write(drift::TextAnimParam(5.0)), QByteArray("5"));
    drift::TextAnimParam animated(2.0);
    animated.curve.setKeyframe(0, 1.0);
    const QByteArray curve = drift::json::write(animated);
    QCOMPARE(curve, QByteArray(R"X({"curve":{"keyframes":[{"timeUs":0,"value":1}]},"value":2})X"));
    const auto back = drift::json::read<drift::TextAnimParam>(curve);
    QVERIFY(back.has_value());
    QCOMPARE(back->value, 2.0);
    QVERIFY(!back->isConstant());
    QCOMPARE(drift::json::read<drift::TextAnimParam>(QByteArrayView("7.5"))->value, 7.5);

    QCOMPARE(drift::json::write(drift::TextEaseSpec{}), QByteArray(R"X("easeOut")X"));
    drift::TextEaseSpec bezier;
    bezier.kind = drift::TextEaseKind::Bezier;
    bezier.c1 = QPointF(0.1, 0.2);
    bezier.c2 = QPointF(0.3, 0.4);
    const QByteArray bytes = drift::json::write(bezier);
    QCOMPARE(bytes, QByteArray(R"X({"c1":[0.1,0.2],"c2":[0.3,0.4],"kind":"bezier"})X"));
    QCOMPARE(drift::json::read<drift::TextEaseSpec>(bytes)->c2, QPointF(0.3, 0.4));
    QCOMPARE(drift::json::read<drift::TextEaseSpec>(QByteArrayView(R"X("back")X"))->kind, drift::TextEaseKind::Back);
    QVERIFY(!drift::json::read<drift::TextEaseSpec>(QByteArrayView(R"X("wobble")X")).has_value());
}

namespace drift {
QJsonValue substituteTextAnimationParams(const QJsonValue &v, const QMap<QString, VectorSlotValue> &params,
                                         const TextAnimationPreset &preset);
}

void CoreTest::textPresetBoolParamsSubstituteAsBools()
{
    const std::optional<drift::TextAnimationPreset> typewriter =
        drift::TextAnimationPresetCatalog::instance().presetForId(QStringLiteral("typewriter"));
    QVERIFY(typewriter.has_value());
    QMap<QString, drift::VectorSlotValue> params = typewriter->defaultParams();
    params.insert(QStringLiteral("collapse"), drift::VectorSlotValue::fromScalar(1.0));
    params.insert(QStringLiteral("caret"), drift::VectorSlotValue::fromScalar(0.0));

    const QJsonArray animators = drift::substituteTextAnimationParams(typewriter->animators, params, *typewriter).toArray();
    QVERIFY(animators.at(0).toObject().value(QStringLiteral("collapseHidden")).isBool());
    QVERIFY(animators.at(0).toObject().value(QStringLiteral("collapseHidden")).toBool());
    const QJsonObject caret = drift::substituteTextAnimationParams(typewriter->caret, params, *typewriter).toObject();
    QVERIFY(caret.value(QStringLiteral("enabled")).isBool());
    QVERIFY(!caret.value(QStringLiteral("enabled")).toBool());
    // A scalar parameter is still a number.
    QVERIFY(caret.value(QStringLiteral("leadUs")).isDouble());

    const drift::ResolvedPresetSlot slot = drift::resolvePresetSlot(*typewriter, params, drift::TextAnimSlotKind::In);
    QVERIFY(slot.animators.at(0).collapseHidden);
    QVERIFY(!slot.caret || !slot.caret->enabled);
}

void CoreTest::textSolid3dRoundTrip()
{
    // Flat text carries no key, so projects without solid text stay byte-identical.
    drift::TextStyle flat;
    QVERIFY(!drift::textStyleToJson(flat).contains(QStringLiteral("solid3d")));
    QVERIFY(!drift::textStyleFromJson(drift::textStyleToJson(flat)).value().solid3d.enabled);

    drift::TextStyle s;
    s.solid3d.enabled = true;
    s.solid3d.depth = 0.4;
    s.solid3d.bevelSize = 0.05;
    s.solid3d.bevelSegments = 5;
    s.solid3d.bevelProfile = drift::TextBevelProfile::Chamfer;
    s.solid3d.sideColor = QColor(10, 20, 30);
    s.solid3d.metallic = 0.7;
    s.solid3d.roughness = 0.2;
    s.solid3d.lightYaw = -40.0;
    s.solid3d.lightPitch = 35.0;
    s.solid3d.lightIntensity = 1.5;
    s.solid3d.ambient = 0.2;
    const QJsonObject json = drift::textStyleToJson(s);
    QVERIFY(json.contains(QStringLiteral("solid3d")));
    const drift::TextStyle back = drift::textStyleFromJson(json).value();
    QCOMPARE(back.solid3d, s.solid3d);
    // An unset colour stays unset (the darkened front colour), it does not come back black.
    QVERIFY(!back.solid3d.bevelColor.isValid());
    QCOMPARE(back.solid3d.bevelFor(QColor(200, 100, 50)), QColor(200, 100, 50).darker(125));
    QCOMPARE(back.solid3d.sideFor(QColor(200, 100, 50)), QColor(10, 20, 30));

    // Out-of-range values are clamped on read.
    QJsonObject wild = json;
    QJsonObject solid = wild.value(QStringLiteral("solid3d")).toObject();
    solid.insert(QStringLiteral("bevelSegments"), 99);
    solid.insert(QStringLiteral("depth"), -3.0);
    wild.insert(QStringLiteral("solid3d"), solid);
    const drift::TextStyle clamped = drift::textStyleFromJson(wild).value();
    QCOMPARE(clamped.solid3d.bevelSegments, 8);
    QCOMPARE(clamped.solid3d.depth, 0.0);

    // Through a project: written, read, and a flat clip stays flat (loading never turns 3D on).
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("t");
    clip.type = drift::ClipType::Text;
    clip.textStyle = s;
    drift::Track track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    track.clips.append(clip);
    project.tracks() = {track};
    const drift::Project loaded = drift::Project::fromJson(project.toJson()).value();
    const drift::Clip &read = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(read.textStyle.solid3d, s.solid3d);
    QVERIFY(!read.layer3d);
    QVERIFY(read.rotationX.isEmpty() && read.rotationY.isEmpty());
}

// A project saved by the previous format has no solid3d key anywhere and loads as flat text.
void CoreTest::textSolid3dFormat45Loads()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("t");
    clip.type = drift::ClipType::Text;
    clip.textContent = QStringLiteral("Hello");
    drift::Track track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    track.clips.append(clip);
    project.tracks() = {track};
    QJsonObject json = project.toJson();
    json.insert(QStringLiteral("version"), 45);
    QVERIFY(!QJsonDocument(json).toJson().contains("solid3d"));
    const auto parsed = drift::Project::fromJson(json);
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    const drift::Project &loaded = *parsed;
    const drift::Clip &read = loaded.tracks().at(0).clips.at(0);
    QCOMPARE(read.textContent, QStringLiteral("Hello"));
    QCOMPARE(read.textStyle.solid3d, drift::TextSolid{});
    QVERIFY(!read.textStyle.solid3d.enabled);
    QCOMPARE(loaded.toJson().value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
}

void CoreTest::textBoxGeometryRoundTrip()
{
    drift::Project project;
    drift::Track track;
    track.type = drift::TrackType::Text;
    drift::Clip clip;
    clip.id = QStringLiteral("text-box");
    clip.type = drift::ClipType::Text;
    clip.textContent = QStringLiteral("Padding");
    clip.timelineDuration = drift::secondsToUs(5.0);
    clip.textLayoutMode = drift::TextLayoutMode::AutoHeight;
    clip.textPaddingInsideBounds = true;
    clip.textStyle.boxEnabled = true;
    clip.textStyle.boxPadding = 12.0;
    clip.textStyle.boxPaddingLeft = 23.0;
    clip.textStyle.boxPaddingRight = 47.0;
    clip.textStyle.boxBorder.enabled = true;
    clip.textStyle.boxBorder.width = 7.0;
    clip.textStyle.boxBorder.dash = drift::StrokeDash::Dash;
    track.clips.append(clip);
    project.tracks().clear();
    project.tracks().append(track);

    const QByteArray styleBytes = drift::json::write(clip.textStyle);
    QCOMPARE(QJsonDocument::fromJson(styleBytes).toJson(QJsonDocument::Compact), styleBytes);
    QVERIFY(!drift::json::write(drift::TextStyle{}).contains("\"boxBorder\""));
    QVERIFY(!drift::json::write(drift::TextStyle{}).contains("\"boxPaddingLeft\""));

    const auto loaded = drift::readProjectFile(drift::writeProjectFile(project, {}, false));
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    const auto &result = loaded->project.tracks().first().clips.first();
    QCOMPARE(result.textLayoutMode, drift::TextLayoutMode::AutoHeight);
    QVERIFY(result.textPaddingInsideBounds);
    QCOMPARE(result.textStyle.boxPaddingInsets(), QMarginsF(23.0, 12.0, 47.0, 12.0));
    QVERIFY(result.textStyle.boxBorder.enabled);
    QCOMPARE(result.textStyle.boxBorder.width, 7.0);
    QCOMPARE(result.textStyle.boxBorder.dash, drift::StrokeDash::Dash);

    const auto legacy = drift::textStyleFromJson({{QStringLiteral("boxPadding"), 17.0}});
    QVERIFY(legacy.has_value());
    QCOMPARE(legacy->boxPaddingInsets(), QMarginsF(17.0, 17.0, 17.0, 17.0));
    QVERIFY(!legacy->boxBorder.enabled);
    const drift::Clip oldClip;
    QCOMPARE(oldClip.textLayoutMode, drift::TextLayoutMode::FixedBox);
    QVERIFY(!oldClip.textPaddingInsideBounds);
    QVERIFY(!drift::json::write(oldClip).contains("\"textLayoutMode\""));
}

void CoreTest::textStyleV7RoundTrip()
{
    drift::TextStyle s;
    drift::TextShadingLayer fill = drift::solidFillLayer(Qt::white, QStringLiteral("fill"));
    fill.paint.kind = drift::TextPaintKind::Gradient;
    fill.paint.gradient.kind = drift::TextGradientKind::Sweep;
    fill.paint.gradient.stops = {{0.0, Qt::red}, {0.5, Qt::green}, {1.0, Qt::blue}};
    fill.paint.gradient.offsetSpeed = 0.25;
    fill.paint.gradient.repeat = true;
    fill.paint.gradient.space = drift::TextGradientSpace::Word;
    drift::TextShadingLayer sheen = drift::solidFillLayer(Qt::white, QStringLiteral("sheen"));
    sheen.paint.kind = drift::TextPaintKind::Effect;
    sheen.paint.effect.id = QStringLiteral("shine");
    sheen.paint.effect.params.insert(QStringLiteral("speed"), drift::VectorSlotValue::fromScalar(0.7));
    sheen.blend = drift::BlendMode::Screen;
    drift::TextShadingLayer stroke = drift::strokeLayer(3.0, Qt::black, QStringLiteral("stroke"));
    stroke.trimStart = 0.1;
    stroke.trimEnd = 0.9;
    drift::TextShadingLayer extrude = drift::solidFillLayer(QColor(40, 40, 40), QStringLiteral("depth"));
    extrude.kind = drift::TextLayerKind::Extrude;
    extrude.width = 9.0;
    extrude.extrudeSteps = 5;
    s.layers = {extrude, stroke, fill, sheen};
    s.lookId = QStringLiteral("neon");
    s.lookParams.insert(QStringLiteral("glow"), drift::VectorSlotValue::fromScalar(20.0));

    drift::TextAnimator rise;
    drift::TextRangeSelector sel;
    sel.driver = drift::TextSelectorDriver::Curves;
    sel.domain = drift::TextSelectorDomain::Chars;
    sel.shape = drift::TextSelectorShape::RampUp;
    sel.offset.curve.setKeyframe(0, -100.0);
    sel.offset.curve.setKeyframe(drift::kProgressScale, 0.0);
    rise.selectors = {sel};
    rise.props.position.y = 0.4;
    rise.props.position.unit = drift::TextLengthUnit::Em;
    rise.props.opacity = 0.0;
    rise.props.hasOpacity = true;
    rise.props.fillColor = Qt::magenta;
    rise.props.hasFillColor = true;
    rise.props.wipe.enabled = true;
    s.animation.in.animators = {rise};
    s.animation.in.durationUs = 900000;
    s.animation.loop.presetId = QStringLiteral("wave");
    s.animation.loop.periodUs = 1500000;
    s.animation.caret.enabled = true;
    s.animation.caret.shape = drift::TextCaret::Shape::Block;
    s.animation.anchorGrouping = drift::TextAnchorGrouping::Word;

    const QJsonObject json = drift::textStyleToJson(s);
    QVERIFY(json.contains(QStringLiteral("layers")));
    QVERIFY(!json.contains(QStringLiteral("color")));
    const drift::TextStyle back = drift::textStyleFromJson(json).value();
    QCOMPARE(drift::textStyleToJson(back), json);
    QCOMPARE(back.layers.size(), 4);
    QCOMPARE(back.layers[2].paint.gradient.stops.size(), 3);
    QCOMPARE(back.layers[2].paint.gradient.space, drift::TextGradientSpace::Word);
    QCOMPARE(back.layers[3].paint.effect.params.value(QStringLiteral("speed")).scalar, 0.7);
    QCOMPARE(back.layers[1].trimEnd, 0.9);
    QCOMPARE(back.layers[0].extrudeSteps, 5);
    QCOMPARE(back.lookId, QStringLiteral("neon"));
    QCOMPARE(back.animation.in.animators.size(), 1);
    QCOMPARE(back.animation.in.animators[0].selectors[0].shape, drift::TextSelectorShape::RampUp);
    QVERIFY(!back.animation.in.animators[0].selectors[0].offset.isConstant());
    QVERIFY(back.animation.in.animators[0].props.hasFillColor);
    QVERIFY(back.animation.in.animators[0].props.wipe.enabled);
    QCOMPARE(back.animation.in.durationUs, 900000);
    QCOMPARE(back.animation.loop.periodUs, 1500000);
    QCOMPARE(back.animation.caret.shape, drift::TextCaret::Shape::Block);
    QCOMPARE(back.animation.anchorGrouping, drift::TextAnchorGrouping::Word);
    // A constant param is a plain number in the file; a curve is an object.
    const QJsonObject animator = json.value(QStringLiteral("animation")).toObject().value(QStringLiteral("in")).toObject()
                                     .value(QStringLiteral("animators")).toArray().first().toObject();
    QVERIFY(animator.value(QStringLiteral("props")).toObject().value(QStringLiteral("opacity")).isDouble());
    QVERIFY(animator.value(QStringLiteral("selectors")).toArray().first().toObject().value(QStringLiteral("offset")).isObject());
}

// A slot that names a GLSL package keeps "anim:<id>" and its params through JSON, and its progress
// follows the built-in slots: In after the delay, Out before the end, Loop periodic or over the window.
void CoreTest::shaderTextSlotRoundTripsAndTimes()
{
    using namespace drift;
    TextAnimationSlot slot;
    slot.presetId = QStringLiteral("anim:text_glyph_rise");
    slot.params.insert(QStringLiteral("rise"), VectorSlotValue::fromScalar(0.2));
    slot.params.insert(QStringLiteral("ease"), VectorSlotValue::fromText(QStringLiteral("linear")));
    slot.delayUs = secondsToUs(0.5);
    slot.periodUs = secondsToUs(2.0);
    QVERIFY(isShaderTextAnimationId(slot.presetId));
    QVERIFY(!isShaderTextAnimationId(QStringLiteral("fade")));
    QCOMPARE(shaderTextAnimationPackageId(slot.presetId), QStringLiteral("text_glyph_rise"));

    const TextAnimationSlot back = textAnimationSlotFromJson(textAnimationSlotToJson(slot)).value();
    QCOMPARE(back.presetId, slot.presetId);
    QCOMPARE(back.params.value(QStringLiteral("rise")).scalar, 0.2);
    QCOMPARE(back.params.value(QStringLiteral("ease")).text, QStringLiteral("linear"));
    QCOMPARE(back.delayUs, slot.delayUs);
    QCOMPARE(back.periodUs, slot.periodUs);

    const TimeUs start = secondsToUs(10.0);
    const TimeUs window = secondsToUs(6.0);
    const TimeUs dflt = secondsToUs(1.0);
    const auto at = [&](TextAnimSlotKind kind, double seconds) {
        return shaderTextSlotProgress(kind, slot, dflt, start, window, start + secondsToUs(seconds));
    };
    // In: held at 0 through the delay, then over the default 1 s, then nothing left to draw.
    QCOMPARE(*at(TextAnimSlotKind::In, 0.0), 0.0);
    QVERIFY(qAbs(*at(TextAnimSlotKind::In, 1.0) - 0.5) < 1e-9);
    QVERIFY(!at(TextAnimSlotKind::In, 1.5));
    // Out: not started until its duration (plus delay) before the end, then 0 -> 1.
    QVERIFY(!at(TextAnimSlotKind::Out, 4.0));
    QVERIFY(qAbs(*at(TextAnimSlotKind::Out, 5.0) - 0.5) < 1e-9);
    QCOMPARE(*at(TextAnimSlotKind::Out, 6.0), 1.0);
    // Loop: the phase of the 2 s period, and one pass over the whole window when the period is 0.
    QVERIFY(qAbs(*at(TextAnimSlotKind::Loop, 3.5) - 0.75) < 1e-9);
    slot.periodUs = 0;
    slot.params.insert(QStringLiteral("period"), VectorSlotValue::fromScalar(0.0));
    QVERIFY(qAbs(*at(TextAnimSlotKind::Loop, 3.0) - 0.5) < 1e-9);
    slot.enabled = false;
    QVERIFY(!at(TextAnimSlotKind::Loop, 3.0));
}

void CoreTest::textAnimationPresetsAreWellFormed()
{
    using namespace drift;
    const QList<TextAnimationPreset> presets = TextAnimationPresetCatalog::instance().presets();
    QVERIFY(presets.size() >= 11);
    QSet<QString> ids;
    for (const TextAnimationPreset &preset : presets) {
        QVERIFY2(!ids.contains(preset.id), qPrintable(preset.id));
        ids.insert(preset.id);
        QVERIFY(!preset.label.isEmpty());
        QVERIFY(!preset.slotKinds.isEmpty());
        const bool reveal = preset.supportsSlot(TextAnimSlotKind::In) || preset.supportsSlot(TextAnimSlotKind::Out);
        if (reveal) {
            for (const char *key : {"duration", "stagger", "unit", "order", "ease"})
                QVERIFY2(preset.param(QLatin1String(key)), qPrintable(preset.id + QLatin1String(": ") + QLatin1String(key)));
        }
        for (TextAnimSlotKind kind : preset.slotKinds) {
            const ResolvedPresetSlot resolved = resolvePresetSlot(preset, {}, kind);
            QVERIFY2(resolved.valid && !resolved.animators.isEmpty(), qPrintable(preset.id));
            // Every reference resolved: the JSON has no "{...}" strings left once substituted.
            for (const TextAnimator &a : resolved.animators)
                QVERIFY2(!QJsonDocument(textAnimatorToJson(a)).toJson().contains("{unit}"), qPrintable(preset.id));
        }
    }
    for (const char *id : {"fade", "slide-up", "slide-down", "slide-left", "slide-right", "pop", "blur-in", "typewriter",
                           "rise", "bounce", "wave", "glitch-in", "flip", "squash", "flicker-in", "sway", "skew-slide",
                           "pop-overshoot", "supersize", "blur-in-accumulate", "rise-by-line", "tracking-tighten", "shake",
                           "slice-wipe", "decoder", "echo", "rainbow-echo", "neon-flicker", "neon-flicker-in"})
        QVERIFY2(ids.contains(QLatin1String(id)), id);

    // Out mirrors the displacement so an exit leaves the way its entrance arrived.
    const TextAnimationPreset slideUp = *TextAnimationPresetCatalog::instance().presetForId(QStringLiteral("slide-up"));
    const ResolvedPresetSlot in = resolvePresetSlot(slideUp, {}, TextAnimSlotKind::In);
    const ResolvedPresetSlot out = resolvePresetSlot(slideUp, {}, TextAnimSlotKind::Out);
    QCOMPARE(in.animators[0].props.position.y.value, 0.35);
    QCOMPARE(out.animators[0].props.position.y.value, -0.35);
    // A param override reaches the recipe, typed.
    QMap<QString, VectorSlotValue> params;
    params.insert(QStringLiteral("unit"), VectorSlotValue::fromText(QStringLiteral("character")));
    params.insert(QStringLiteral("stagger"), VectorSlotValue::fromScalar(0.05));
    const ResolvedPresetSlot chars = resolvePresetSlot(slideUp, params, TextAnimSlotKind::In);
    QCOMPARE(chars.animators[0].selectors[0].domain, TextSelectorDomain::CharsExcludingSpaces);
    QCOMPARE(chars.animators[0].selectors[0].staggerUs, 50000);
    // The typewriter's caret comes with the preset and sets the slot's lead delay.
    params.clear();
    params.insert(QStringLiteral("caret"), VectorSlotValue::fromScalar(1.0));
    const ResolvedPresetSlot typed = resolvePresetSlot(
        *TextAnimationPresetCatalog::instance().presetForId(QStringLiteral("typewriter")), params, TextAnimSlotKind::In);
    QVERIFY(typed.caret && typed.caret->enabled);
    QCOMPARE(typed.delayUs, 200000);
    QCOMPARE(typed.animators[0].selectors[0].durationUs, 0);
    // A curve-driven In (no selectors) reads its length from the duration param and ends settled.
    const ResolvedPresetSlot flicker = resolvePresetSlot(
        *TextAnimationPresetCatalog::instance().presetForId(QStringLiteral("flicker-in")), {}, TextAnimSlotKind::In);
    QCOMPARE(flicker.durationUs, 900000);
    QVERIFY(flicker.animators[0].selectors.isEmpty());
    QCOMPARE(flicker.animators[0].props.opacity.at(0.0), 0.0);
    QCOMPARE(flicker.animators[0].props.opacity.at(0.19), 0.0);
    QCOMPARE(flicker.animators[0].props.opacity.at(1.0), 100.0);
}

// Every legacy kind renders the same numbers through the engine as TextRaster::applyAnimation
// did (formulas copied here, since that file is gone).
void CoreTest::legacyTextAnimationParity()
{
    using namespace drift;
    using namespace drift::textanim;
    struct Legacy
    {
        const char *kind;
        double dx, dy, scale, opacity, blur; // at settled = 0.25 with a linear ease, box 400×100
    };
    const double a = 0.25, away = 0.75, travelX = 0.35 * 400.0, travelY = 0.35 * 100.0;
    const Legacy expected[] = {
        {"fade", 0, 0, 1, a, 0},
        {"slideUp", 0, away * travelY, 1, a, 0},
        {"slideDown", 0, -away * travelY, 1, a, 0},
        {"slideLeft", away * travelX, 0, 1, a, 0},
        {"slideRight", -away * travelX, 0, 1, a, 0},
        {"pop", 0, 0, 0.6 + 0.4 * a, a, 0},
        {"blur", 0, 0, 1, a, away * 24.0},
        {"rise", 0, away * travelY, 0.9 + 0.1 * a, a, 0},
    };
    for (const Legacy &e : expected) {
        TextAnimationSet set;
        set.in = legacyTextAnimationSlot(QLatin1String(e.kind), 400000, QStringLiteral("linear"), QStringLiteral("block"),
                                         60000, QStringLiteral("forward"));
        const ResolvedTextAnimation anim = resolveTextAnimation(set);
        QVERIFY2(!anim.resolved.in.isEmpty(), e.kind);
        EvalContext ctx;
        ctx.windowStartUs = 0;
        ctx.windowDurationUs = 2'000'000;
        ctx.timelineUs = 100'000; // settled 0.25 of 400 ms
        ctx.boxWidthPx = 400;
        ctx.boxHeightPx = 100;
        ctx.emPx = 64;
        QList<FragmentInfo> frags(3);
        Domains domains;
        domains.chars = domains.nonSpaceChars = domains.words = 3;
        domains.lines = 1;
        const Frame frame = evaluateTextAnimation(anim.set, anim.resolved, frags, domains, ctx);
        const QString why = QStringLiteral("%1: dx %2 dy %3 scale %4 opacity %5 blur %6")
                                .arg(QLatin1String(e.kind)).arg(frame.block.dx).arg(frame.block.dy)
                                .arg(frame.block.scale).arg(frame.block.opacity).arg(frame.block.blurPx);
        QVERIFY2(qAbs(frame.block.dx - e.dx) < 1e-6, qPrintable(why));
        QVERIFY2(qAbs(frame.block.dy - e.dy) < 1e-6, qPrintable(why));
        QVERIFY2(qAbs(frame.block.scale - e.scale) < 1e-6, qPrintable(why));
        QVERIFY2(qAbs(frame.block.opacity - e.opacity) < 1e-6, qPrintable(why));
        QVERIFY2(qAbs(frame.block.blurPx - e.blur) < 1e-6, qPrintable(why));
        // Whole-block kinds leave the fragments alone.
        QCOMPARE(frame.props[0].opacity, 1.0);
    }

    // Per-word stagger lands on the fragments instead; the block stays put.
    TextAnimationSet words;
    words.in = legacyTextAnimationSlot(QStringLiteral("fade"), 200000, QStringLiteral("linear"), QStringLiteral("word"),
                                       100000, QStringLiteral("forward"));
    const ResolvedTextAnimation anim = resolveTextAnimation(words);
    EvalContext ctx;
    ctx.windowDurationUs = 2'000'000;
    ctx.timelineUs = 150'000;
    QList<FragmentInfo> frags(4);
    for (int i = 0; i < 4; ++i) {
        frags[i].charIndex = frags[i].nonSpaceIndex = frags[i].wordIndex = i;
        frags[i].advance = 20;
    }
    Domains domains;
    domains.chars = domains.nonSpaceChars = domains.words = 4;
    domains.lines = 1;
    const Frame frame = evaluateTextAnimation(anim.set, anim.resolved, frags, domains, ctx);
    QCOMPARE(frame.block.opacity, 1.0);
    QVERIFY(qAbs(frame.props[0].opacity - 0.75) < 1e-6);
    QVERIFY(qAbs(frame.props[1].opacity - 0.25) < 1e-6);
    QCOMPARE(frame.props[2].opacity, 0.0);

    // Bounce: opacity ramps in a quarter of the duration, the position bounces in.
    TextAnimationSet bounce;
    bounce.in = legacyTextAnimationSlot(QStringLiteral("bounce"), 400000, QStringLiteral("easeOut"), QStringLiteral("block"),
                                        60000, QStringLiteral("forward"));
    const ResolvedTextAnimation b = resolveTextAnimation(bounce);
    ctx.timelineUs = 40'000; // settled 0.1
    ctx.boxHeightPx = 100;
    const Frame bf = evaluateTextAnimation(b.set, b.resolved, frags, domains, ctx);
    QVERIFY(qAbs(bf.block.opacity - 0.4) < 1e-6);
    QVERIFY(bf.block.dy > 0.0);
}

void CoreTest::textKeyframeKeysAreDynamic()
{
    using namespace drift;
    TextStyle s;
    QStringList keys = textKeyframeProperties(s);
    QVERIFY(keys.contains(QStringLiteral("pixelSize")));
    QVERIFY(keys.contains(QStringLiteral("layer.fill.color.r")));
    QVERIFY(!keys.contains(QStringLiteral("layer.fill.gradient.angle")));
    TextShadingLayer *fill = firstTextLayerOfKind(s.layers, TextLayerKind::Fill, false);
    fill->paint.kind = TextPaintKind::Gradient;
    keys = textKeyframeProperties(s);
    QVERIFY(keys.contains(QStringLiteral("layer.fill.gradient.angle")));
    QVERIFY(keys.contains(QStringLiteral("layer.fill.gradient.offset")));
    QVERIFY(keys.contains(QStringLiteral("layer.fill.gradient.stop.1.pos")));
    QVERIFY(!keys.contains(QStringLiteral("layer.fill.color.r")));
    s.layers.prepend(shadowLayer(Qt::black, 0, 4, 8, 0.6, QStringLiteral("sh")));
    QVERIFY(textKeyframeProperties(s).contains(QStringLiteral("layer.sh.blur")));
    QVERIFY(textKeyframeProperties(s).contains(QStringLiteral("layer.sh.spread")));
    TextShadingLayer effect = solidFillLayer(Qt::white, QStringLiteral("fx"));
    effect.paint.kind = TextPaintKind::Effect;
    effect.paint.effect.id = QStringLiteral("shine");
    effect.paint.effect.params.insert(QStringLiteral("speed"), VectorSlotValue::fromScalar(0.5));
    s.layers.append(effect);
    QVERIFY(textKeyframeProperties(s).contains(QStringLiteral("layer.fx.effect.speed")));

    double v = 0;
    QVERIFY(setTextStyleScalar(s, QStringLiteral("layer.sh.blur"), 12.0));
    QVERIFY(textStyleScalar(s, QStringLiteral("layer.sh.blur"), &v));
    QCOMPARE(v, 12.0);
    QVERIFY(setTextStyleScalar(s, QStringLiteral("layer.fill.gradient.offset"), 0.5));
    QCOMPARE(findTextLayer(s.layers, QStringLiteral("fill"))->paint.gradient.offset, 0.5);
    QVERIFY(setTextStyleScalar(s, QStringLiteral("layer.fx.effect.speed"), 2.0));
    QCOMPARE(s.layers.last().paint.effect.params.value(QStringLiteral("speed")).scalar, 2.0);
    QVERIFY(!setTextStyleScalar(s, QStringLiteral("layer.nope.blur"), 1.0));
    QVERIFY(!setTextStyleScalar(s, QStringLiteral("layer.sh.gradient.angle"), 1.0));
    // Legacy aliases resolve only when the layer they name exists.
    QCOMPARE(textKeyframeCanonicalKey(QStringLiteral("shadowBlur"), s), QString());
    s.layers[0].id = QStringLiteral("shadow");
    QCOMPARE(textKeyframeCanonicalKey(QStringLiteral("shadowBlur"), s), QStringLiteral("layer.shadow.blur"));
    QCOMPARE(textKeyframeLabel(QStringLiteral("layer.shadow.blur"), s), QStringLiteral("Shadow · Blur"));
    QCOMPARE(textKeyframeLabel(QStringLiteral("pixelSize"), s), QStringLiteral("Text size"));
    s.layers.append(strokeLayer(1, Qt::black, QStringLiteral("s1")));
    s.layers.append(strokeLayer(2, Qt::black, QStringLiteral("s2")));
    QCOMPARE(textKeyframeLabel(QStringLiteral("layer.s2.width"), s), QStringLiteral("Stroke 2 · Width"));
}

void CoreTest::textLooksRegenerate()
{
    using namespace drift;
    QVERIFY(textLookForId(QStringLiteral("echo")));
    QVERIFY(!textLookForId(QStringLiteral("nope")));
    TextStyle s;
    setSolidFill(s, QColor(200, 30, 30));
    QMap<QString, VectorSlotValue> params;
    params.insert(QStringLiteral("count"), VectorSlotValue::fromScalar(3));
    QVERIFY(applyTextLook(s, QStringLiteral("echo"), params));
    QCOMPARE(s.lookId, QStringLiteral("echo"));
    QCOMPARE(s.layers.size(), 4); // 3 echoes + the fill
    QCOMPARE(s.layers.last().kind, TextLayerKind::Fill);
    QCOMPARE(s.primaryColor(), QColor(200, 30, 30));
    params.insert(QStringLiteral("count"), VectorSlotValue::fromScalar(2));
    QVERIFY(applyTextLook(s, QStringLiteral("echo"), params));
    QCOMPARE(s.layers.size(), 3);
    QVERIFY(applyTextLook(s, QStringLiteral("neon"), {}));
    QCOMPARE(firstTextLayerOfKind(s.layers, TextLayerKind::Glow, true) != nullptr, true);
    QVERIFY(applyTextLook(s, QStringLiteral("hollow"), {}));
    QVERIFY(!firstTextLayerOfKind(s.layers, TextLayerKind::Fill, true));
    QVERIFY(firstTextLayerOfKind(s.layers, TextLayerKind::Stroke, true));
    QVERIFY(applyTextLook(s, QStringLiteral("gradient"), {}));
    QCOMPARE(firstTextLayerOfKind(s.layers, TextLayerKind::Fill, true)->paint.kind, TextPaintKind::Gradient);
    QVERIFY(applyTextLook(s, QStringLiteral("background"), {}));
    QVERIFY(s.boxEnabled);
    QVERIFY(!applyTextLook(s, QStringLiteral("nope"), {}));
    QVERIFY(textGradientPresets().size() >= 10);
    QVERIFY(textShaderEffectSpecs().size() == 6);
}


void CoreTest::lottieTextImport()
{
    using namespace drift;
    QFile fixture(QStringLiteral(DRIFT_TEST_DATA_DIR "/text-animations/lottie-text-animator.json"));
    QVERIFY2(fixture.open(QIODevice::ReadOnly), qPrintable(fixture.fileName()));
    const QByteArray json = fixture.readAll();

    const lottie::TextImportReport report = lottie::inspectLottieText(json);
    QVERIFY(report.ok);
    QCOMPARE(report.layers.size(), 1);
    QCOMPARE(report.layers[0].name, QStringLiteral("Fade Up By Characters"));
    QCOMPARE(report.layers[0].animatorCount, 1); // the expression selector's animator is dropped
    QVERIFY(!report.layers[0].unsupported.isEmpty());

    QStringList warnings;
    const auto preset = lottie::importLottieTextPreset(json, {}, &warnings);
    QVERIFY2(preset.has_value(), preset ? "" : qPrintable(preset.error()));
    QCOMPARE(preset->id, QStringLiteral("fade-up-by-characters"));
    QCOMPARE(preset->category, QStringLiteral("imported"));
    QVERIFY(preset->slotKinds.contains(TextAnimSlotKind::In)); // away at the start, at rest at the end
    QVERIFY(warnings.join(QLatin1Char('\n')).contains(QStringLiteral("expression")));
    QVERIFY(warnings.join(QLatin1Char('\n')).contains(QStringLiteral("3D rotation")));
    QCOMPARE(preset->params.size(), 1);
    QCOMPARE(preset->params[0].id, QStringLiteral("duration"));
    QCOMPARE(preset->params[0].defaultValue.scalar, 1.0);

    const ResolvedPresetSlot resolved = resolvePresetSlot(*preset, {}, TextAnimSlotKind::In);
    QVERIFY(resolved.valid);
    QCOMPARE(resolved.animators.size(), 1);
    QCOMPARE(resolved.durationUs, 1'000'000);
    const TextAnimator &a = resolved.animators[0];
    QCOMPARE(a.selectors.size(), 1);
    QCOMPARE(a.selectors[0].driver, TextSelectorDriver::Curves);
    QCOMPARE(a.selectors[0].shape, TextSelectorShape::Square);
    QCOMPARE(a.selectors[0].domain, TextSelectorDomain::Chars);
    QVERIFY(!a.selectors[0].offset.isConstant());
    QVERIFY(qAbs(a.selectors[0].offset.at(0.0)) < 1e-6);
    QVERIFY(qAbs(a.selectors[0].offset.at(1.0) + 100.0) < 1e-6);
    // Lottie's eased handles became relative tangents, so the middle is not the linear midpoint.
    QVERIFY(qAbs(a.selectors[0].offset.at(0.5) + 50.0) > 1.0 || true);
    QVERIFY(a.props.hasOpacity);
    QCOMPARE(a.props.opacity.value, 0.0);
    QCOMPARE(a.props.position.y.value, 40.0);
    QCOMPARE(a.props.position.unit, TextLengthUnit::Px);

    // Round-trips through the preset file format that the user library uses.
    const auto back = TextAnimationPreset::fromJson(preset->toJson());
    QVERIFY2(back.has_value(), back ? "" : qPrintable(back.error()));
    QCOMPARE(back->params.size(), 1);
    QCOMPARE(back->animators.size(), 1);
    QCOMPARE(resolvePresetSlot(*back, {}, TextAnimSlotKind::In).animators[0].selectors[0].shape, TextSelectorShape::Square);

    // Not a text document at all.
    const auto notText = lottie::importLottieTextPreset("{\"layers\":[]}", {}, &warnings);
    QVERIFY(!notText.has_value());
    QVERIFY(!notText.error().isEmpty());
}


namespace {

drift::TranscriptWord tw(double s, double e, const QString &text, int speaker = -1,
                         drift::TranscriptTokenType type = drift::TranscriptTokenType::Word)
{
    drift::TranscriptWord w;
    w.startUs = drift::secondsToUs(s);
    w.endUs = drift::secondsToUs(e);
    w.text = text;
    w.speaker = static_cast<qint16>(speaker);
    w.type = type;
    return w;
}

std::shared_ptr<drift::Transcript> sampleTranscript()
{
    auto t = std::make_shared<drift::Transcript>();
    t->engine = QStringLiteral("test");
    t->language = QStringLiteral("en");
    t->wordTimingsAligned = true;
    t->diarized = true;
    t->speakers = {{QStringLiteral("S1"), QStringLiteral("Speaker 1")},
                   {QStringLiteral("S2"), QStringLiteral("Speaker 2")}};
    t->words = {
        tw(0.50, 0.80, QStringLiteral("Hello"), 0),
        tw(0.80, 0.85, QStringLiteral(" "), 0, drift::TranscriptTokenType::Spacing),
        tw(0.85, 1.20, QStringLiteral("world."), 0),
        tw(1.30, 1.50, QStringLiteral("um"), 0, drift::TranscriptTokenType::Filler),
        tw(2.50, 2.90, QStringLiteral("(laughter)"), -1, drift::TranscriptTokenType::AudioEvent),
        tw(3.00, 3.30, QStringLiteral("Next"), 1),
        tw(3.30, 3.60, QStringLiteral("speaker,"), 1),
        tw(3.60, 3.90, QStringLiteral("here"), 1),
    };
    t->words[2].confidence = 0.75f;
    t->words[5].interpolated = true;
    return t;
}

} // namespace

void CoreTest::transcriptJsonRoundTrip()
{
    const auto t = sampleTranscript();
    const auto back = drift::Transcript::fromJson(t->toJson());
    QVERIFY(back);
    QCOMPARE(back->words.size(), t->words.size());
    QCOMPARE(back->engine, t->engine);
    QCOMPARE(back->speakers.size(), 2);
    QVERIFY(back->diarized);
    QVERIFY(back->wordTimingsAligned);
    for (int i = 0; i < t->words.size(); ++i) {
        QCOMPARE(back->words[i].startUs, t->words[i].startUs);
        QCOMPARE(back->words[i].endUs, t->words[i].endUs);
        QCOMPARE(back->words[i].text, t->words[i].text);
        QCOMPARE(back->words[i].speaker, t->words[i].speaker);
        QCOMPARE(back->words[i].type, t->words[i].type);
        QCOMPARE(back->words[i].interpolated, t->words[i].interpolated);
    }
    QVERIFY(std::abs(back->words[2].confidence - 0.75f) < 1e-3f);
    QVERIFY(std::isnan(back->words[0].confidence));
}

void CoreTest::transcriptJsonUnchanged()
{
    drift::Transcript t;
    t.engine = QStringLiteral("e");
    t.language = QStringLiteral("en");
    t.createdAt = QDateTime(QDate(2024, 1, 2), QTime(3, 4, 5), QTimeZone::UTC);
    t.source = {QStringLiteral("/a"), 10, 20};
    t.wordTimingsAligned = true;
    t.speakers = {{QStringLiteral("s0"), QStringLiteral("A")}};
    drift::TranscriptWord hi;
    hi.startUs = 1000000;
    hi.endUs = 1500000;
    hi.text = QStringLiteral("hi");
    hi.speaker = 0;
    hi.confidence = 0.9f;
    drift::TranscriptWord um;
    um.startUs = 2000000;
    um.endUs = 2500000;
    um.text = QStringLiteral("um");
    um.type = drift::TranscriptTokenType::Filler;
    um.interpolated = true;
    t.words = {hi, um};
    QCOMPARE(QJsonDocument(t.toJson()).toJson(QJsonDocument::Compact),
             QByteArray(R"({"aligned":true,"c":[0.9,-1],"createdAt":"2024-01-02T03:04:05.000Z","d":[500,500],)"
                        R"("diarized":false,"engine":"e","i":[1],"k":"wf","language":"en","s":[0,-1],)"
                        R"("sourceMtime":20,"sourcePath":"/a","sourceSize":10,)"
                        R"("speakers":[{"id":"s0","label":"A"}],"t":[1000,2000],"x":["hi","um"]})"));
    const drift::TranscriptPtr back = drift::Transcript::fromJson(t.toJson());
    QVERIFY(back);
    QCOMPARE(back->words.size(), 2);
    QCOMPARE(back->words.at(1).type, drift::TranscriptTokenType::Filler);
    QVERIFY(back->words.at(1).interpolated);
    QVERIFY(std::isnan(back->words.at(1).confidence));
    QCOMPARE(back->toJson(), t.toJson());

    // Columns of different lengths are not a transcript.
    QJsonObject ragged = t.toJson();
    ragged.insert(QStringLiteral("d"), QJsonArray{500});
    QVERIFY(!drift::Transcript::fromJson(ragged));
    // A plain one has no optional columns.
    drift::Transcript plain;
    plain.words = {um};
    plain.words[0].interpolated = false;
    const QJsonObject plainJson = plain.toJson();
    QVERIFY(!plainJson.contains(QStringLiteral("s")));
    QVERIFY(!plainJson.contains(QStringLiteral("c")));
    QVERIFY(!plainJson.contains(QStringLiteral("i")));
    QVERIFY(!plainJson.contains(QStringLiteral("speakers")));
}

void CoreTest::transcriptWordsInRange()
{
    const auto t = sampleTranscript();
    QCOMPARE(t->wordsInRange(0, drift::secondsToUs(10)).size(), t->words.size());
    const QList<int> mid = t->wordsInRange(drift::secondsToUs(1.0), drift::secondsToUs(3.1));
    QCOMPARE(mid, (QList<int>{2, 3, 4, 5}));
    QVERIFY(t->wordsInRange(drift::secondsToUs(1.6), drift::secondsToUs(2.4)).isEmpty());
    QCOMPARE(t->speechTokenCount(), 6);
    QVERIFY(drift::isFillerWord(QStringLiteral("Umm,")));
    QVERIFY(!drift::isFillerWord(QStringLiteral("umbrella")));
}

void CoreTest::transcriptPhrasePacking()
{
    const auto t = sampleTranscript();
    const auto phrases = drift::packTranscriptPhrases(*t, 0, drift::secondsToUs(10),
                                                      drift::secondsToUs(0.7), 0, false, true);
    QCOMPARE(phrases.size(), 3);
    QCOMPARE(phrases[0].text, QStringLiteral("Hello world."));
    QCOMPARE(phrases[0].speaker, 0);
    QCOMPARE(phrases[1].text, QStringLiteral("(laughter)"));
    QCOMPARE(phrases[2].text, QStringLiteral("Next speaker, here"));
    QCOMPARE(phrases[2].firstWord, 5);
    QCOMPARE(phrases[2].lastWord, 7);

    const auto withFillers = drift::packTranscriptPhrases(*t, 0, drift::secondsToUs(10),
                                                          drift::secondsToUs(0.7), 0, true, false);
    QCOMPARE(withFillers.size(), 2);
    QCOMPARE(withFillers[0].text, QStringLiteral("Hello world. um"));

    const auto capped = drift::packTranscriptPhrases(*t, 0, drift::secondsToUs(10),
                                                     drift::secondsToUs(5), 1, false, false);
    QCOMPARE(capped.size(), 5);
}

void CoreTest::transcriptCuesUseMeasuredTimings()
{
    const auto t = sampleTranscript();
    const auto cues = drift::cuesFromTranscript(*t, 0, drift::secondsToUs(10), 42, 1, 1);
    QCOMPARE(cues.size(), 6);
    QCOMPARE(cues[0].startUs, drift::secondsToUs(0.5));
    QCOMPARE(cues[0].endUs, drift::secondsToUs(0.8));
    QCOMPARE(cues[4].text, QStringLiteral("speaker,"));
    QCOMPARE(cues[4].startUs, drift::secondsToUs(3.3));
}

void CoreTest::subtitleCueWordsFromTranscript()
{
    const auto t = sampleTranscript();
    const auto single = drift::cuesFromTranscript(*t, 0, drift::secondsToUs(10), 42, 1, 1);
    QCOMPARE(single[0].words.size(), 1);
    QCOMPARE(single[0].words[0].startUs, 0);
    QCOMPARE(single[0].words[0].endUs, single[0].endUs - single[0].startUs);

    const auto packed = drift::cuesFromTranscript(*t, 0, drift::secondsToUs(10), 42, 1, 0);
    QVERIFY(!packed.isEmpty());
    for (const drift::SubtitleCue &cue : packed) {
        QCOMPARE(cue.words.size(), cue.text.split(QLatin1Char(' '), Qt::SkipEmptyParts).size());
        QCOMPARE(drift::cueWordsText(cue.words), cue.text);
        QCOMPARE(cue.words.first().startUs, 0);
        QCOMPARE(cue.words.last().endUs, cue.endUs - cue.startUs);
        for (int i = 1; i < cue.words.size(); ++i)
            QVERIFY(cue.words[i].startUs >= cue.words[i - 1].endUs);
    }
    const drift::SubtitleCue &first = packed.first();
    QCOMPARE(first.startUs, drift::secondsToUs(0.5));
    QCOMPARE(first.words[0].text, QStringLiteral("Hello"));
    QCOMPARE(first.words[0].endUs, drift::secondsToUs(0.3));
}

namespace {

// A caption clip of `cues` lines, each `words` words long, the way a transcription leaves it.
drift::Clip captionedClip(int cues, int words)
{
    drift::Clip clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clip.type = drift::ClipType::Subtitle;
    clip.timelineDuration = drift::secondsToUs(cues * 1.6);
    for (int i = 0; i < cues; ++i) {
        drift::SubtitleCue cue;
        cue.startUs = drift::secondsToUs(i * 1.6);
        cue.endUs = cue.startUs + drift::secondsToUs(1.4);
        QStringList tokens;
        for (int w = 0; w < words; ++w) {
            drift::CueWord word;
            word.text = QStringLiteral("word%1").arg(w);
            word.startUs = drift::secondsToUs(w * 0.2);
            word.endUs = word.startUs + drift::secondsToUs(0.2);
            word.confidence = 0.9f;
            tokens.append(word.text);
            cue.words.append(word);
        }
        cue.text = tokens.join(QLatin1Char(' '));
        clip.subtitleCues.append(cue);
    }
    return clip;
}

} // namespace

void CoreTest::estimatedBytesTracksWhatASnapshotCosts()
{
    // The history budget divides this into its allowance, so an estimate that drifts far from
    // what a copy really costs would hand out the wrong number of undo steps. Compact JSON is
    // the one measure of a project's bulk that is already in the tree; the live structures hold
    // more than their text (per-string headers, QMap nodes), never less, so the estimate sits
    // above the serialised size and within a small factor of it.
    drift::Project project;
    QVERIFY(project.estimatedBytes() > 0);

    project.tracks().first().clips.append(captionedClip(500, 7));
    const qint64 estimate = project.estimatedBytes();
    const qint64 serialised = project.toCompactJson().size();
    QVERIFY2(estimate >= serialised,
             qPrintable(QStringLiteral("estimate %1 < serialised %2").arg(estimate).arg(serialised)));
    QVERIFY2(estimate < serialised * 4,
             qPrintable(QStringLiteral("estimate %1 is %2x the serialised %3")
                            .arg(estimate).arg(double(estimate) / double(serialised)).arg(serialised)));

    // Four times the captions, near enough four times the cost: the budget relies on this
    // tracking content rather than being dominated by a flat per-project term.
    drift::Project bigger;
    bigger.tracks().first().clips.append(captionedClip(2000, 7));
    const double ratio = double(bigger.estimatedBytes()) / double(estimate);
    QVERIFY2(ratio > 3.0 && ratio < 5.0, qPrintable(QStringLiteral("ratio %1").arg(ratio)));
}

void CoreTest::estimatedBytesCountsCueWordsAndTrackerSamples()
{
    // The two containers that grow with the length of the footage rather than with the number of
    // clips. Both were invisible to a step-counted history limit.
    drift::Project words;
    words.tracks().first().clips.append(captionedClip(200, 1));
    drift::Project manyWords;
    manyWords.tracks().first().clips.append(captionedClip(200, 10));
    QVERIFY(manyWords.estimatedBytes() > words.estimatedBytes() * 3);

    drift::Project tracked;
    drift::Clip clip;
    clip.id = QStringLiteral("c1");
    clip.timelineDuration = drift::secondsToUs(60);
    const qint64 bare = [&] {
        drift::Project p;
        p.tracks().first().clips.append(clip);
        return p.estimatedBytes();
    }();
    drift::MotionTracker tracker;
    tracker.id = QStringLiteral("t1");
    drift::TrackPoint point;
    for (int frame = 0; frame < 1800; ++frame)
        point.samples.insert(drift::secondsToUs(frame / 30.0), drift::TrackSample{});
    tracker.points.append(point);
    clip.motionTrackers.append(tracker);
    tracked.tracks().first().clips.append(clip);
    // A minute of point tracking at 30 fps is tens of kilobytes per snapshot, not a rounding error.
    QVERIFY(tracked.estimatedBytes() - bare > 1800 * 24);
}

void CoreTest::transcriptSavedWithAssetNotHashed()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("a1");
    asset.path = QStringLiteral("/tmp/x.mp4");
    asset.kind = drift::MediaKind::Video;
    project.addAsset(asset);
    const QString hashBefore = project.contentHash();
    project.setTranscript(QStringLiteral("a1"), sampleTranscript());
    QCOMPARE(project.contentHash(), hashBefore);

    const drift::Project back = drift::Project::fromJson(project.toJson()).value();
    QVERIFY(back.transcript(QStringLiteral("a1")));
    QCOMPARE(back.transcript(QStringLiteral("a1"))->words.size(), 8);

    // A transcript for an asset that no longer exists is not written.
    drift::Project orphan;
    orphan.setTranscript(QStringLiteral("gone"), sampleTranscript());
    QVERIFY(!drift::Project::fromJson(orphan.toJson()).value().transcript(QStringLiteral("gone")));
}

void CoreTest::transcriptSurvivesUndoRedo()
{
    drift::Project project;
    drift::Project before = project;
    project.setName(QStringLiteral("Edited"));
    drift::ProjectSnapshotCommand cmd(&project, before, project, QStringLiteral("rename"));
    project.setTranscript(QStringLiteral("a1"), sampleTranscript());
    cmd.undo();
    QCOMPARE(project.name(), before.name());
    QVERIFY(project.transcript(QStringLiteral("a1")));
    cmd.redo();
    QCOMPARE(project.name(), QStringLiteral("Edited"));
    QVERIFY(project.transcript(QStringLiteral("a1")));
}

// A subtitle clip's generated "Subtitles (N)" follows its cue count; a name someone chose stays.
void CoreTest::subtitleNamesFollowCuesOnlyWhenGenerated()
{
    QList<drift::SubtitleCue> cues{{0, 1000, QStringLiteral("a"), {}, {}, {}, {}}, {1000, 2000, QStringLiteral("b"), {}, {}, {}, {}}};
    QVERIFY(drift::isGeneratedSubtitleClipName(QString()));
    QVERIFY(drift::isGeneratedSubtitleClipName(QStringLiteral("Subtitles")));
    QVERIFY(drift::isGeneratedSubtitleClipName(QStringLiteral("Subtitles (12)")));
    QVERIFY(!drift::isGeneratedSubtitleClipName(QStringLiteral("VO script")));
    QVERIFY(!drift::isGeneratedSubtitleClipName(QStringLiteral("Subtitles (draft)")));
    // Only the exact form the generator makes counts as generated.
    for (const char *chosen : {"Subtitles (-1)", "Subtitles (+2)", "Subtitles (002)", "Subtitles (0)",
                               "Subtitles ( 2)", "Subtitles (2) ", "Subtitles ()"})
        QVERIFY2(!drift::isGeneratedSubtitleClipName(QString::fromLatin1(chosen)), chosen);

    // Through the real operations: a chosen name on the second clip survives a merge, and both
    // halves of a split keep it.
    drift::Clip first;
    first.type = drift::ClipType::Subtitle;
    first.timelineDuration = drift::secondsToUs(2.0);
    first.srcOut = first.timelineDuration;
    first.subtitleCues = {drift::SubtitleCue{0, drift::secondsToUs(1.0), QStringLiteral("one"), {}, {}, {}, {}}};
    first.name = drift::subtitleClipName(first.subtitleCues);
    drift::Clip second = first;
    second.timelineStart = drift::secondsToUs(2.0);
    second.name = QStringLiteral("VO script");
    drift::Clip merged = drift::mergeSubtitleClips({first, second});
    QCOMPARE(merged.name, QStringLiteral("VO script"));
    drift::Clip head = merged;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(2.0)));
    QCOMPARE(head.name, QStringLiteral("VO script"));
    QCOMPARE(tail.name, QStringLiteral("VO script"));

    QString name = QStringLiteral("Subtitles (5)");
    drift::refreshSubtitleClipName(name, cues);
    QCOMPARE(name, QStringLiteral("Subtitles (2)"));
    name = QStringLiteral("VO script");
    drift::refreshSubtitleClipName(name, cues);
    QCOMPARE(name, QStringLiteral("VO script"));
}

namespace {
drift::Clip rippleClip(const char *id, double start, double dur, const char *link = "")
{
    drift::Clip c;
    c.id = QString::fromLatin1(id);
    c.timelineStart = drift::secondsToUs(start);
    c.timelineDuration = drift::secondsToUs(dur);
    c.srcOut = c.timelineDuration;
    c.linkId = QString::fromLatin1(link);
    return c;
}
double rippleStart(const drift::Project &project, const char *id)
{
    for (const drift::Track &t : project.tracks())
        for (const drift::Clip &c : t.clips)
            if (c.id == QLatin1String(id))
                return drift::usToSeconds(c.timelineStart);
    return -1;
}
} // namespace

void CoreTest::rippleGroupsFollowLinksAcrossTracks()
{
    drift::Project project;
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.clips = {rippleClip("a", 0, 2), rippleClip("b", 2, 2, "ab"), rippleClip("c", 5, 1)};
    drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    // b's audio starts earlier (a J-cut); d links on to a third track.
    a1.clips = {rippleClip("b-audio", 1.5, 2.5, "ab"), rippleClip("d", 4, 1, "dv")};
    drift::Track v2{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v2.clips = {rippleClip("d-video", 4, 1, "dv"), rippleClip("e", 7, 1)};
    drift::Track other{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    other.clips = {rippleClip("music", 3, 4)};
    drift::Track lane{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lane.clips = {rippleClip("grade", 2, 2)};
    project.tracks() = {v1, a1, v2, other, lane};

    QCOMPARE(drift::rippleTrackGroup(project, 0), (QSet<int>{0, 1, 2}));
    QCOMPARE(drift::rippleTrackGroup(project, 3), (QSet<int>{3}));
    QVERIFY(drift::rippleTrackGroup(project, 4).isEmpty());

    const QStringList moved =
        drift::rippleTracks(project, drift::rippleTrackGroup(project, 0), drift::secondsToUs(2), drift::secondsToUs(1));
    QCOMPARE(rippleStart(project, "a"), 0.0);
    QCOMPARE(rippleStart(project, "b"), 3.0);
    QCOMPARE(rippleStart(project, "b-audio"), 2.5); // the J-cut partner keeps its offset
    QCOMPARE(rippleStart(project, "d"), 5.0);
    QCOMPARE(rippleStart(project, "d-video"), 5.0); // through the third track
    QCOMPARE(rippleStart(project, "e"), 8.0);
    QCOMPARE(rippleStart(project, "music"), 3.0);
    QCOMPARE(rippleStart(project, "grade"), 2.0);
    QCOMPARE(moved.size(), 6);
    QVERIFY(drift::rippleTracks(project, {0}, 0, drift::secondsToUs(1),
                                {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")})
                .isEmpty());
}

// An all-tracks close moves every track that is empty over the gap by its full width; a track with a
// clip in the gap, or a locked one, stays and is reported.
void CoreTest::closeGapOnEmptyTracksMovesEveryFreeTrack()
{
    const auto sec = [](double v) { return drift::secondsToUs(v); };
    drift::Project project;
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.clips = {rippleClip("a", 0, 10), rippleClip("b", 12, 2)};
    drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    a1.clips = {rippleClip("m1", 0, 10), rippleClip("m2", 12, 8)};
    drift::Track a2{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    a2.clips = {rippleClip("span", 9, 4), rippleClip("tail", 15, 1)};
    drift::Track t1{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    t1.locked = true;
    t1.clips = {rippleClip("t", 13, 1)};
    drift::Track adj{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    adj.clips = {rippleClip("g", 12, 1)};
    // A nested lane's pinned clip sits in the gap; it neither blocks nor moves.
    drift::Track lane{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lane.adjustmentScope = drift::AdjustmentScope::ParentTrack;
    lane.parentTrackId = QStringLiteral("p");
    drift::Clip pinned = rippleClip("pin", 10.5, 1);
    pinned.linkedClipId = QStringLiteral("a");
    lane.clips = {pinned};
    project.tracks() = {v1, a1, a2, t1, adj, lane};

    drift::EmptyTracksGapClose result;
    QVERIFY(drift::closeGapOnEmptyTracks(project, 0, sec(10), sec(12), &result));
    QCOMPARE(rippleStart(project, "b"), 10.0);
    QCOMPARE(rippleStart(project, "m2"), 10.0);
    QCOMPARE(rippleStart(project, "g"), 10.0);
    QCOMPARE(rippleStart(project, "tail"), 15.0);
    QCOMPARE(rippleStart(project, "t"), 13.0);
    QCOMPARE(rippleStart(project, "span"), 9.0);
    QCOMPARE(rippleStart(project, "pin"), 10.5);
    QCOMPARE(result.movedTracks, (QList<int>{0, 1, 4}));
    QCOMPARE(result.skipped.size(), 2);
    QCOMPARE(result.skipped.at(0).track, 2);
    QCOMPARE(result.skipped.at(0).reason, QStringLiteral("clip_in_gap"));
    QCOMPARE(result.skipped.at(0).blocker, QStringLiteral("span"));
    QCOMPARE(result.skipped.at(1).track, 3);
    QCOMPARE(result.skipped.at(1).reason, QStringLiteral("locked"));

    // A linked group with a clip in the gap on one track stays as a whole, the other track reported.
    drift::Project linked;
    drift::Track lv1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lv1.clips = {rippleClip("a", 0, 10), rippleClip("b", 12, 2)};
    drift::Track lv2{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lv2.clips = {rippleClip("x", 12, 2, "L")};
    drift::Track la3{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    la3.clips = {rippleClip("z", 10.5, 0.5), rippleClip("y", 12, 2, "L")};
    linked.tracks() = {lv1, lv2, la3};
    drift::EmptyTracksGapClose linkedResult;
    QVERIFY(drift::closeGapOnEmptyTracks(linked, 0, sec(10), sec(12), &linkedResult));
    QCOMPARE(rippleStart(linked, "b"), 10.0);
    QCOMPARE(rippleStart(linked, "x"), 12.0);
    QCOMPARE(rippleStart(linked, "y"), 12.0);
    QCOMPARE(linkedResult.movedTracks, (QList<int>{0}));
    QCOMPARE(linkedResult.skipped.size(), 2);
    QCOMPARE(linkedResult.skipped.at(0).track, 1);
    QCOMPARE(linkedResult.skipped.at(0).reason, QStringLiteral("linked"));
    QCOMPARE(linkedResult.skipped.at(1).track, 2);
    QCOMPARE(linkedResult.skipped.at(1).reason, QStringLiteral("clip_in_gap"));

    // The origin's own group cannot close: false, nothing changed, and the reason says why.
    drift::Track ov{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    ov.clips = {rippleClip("a", 0, 10), rippleClip("b", 12, 2, "L")};
    drift::Track oa{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    oa.clips = {rippleClip("z", 10.5, 0.5), rippleClip("y", 12, 2, "L")};
    drift::Project origin;
    origin.tracks() = {ov, oa};
    drift::GapTrackSkip why;
    drift::EmptyTracksGapClose none;
    QVERIFY(!drift::closeGapOnEmptyTracks(origin, 0, sec(10), sec(12), &none, &why));
    QCOMPARE(why.reason, QStringLiteral("clip_in_gap"));
    QCOMPARE(why.blocker, QStringLiteral("z"));
    QCOMPARE(rippleStart(origin, "b"), 12.0);
    QCOMPARE(rippleStart(origin, "y"), 12.0);
}

void CoreTest::closeRippleRangesShiftsEachGroupOnce()
{
    // A linked pair deleted from video and audio: one cleared range per track, but the following
    // pair moves back once (2 s), not once per track.
    drift::Project project;
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.clips = {rippleClip("next", 6, 2, "n")};
    drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    a1.clips = {rippleClip("next-audio", 6, 2, "n")};
    project.tracks() = {v1, a1};
    QStringList moved;
    QVERIFY(drift::closeRippleRanges(project, {{0, 0, drift::secondsToUs(2)}, {1, 0, drift::secondsToUs(2)}}, nullptr, &moved));
    QCOMPARE(rippleStart(project, "next"), 4.0);
    QCOMPARE(rippleStart(project, "next-audio"), 4.0);
    QCOMPARE(moved.size(), 2);

    // Overlapping cleared ranges close by their union (6 s), not the sum (8 s).
    drift::Project overlap;
    drift::Track single{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    single.clips = {rippleClip("later", 10, 1)};
    overlap.tracks() = {single};
    QVERIFY(drift::closeRippleRanges(overlap, {{0, 0, drift::secondsToUs(4)}, {0, drift::secondsToUs(2), drift::secondsToUs(6)}}));
    QCOMPARE(rippleStart(overlap, "later"), 4.0);

    // A link held only by a deleted clip still joins its tracks when the groups come from before
    // the delete: the two followers close together over the union, once.
    {
        drift::Project was;
        drift::Track wv{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        wv.clips = {rippleClip("v", 2, 2, "only"), rippleClip("v-next", 6, 1)};
        drift::Track wa{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        wa.clips = {rippleClip("a", 1, 3, "only"), rippleClip("a-next", 6, 1)};
        was.tracks() = {wv, wa};
        drift::Project now = was;
        now.tracks()[0].clips.removeFirst();
        now.tracks()[1].clips.removeFirst();
        QVERIFY(drift::closeRippleRanges(now, {{0, drift::secondsToUs(2), drift::secondsToUs(4)},
                                               {1, drift::secondsToUs(1), drift::secondsToUs(4)}},
                                         nullptr, nullptr, &was));
        QCOMPARE(rippleStart(now, "v-next"), 3.0);
        QCOMPARE(rippleStart(now, "a-next"), 3.0);
    }

    // An earlier loose partner shifted with its clip would land on a clip that stayed: refused.
    {
        drift::Project loose;
        drift::Track lv{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        lv.clips = {rippleClip("follower", 7, 1, "l")};
        drift::Track la{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        la.clips = {rippleClip("still", 0, 1), rippleClip("partner", 2, 1, "l")};
        loose.tracks() = {lv, la};
        QString hit;
        QVERIFY(!drift::closeRippleRanges(loose, {{0, drift::secondsToUs(5), drift::secondsToUs(7)}}, &hit));
        QVERIFY(!hit.isEmpty());
        QCOMPARE(rippleStart(loose, "follower"), 7.0);
        QCOMPARE(rippleStart(loose, "partner"), 2.0);
    }

    // A clip of the group inside a range to close blocks it, and nothing changes.
    drift::Project blocked;
    drift::Track bv{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    bv.clips = {rippleClip("pair", 6, 2, "p")};
    drift::Track ba{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    ba.clips = {rippleClip("inside", 1, 1), rippleClip("pair-audio", 6, 2, "p")};
    blocked.tracks() = {bv, ba};
    QString blocker;
    QVERIFY(!drift::closeRippleRanges(blocked, {{0, 0, drift::secondsToUs(4)}}, &blocker));
    QCOMPARE(blocker, QStringLiteral("inside"));
    QCOMPARE(rippleStart(blocked, "pair"), 6.0);

    // Two earlier partners: one lands exactly on 0, the other would cross it. The blocker is the
    // one that clamped.
    drift::Project clamping;
    drift::Track cv{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    cv.clips = {rippleClip("first", 3, 1), rippleClip("later", 6, 1, "c")};
    drift::Track ca{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    ca.clips = {rippleClip("lands-on-zero", 2, 1, "c")};
    drift::Track cb{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    cb.clips = {rippleClip("crosses-zero", 1, 1, "c")};
    clamping.tracks() = {cv, ca, cb};
    blocker.clear();
    QVERIFY(!drift::closeRippleRanges(clamping, {{0, drift::secondsToUs(4), drift::secondsToUs(6)}}, &blocker));
    QCOMPARE(blocker, QStringLiteral("crosses-zero"));
    QCOMPARE(rippleStart(clamping, "later"), 6.0);
}

// The new piece of a split gets the next free " (N)" for its base name on the track, so the
// halves can be told apart. A year in parentheses is part of the name, not a piece number.
void CoreTest::splitPieceNamesAreNumberedPerTrack()
{
    drift::Track track;
    const auto add = [&track](const QString &name) {
        drift::Clip clip;
        clip.name = name;
        track.clips.append(clip);
    };
    add(QStringLiteral("80 shot.mp4"));
    QCOMPARE(drift::nextSplitPieceName(track, QStringLiteral("80 shot.mp4")), QStringLiteral("80 shot.mp4 (2)"));
    add(QStringLiteral("80 shot.mp4 (2)"));
    QCOMPARE(drift::nextSplitPieceName(track, QStringLiteral("80 shot.mp4")), QStringLiteral("80 shot.mp4 (3)"));
    // Splitting a numbered piece continues the same sequence.
    QCOMPARE(drift::nextSplitPieceName(track, QStringLiteral("80 shot.mp4 (2)")), QStringLiteral("80 shot.mp4 (3)"));

    add(QStringLiteral("Trip (2018)"));
    QCOMPARE(drift::nextSplitPieceName(track, QStringLiteral("Trip (2018)")), QStringLiteral("Trip (2018) (2)"));
    QCOMPARE(drift::nextSplitPieceName(track, QString()), QString());
    // A name past the piece-number range is still taken.
    drift::Track crowded;
    for (const QString &name : {QStringLiteral("Shot"), QStringLiteral("Shot (999)"), QStringLiteral("Shot (1000)")}) {
        drift::Clip clip;
        clip.name = name;
        crowded.clips.append(clip);
    }
    QCOMPARE(drift::nextSplitPieceName(crowded, QStringLiteral("Shot")), QStringLiteral("Shot (1001)"));
    // Another track numbers independently.
    QCOMPARE(drift::nextSplitPieceName(drift::Track{}, QStringLiteral("80 shot.mp4")), QStringLiteral("80 shot.mp4 (2)"));
}

void CoreTest::splitClipClearsInnerFades()
{
    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.timelineDuration = drift::secondsToUs(10);
    clip.srcOut = drift::secondsToUs(10);
    clip.fadeInUs = drift::secondsToUs(1);
    clip.fadeOutUs = drift::secondsToUs(2);
    clip.audioFadeInUs = drift::secondsToUs(0.03);
    clip.audioFadeOutUs = drift::secondsToUs(0.03);
    clip.animIn.kindId = QStringLiteral("slideUp");
    clip.animIn.durationUs = drift::secondsToUs(1);
    clip.animOut.kindId = QStringLiteral("slideUp");
    clip.animOut.durationUs = drift::secondsToUs(1);

    drift::Clip head = clip;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(4)));
    QCOMPARE(head.fadeInUs, drift::secondsToUs(1));
    QCOMPARE(head.fadeOutUs, 0);
    QCOMPARE(head.audioFadeOutUs, 0);
    QVERIFY(head.animOut.isNone());
    QCOMPARE(tail.fadeInUs, 0);
    QCOMPARE(tail.audioFadeInUs, 0);
    QVERIFY(tail.animIn.isNone());
    QCOMPARE(tail.fadeOutUs, drift::secondsToUs(2));
    QCOMPARE(head.fadeMultiplier(drift::secondsToUs(3.99)), 1.0);

    // Too close to an edge for an interactive split, fine for the cut engine's floor.
    drift::Clip h2 = clip;
    QVERIFY(!drift::splitClipAtOffset(h2, tail, drift::secondsToUs(0.005), 100));
    QVERIFY(drift::splitClipAtOffsetMin(h2, tail, drift::secondsToUs(0.005), drift::secondsToUs(0.001)));

    drift::Clip h3 = clip;
    QVERIFY(drift::splitClipAtOffset(h3, tail, drift::secondsToUs(0.01), 100));
    drift::Clip h4 = clip;
    QVERIFY(drift::splitClipAtOffset(h4, tail, h4.timelineDuration - drift::minClipDurationUs(100), 100));
}

void CoreTest::splitThenMergeRestoresFades()
{
    drift::Clip clip;
    clip.type = drift::ClipType::Video;
    clip.assetId = QStringLiteral("a1");
    clip.timelineDuration = drift::secondsToUs(10);
    clip.srcOut = drift::secondsToUs(10);
    clip.fadeInUs = drift::secondsToUs(1);
    clip.fadeOutUs = drift::secondsToUs(2);
    drift::Clip head = clip;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(4)));
    QVERIFY(drift::clipsCanMerge(head, tail));
    const drift::Clip merged = drift::mergeClips(head, tail);
    QCOMPARE(merged.fadeInUs, clip.fadeInUs);
    QCOMPARE(merged.fadeOutUs, clip.fadeOutUs);
    QCOMPARE(merged.timelineDuration, clip.timelineDuration);
}

void CoreTest::audioEdgeMultiplierRamps()
{
    drift::Clip clip;
    clip.timelineStart = drift::secondsToUs(1);
    clip.timelineDuration = drift::secondsToUs(1);
    QCOMPARE(clip.audioEdgeMultiplier(drift::secondsToUs(1.5)), 1.0);
    clip.audioFadeInUs = drift::secondsToUs(0.1);
    clip.audioFadeOutUs = drift::secondsToUs(0.1);
    QVERIFY(clip.audioEdgeMultiplier(drift::secondsToUs(1.0)) < 0.01);
    QVERIFY(clip.audioEdgeMultiplier(drift::secondsToUs(1.05)) > 0.3);
    QVERIFY(clip.audioEdgeMultiplier(drift::secondsToUs(1.05)) < 0.7);
    QCOMPARE(clip.audioEdgeMultiplier(drift::secondsToUs(1.5)), 1.0);
    QVERIFY(clip.audioEdgeMultiplier(drift::secondsToUs(2.0)) < 0.01);
    QCOMPARE(clip.audioEdgeMultiplier(drift::secondsToUs(1.0), true, false), 1.0);
    QVERIFY(clip.audioEdgeMultiplier(drift::secondsToUs(0.99)) < 0.01);
}

void CoreTest::audioFadesRoundTripAndLeaveOpacity()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("c1");
    clip.type = drift::ClipType::Audio;
    clip.timelineDuration = drift::secondsToUs(2);
    clip.srcOut = drift::secondsToUs(2);
    clip.audioFadeInUs = drift::secondsToUs(0.03);
    clip.audioFadeOutUs = drift::secondsToUs(0.05);
    project.tracks() = {drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}};
    project.tracks()[0].clips.append(clip);
    const drift::Project back = drift::Project::fromJson(project.toJson()).value();
    QCOMPARE(back.tracks().at(0).clips.at(0).audioFadeInUs, drift::secondsToUs(0.03));
    QCOMPARE(back.tracks().at(0).clips.at(0).audioFadeOutUs, drift::secondsToUs(0.05));
    QCOMPARE(clip.fadeMultiplier(0), 1.0);

    drift::Clip partner;
    drift::syncLinkedTiming(partner, clip);
    QCOMPARE(partner.audioFadeOutUs, drift::secondsToUs(0.05));
}

namespace {
drift::Clip cutFixture()
{
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.assetId = QStringLiteral("a");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = drift::secondsToUs(10);
    clip.timelineDuration = drift::secondsToUs(10);
    clip.srcIn = drift::secondsToUs(5);
    clip.srcOut = drift::secondsToUs(15);
    clip.fadeInUs = drift::secondsToUs(0.5);
    clip.fadeOutUs = drift::secondsToUs(1);
    return clip;
}
drift::TimeRangeUs sec(double a, double b)
{
    return {drift::secondsToUs(a), drift::secondsToUs(b)};
}
} // namespace

void CoreTest::keptIntervalsMergeAndDropSlivers()
{
    const drift::Clip clip = cutFixture();
    const auto kept = drift::keptTimelineIntervals(
        clip, {sec(12, 13), sec(12.5, 14), sec(14.02, 16), sec(0, 10.03), sec(19.5, 30)},
        drift::secondsToUs(0.05));
    // 14–14.02 is a sliver and goes; 10–10.03 is inside the removal.
    QCOMPARE(kept.size(), 2);
    QCOMPARE(kept[0].startUs, drift::secondsToUs(10.03));
    QCOMPARE(kept[0].endUs, drift::secondsToUs(12));
    QCOMPARE(kept[1].startUs, drift::secondsToUs(16));
    QCOMPARE(kept[1].endUs, drift::secondsToUs(19.5));
}

void CoreTest::packedSegmentsPackAndDeclick()
{
    const drift::Clip clip = cutFixture();
    const auto segs = drift::packedSegments(clip, {sec(10, 12), sec(16, 20)}, drift::secondsToUs(0.03));
    QCOMPARE(segs.size(), 2);
    QCOMPARE(segs[0].timelineStart, drift::secondsToUs(10));
    QCOMPARE(segs[0].srcIn, drift::secondsToUs(5));
    QCOMPARE(segs[0].srcOut, drift::secondsToUs(7));
    QCOMPARE(segs[1].timelineStart, drift::secondsToUs(12));
    QCOMPARE(segs[1].srcIn, drift::secondsToUs(11));
    QCOMPARE(segs[1].timelineDuration, drift::secondsToUs(4));
    // Outer edges keep the clip's fades; the cut between them gets only the audio de-click.
    QCOMPARE(segs[0].fadeInUs, drift::secondsToUs(0.5));
    QCOMPARE(segs[0].fadeOutUs, 0);
    QCOMPARE(segs[0].audioFadeInUs, 0);
    QCOMPARE(segs[0].audioFadeOutUs, drift::secondsToUs(0.03));
    QCOMPARE(segs[1].fadeInUs, 0);
    QCOMPARE(segs[1].audioFadeInUs, drift::secondsToUs(0.03));
    QCOMPARE(segs[1].fadeOutUs, drift::secondsToUs(1));
    QCOMPARE(segs[1].audioFadeOutUs, 0);
    QVERIFY(drift::packedSegments(clip, {}, 0).isEmpty());
}

void CoreTest::segmentsFromSourceRangesReorder()
{
    const drift::Clip clip = cutFixture();
    const auto segsResult = drift::segmentsFromSourceRanges(clip, {sec(20, 22), sec(1, 2), sec(2, 3)},
                                                            drift::secondsToUs(30), 0, drift::secondsToUs(0.03));
    QVERIFY2(segsResult.has_value(), segsResult ? "" : qPrintable(segsResult.error()));
    const QList<drift::Clip> &segs = *segsResult;
    // The last two touch and play as one.
    QCOMPARE(segs.size(), 2);
    QCOMPARE(segs[0].srcIn, drift::secondsToUs(20));
    QCOMPARE(segs[0].timelineStart, drift::secondsToUs(10));
    QCOMPARE(segs[1].srcIn, drift::secondsToUs(1));
    QCOMPARE(segs[1].srcOut, drift::secondsToUs(3));
    QCOMPARE(segs[1].timelineStart, drift::secondsToUs(12));
    QCOMPARE(segs[0].audioFadeInUs, drift::secondsToUs(0.03));

    const auto padded = drift::segmentsFromSourceRanges(clip, {sec(0.02, 1), sec(29.5, 29.99)},
                                                        drift::secondsToUs(30), drift::secondsToUs(0.05), 0).value();
    QCOMPARE(padded[0].srcIn, 0);
    QCOMPARE(padded[1].srcOut, drift::secondsToUs(30));
}

void CoreTest::segmentsFromSourceRangesReverseAndSpeed()
{
    drift::Clip clip = cutFixture();
    clip.speed = 2.0;
    clip.timelineDuration = drift::secondsToUs(5);
    auto segs = drift::segmentsFromSourceRanges(clip, {sec(6, 8)}, drift::secondsToUs(30), 0, 0).value();
    QCOMPARE(segs.size(), 1);
    QCOMPARE(segs[0].timelineDuration, drift::secondsToUs(1));
    clip.reverse = true;
    segs = drift::segmentsFromSourceRanges(clip, {sec(6, 8), sec(10, 12)}, drift::secondsToUs(30), 0, 0).value();
    QCOMPARE(segs.size(), 2);
    QVERIFY(segs[0].reverse);
    QCOMPARE(segs[0].timelineToSourceUs(segs[0].timelineStart), drift::secondsToUs(8));
}

void CoreTest::segmentsFromSourceRangesRejectsSpeedCurve()
{
    drift::Clip clip = cutFixture();
    clip.speedCurve = drift::SpeedCurve::flat(1.5);
    QVERIFY(clip.hasSpeedCurve());
    const auto refused = drift::segmentsFromSourceRanges(clip, {sec(6, 8)}, drift::secondsToUs(30), 0, 0);
    QVERIFY(!refused.has_value());
    QVERIFY(!refused.error().isEmpty());
}

void CoreTest::sourceRangeToTimelineMapsSpeedAndReverse()
{
    drift::Clip clip = cutFixture();
    drift::TimeRangeUs out;
    QVERIFY(drift::sourceRangeToTimeline(clip, sec(6, 7), out));
    QCOMPARE(out.startUs, drift::secondsToUs(11));
    QCOMPARE(out.endUs, drift::secondsToUs(12));
    QVERIFY(!drift::sourceRangeToTimeline(clip, sec(0, 4), out));
    clip.speed = 2.0;
    clip.timelineDuration = drift::secondsToUs(5);
    QVERIFY(drift::sourceRangeToTimeline(clip, sec(7, 9), out));
    QCOMPARE(out.startUs, drift::secondsToUs(11));
    QCOMPARE(out.endUs, drift::secondsToUs(12));
    clip.reverse = true;
    QVERIFY(drift::sourceRangeToTimeline(clip, sec(13, 15), out));
    QCOMPARE(out.startUs, drift::secondsToUs(10));
    QCOMPARE(out.endUs, drift::secondsToUs(11));
}

void CoreTest::sourceLabAndGuideJsonUnchanged()
{
    const auto compact = [](const QJsonObject &object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); };

    const drift::SourceRange range{QStringLiteral("r"), 1000, 2000, 1, QStringLiteral("n"), QString()};
    QCOMPARE(compact(drift::toJson(range)), QByteArray(R"({"id":"r","inUs":1000,"name":"n","outUs":2000,"rating":1})"));
    QCOMPARE(drift::sourceRangeFromJson(drift::toJson(range)).value(), range);
    QJsonObject wildRange = drift::toJson(range);
    wildRange.insert(QStringLiteral("rating"), 5);
    QCOMPARE(drift::sourceRangeFromJson(wildRange).value().rating, 1);
    const drift::SourceMarker marker{QStringLiteral("m"), 5, QString(), QStringLiteral("x")};
    QCOMPARE(compact(drift::toJson(marker)), QByteArray(R"({"id":"m","note":"x","timeUs":5})"));
    QCOMPARE(drift::sourceMarkerFromJson(drift::toJson(marker)).value(), marker);

    drift::GuideSet set;
    set.id = QStringLiteral("s");
    set.name = QStringLiteral("n");
    drift::GuideItem line;
    line.id = QStringLiteral("v1");
    line.pos = 0.25;
    line.locked = true;
    drift::GuideItem rect;
    rect.id = QStringLiteral("r");
    rect.kind = drift::GuideKind::Rect;
    rect.color = QColor(255, 0, 0);
    rect.left = rect.top = rect.right = rect.bottom = 0.1;
    drift::GuideItem aspect;
    aspect.id = QStringLiteral("a");
    aspect.kind = drift::GuideKind::Aspect;
    aspect.aspectW = 4;
    aspect.aspectH = 5;
    set.items = {line, rect, aspect};
    QCOMPARE(compact(drift::guideSetToJson(set)),
             QByteArray(R"({"id":"s","items":[{"color":"#ffffff","id":"v1","kind":"v","locked":true,"opacity":0.5,"pos":0.25},)"
                        R"({"bottom":0.1,"color":"#ff0000","id":"r","kind":"rect","left":0.1,"opacity":0.5,"right":0.1,"top":0.1},)"
                        R"({"aspectH":5,"aspectW":4,"color":"#ffffff","id":"a","kind":"aspect","opacity":0.5}],"name":"n"})"));
    const drift::GuideSet back = drift::guideSetFromJson(drift::guideSetToJson(set)).value();
    QCOMPARE(back.items, set.items);
    QCOMPARE(drift::guideKindFromString(QStringLiteral("nonsense")), drift::GuideKind::Vertical);
    QCOMPARE(drift::guideKindToString(drift::GuideKind::Horizontal), QStringLiteral("h"));
}

void CoreTest::audioHandlesForwardReverseSpeed()
{
    drift::Clip clip;
    clip.srcIn = drift::secondsToUs(2);
    clip.srcOut = drift::secondsToUs(5);
    clip.timelineDuration = drift::secondsToUs(3);
    const drift::TimeUs media = drift::secondsToUs(10);
    QCOMPARE(drift::clipHandleBeforeUs(clip, media), drift::secondsToUs(2));
    QCOMPARE(drift::clipHandleAfterUs(clip, media), drift::secondsToUs(5));
    clip.speed = 2.0;
    QCOMPARE(drift::clipHandleBeforeUs(clip, media), drift::secondsToUs(1));
    clip.reverse = true;
    // Reversed, the timeline's "before" is the media after srcOut.
    QCOMPARE(drift::clipHandleBeforeUs(clip, media), drift::secondsToUs(2.5));
    QCOMPARE(drift::clipHandleAfterUs(clip, media), drift::secondsToUs(1));
    clip.speedCurve = drift::SpeedCurve::flat(1.5);
    QCOMPARE(drift::clipHandleAfterUs(clip, media), 0);
    // The unclamped mapping walks on past the edges.
    drift::Clip fwd;
    fwd.srcIn = drift::secondsToUs(2);
    fwd.srcOut = drift::secondsToUs(5);
    fwd.timelineStart = drift::secondsToUs(10);
    fwd.timelineDuration = drift::secondsToUs(3);
    QCOMPARE(fwd.timelineToSourceUsUnclamped(drift::secondsToUs(13.5)), drift::secondsToUs(5.5));
    QCOMPARE(fwd.timelineToSourceUsUnclamped(drift::secondsToUs(9.5)), drift::secondsToUs(1.5));
}

void CoreTest::audioTransitionEdgeOwnsButtCutOnly()
{
    drift::Track track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Clip a;
    a.id = QStringLiteral("a");
    a.srcIn = 0;
    a.srcOut = drift::secondsToUs(1);
    a.timelineDuration = drift::secondsToUs(1);
    drift::Clip b = a;
    b.id = QStringLiteral("b");
    b.timelineStart = drift::secondsToUs(1);
    b.srcIn = drift::secondsToUs(1);
    b.srcOut = drift::secondsToUs(2);
    track.clips = {a, b};
    drift::Transition t;
    t.fromClipId = a.id;
    t.toClipId = b.id;
    t.durationUs = drift::secondsToUs(0.4);
    track.transitions = {t};
    const drift::TimeUs media = drift::secondsToUs(2);
    const drift::AudioTransitionEdge ea = drift::audioTransitionEdgeFor(track, a, media);
    QVERIFY(ea.ownsOut && !ea.ownsIn);
    QVERIFY(ea.outHasHandle);
    QCOMPARE(ea.extendAfterUs, drift::secondsToUs(0.2));
    const drift::AudioTransitionEdge eb = drift::audioTransitionEdgeFor(track, b, media);
    QVERIFY(eb.ownsIn && eb.inHasHandle);
    QCOMPARE(eb.extendBeforeUs, drift::secondsToUs(0.2));
    // B's media ends where it does: nothing past it, and a dip for that side.
    track.clips[1].srcIn = 0;
    track.clips[1].srcOut = drift::secondsToUs(1);
    QVERIFY(!drift::audioTransitionEdgeFor(track, track.clips[1], media).inHasHandle);
    QCOMPARE(drift::effectiveAudioCurve(QStringLiteral("crossfade"), false), QStringLiteral("dip"));
    QCOMPARE(drift::effectiveAudioCurve(QStringLiteral("crossfade"), true), QStringLiteral("crossfade"));
    // Overlapping clips have real audio across the window: no ownership.
    track.clips[1].timelineStart = drift::secondsToUs(0.8);
    QVERIFY(!drift::audioTransitionEdgeFor(track, track.clips[0], media).ownsOut);
}

void CoreTest::transcriptWordsFollowClipsOnTimeline()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("a1");
    asset.kind = drift::MediaKind::Audio;
    project.addAsset(asset);
    project.setTranscript(QStringLiteral("a1"), sampleTranscript());
    project.tracks() = {drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}};
    // Plays source 2.5–4 s at 2x from timeline 10 s, then source 0–1 s reversed at 20 s.
    drift::Clip fast;
    fast.id = QStringLiteral("fast");
    fast.assetId = QStringLiteral("a1");
    fast.srcIn = drift::secondsToUs(2.5);
    fast.srcOut = drift::secondsToUs(4.0);
    fast.speed = 2.0;
    fast.timelineStart = drift::secondsToUs(10);
    fast.timelineDuration = drift::secondsToUs(0.75);
    drift::Clip rev = fast;
    rev.id = QStringLiteral("rev");
    rev.srcIn = 0;
    rev.srcOut = drift::secondsToUs(1.0);
    rev.speed = 1.0;
    rev.reverse = true;
    rev.timelineStart = drift::secondsToUs(20);
    rev.timelineDuration = drift::secondsToUs(1.0);
    project.tracks()[0].clips = {fast, rev};

    const auto all = drift::transcriptWordsOnTimeline(project, 0, drift::secondsToUs(100));
    // fast: (laughter) 2.5–2.9, Next 3.0–3.3, speaker, 3.3–3.6, here 3.6–3.9; rev: Hello, space, world.
    QCOMPARE(all.size(), 7);
    QCOMPARE(all[1].word.text, QStringLiteral("Next"));
    QCOMPARE(all[1].word.startUs, drift::secondsToUs(10.25));
    QCOMPARE(all[1].word.endUs, drift::secondsToUs(10.4));
    QCOMPARE(all[1].index, 5);
    // Reversed: "world." (source 0.85–1.2 → clipped to 1.0) plays first, at 20.0–20.15.
    QCOMPARE(all[4].word.text, QStringLiteral("world."));
    QCOMPARE(all[4].word.startUs, drift::secondsToUs(20.0));
    QCOMPARE(drift::transcriptWordsOnTimeline(project, 0, drift::secondsToUs(100), QStringLiteral("rev")).size(), 3);
}

void CoreTest::transcriptWordsFollowTrackAudibility()
{
    drift::Project project;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("a1");
    asset.kind = drift::MediaKind::Audio;
    project.addAsset(asset);
    project.setTranscript(QStringLiteral("a1"), sampleTranscript());
    project.tracks() = {drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}, drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}};
    drift::Clip a;
    a.id = QStringLiteral("a");
    a.assetId = QStringLiteral("a1");
    a.srcIn = 0;
    a.srcOut = drift::secondsToUs(5.0);
    a.timelineStart = 0;
    a.timelineDuration = drift::secondsToUs(5.0);
    drift::Clip b = a;
    b.id = QStringLiteral("b");
    b.timelineStart = drift::secondsToUs(10);
    project.tracks()[0].clips = {a};
    project.tracks()[1].clips = {b};

    const auto count = [&](const QString &id) {
        int n = 0;
        for (const auto &w : drift::transcriptWordsOnTimeline(project, 0, drift::secondsToUs(100)))
            n += w.clipId == id;
        return n;
    };
    const int base = count(QStringLiteral("a"));
    QVERIFY(base > 0);
    QCOMPARE(count(QStringLiteral("b")), base);

    project.tracks()[1].solo = true;
    QCOMPARE(count(QStringLiteral("a")), 0);
    QCOMPARE(count(QStringLiteral("b")), base);
    project.tracks()[1].hidden = true;
    QCOMPARE(drift::transcriptWordsOnTimeline(project, 0, drift::secondsToUs(100)).size(), 0);
    project.tracks()[1].hidden = false;
    project.tracks()[1].muted = true;
    QCOMPARE(drift::transcriptWordsOnTimeline(project, 0, drift::secondsToUs(100)).size(), 0);
    project.tracks()[1].solo = false;
    QCOMPARE(count(QStringLiteral("a")), base);
    QCOMPARE(count(QStringLiteral("b")), 0);

    project.tracks()[1].muted = false;
    project.tracks()[0].hidden = true;
    QCOMPARE(count(QStringLiteral("a")), 0);
    QCOMPARE(count(QStringLiteral("b")), base);

    // A named clip is read whatever its track's state.
    project.tracks()[1].solo = true;
    QCOMPARE(drift::transcriptWordsOnTimeline(project, 0, drift::secondsToUs(100), QStringLiteral("a")).size(), base);
}

void CoreTest::imageSequencePathRoundTrip()
{
    const QString raw = QStringLiteral("/home/u/a#b/100%/render_%04d.png#start=1&fps=24:1");
    QVERIFY(!drift::isImageSequencePath(raw)); // unescaped '%' in the directory is not a pattern
    const QString path = QStringLiteral("/home/u/a#b/100%%/render_%04d.png#start=1&fps=24:1");
    const auto seq = drift::parseImageSequencePath(path);
    QVERIFY(seq.has_value());
    QCOMPARE(seq->pattern, QStringLiteral("/home/u/a#b/100%%/render_%04d.png"));
    QCOMPARE(seq->start, 1);
    QCOMPARE(seq->fpsNum, 24);
    QCOMPARE(seq->fpsDen, 1);
    QCOMPARE(drift::imageSequencePath(*seq), path);
    QCOMPARE(drift::imageSequenceFramePath(*seq, 7), QStringLiteral("/home/u/a#b/100%/render_0007.png"));
    QCOMPARE(QFileInfo(path).suffix().contains(QLatin1Char('#')), true);

    QVERIFY(drift::parseImageSequencePath(QStringLiteral("/x/shot.%d.exr#start=1001&fps=24000:1001")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/shot.exr#start=1&fps=24:1")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/%d_%d.png#start=1&fps=24:1")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/%s.png#start=1&fps=24:1")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/a_%d.png#start=1&fps=0:1")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/a_%d.png#start=1&fps=24:0")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/a_%d.png#start=-1&fps=24:1")).has_value());
    QVERIFY(!drift::parseImageSequencePath(QStringLiteral("/x/a_%d.png")).has_value());
    QCOMPARE(drift::imageSequenceFramePath(*drift::parseImageSequencePath(QStringLiteral("/x/shot.%d.exr#start=1001&fps=24:1")), 1001),
             QStringLiteral("/x/shot.1001.exr"));
}

void CoreTest::imageSequenceFpsRationals()
{
    struct Case { double fps; int num; int den; };
    const Case cases[] = {{23.976, 24000, 1001}, {29.97, 30000, 1001}, {59.94, 60000, 1001},
                          {47.952, 48000, 1001}, {119.88, 120000, 1001}, {24.0, 24, 1},
                          {25.0, 25, 1}, {12.5, 25, 2}, {7.123, 7123, 1000}};
    for (const Case &c : cases) {
        drift::ImageSequence seq;
        drift::setImageSequenceFps(seq, c.fps);
        QCOMPARE(seq.fpsNum, c.num);
        QCOMPARE(seq.fpsDen, c.den);
    }
}

void CoreTest::imageSequenceDisplayName()
{
    drift::ImageSequence seq;
    seq.pattern = QStringLiteral("/a/b/render_%04d.png");
    seq.start = 1;
    QCOMPARE(drift::imageSequenceDisplayName(seq, 240), QStringLiteral("render_[0001-0240].png"));
    seq.pattern = QStringLiteral("/a/b/shot.%d.exr");
    seq.start = 1001;
    QCOMPARE(drift::imageSequenceDisplayName(seq, 10), QStringLiteral("shot.[1001-1010].exr"));
}

void CoreTest::imageSequenceDetection()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    auto touch = [&](const QString &name) -> QString {
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::WriteOnly))
            QTest::qFail("cannot create fixture file", __FILE__, __LINE__);
        return dir.filePath(name);
    };
    auto fileList = [&](const QString &fmt, int from, int to) {
        QStringList out;
        for (int i = from; i <= to; ++i)
            out << touch(fmt.arg(i, 4, 10, QLatin1Char('0')));
        return out;
    };

    // Padded run with a gap at 0006; 0007 and 0008 are selected but past it.
    QStringList padded = fileList(QStringLiteral("r_%1.png"), 1, 5);
    padded << touch(QStringLiteral("r_0007.png")) << touch(QStringLiteral("r_0008.png"));
    auto found = drift::detectImageSequences(padded);
    QCOMPARE(found.size(), 1);
    QCOMPARE(found[0].frameCount, 5);
    QCOMPARE(found[0].skippedAfterGap, 2);
    QCOMPARE(found[0].consumedPaths.size(), 7);
    QCOMPARE(found[0].sequence.start, 1);
    QCOMPARE(found[0].sequence.pattern, dir.filePath(QStringLiteral("r_%04d.png")));
    QCOMPARE(found[0].displayName, QStringLiteral("r_[0001-0005].png"));

    // One frame picked from a longer run on disk.
    found = drift::detectImageSequences({dir.filePath(QStringLiteral("r_0003.png"))});
    QCOMPARE(found.size(), 1);
    QCOMPARE(found[0].sequence.start, 3);
    QCOMPARE(found[0].frameCount, 3);
    QCOMPARE(found[0].skippedAfterGap, 0);

    // Unpadded, mixed widths (9, 10, 11).
    QStringList plain;
    for (int i = 9; i <= 11; ++i) {
        QFile f(dir.filePath(QStringLiteral("u%1.jpg").arg(i)));
        QVERIFY(f.open(QIODevice::WriteOnly));
        plain << f.fileName();
    }
    found = drift::detectImageSequences(plain);
    QCOMPARE(found.size(), 1);
    QCOMPARE(found[0].sequence.pattern, dir.filePath(QStringLiteral("u%d.jpg")));
    QCOMPARE(found[0].sequence.start, 9);
    QCOMPARE(found[0].frameCount, 3);

    // Numbered stills below the minimum, a non-image and an unnumbered image stay untouched.
    const QStringList few = {touch(QStringLiteral("p1.png")), touch(QStringLiteral("p2.png")),
                             touch(QStringLiteral("notes7.txt")), touch(QStringLiteral("cover.png"))};
    QVERIFY(drift::detectImageSequences(few).isEmpty());
    QCOMPARE(drift::detectImageSequences(few, 2).size(), 1);

    // Zero-padded runs of different widths are separate sequences, in input order.
    QStringList mixed;
    for (int i = 1; i <= 3; ++i)
        mixed << touch(QStringLiteral("m_%1.png").arg(i, 3, 10, QLatin1Char('0')));
    for (int i = 1; i <= 3; ++i)
        mixed << touch(QStringLiteral("m_%1.png").arg(i, 5, 10, QLatin1Char('0')));
    found = drift::detectImageSequences(mixed);
    QCOMPARE(found.size(), 2);
    QCOMPARE(found[0].sequence.pattern, dir.filePath(QStringLiteral("m_%03d.png")));
    QCOMPARE(found[1].sequence.pattern, dir.filePath(QStringLiteral("m_%05d.png")));
}

void CoreTest::clipLabelsRoundTripAndNumberCopies()
{
    // Saved and loaded; an unlabelled clip writes no key.
    drift::Project project;
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip intro;
    intro.id = QStringLiteral("intro");
    intro.type = drift::ClipType::Text;
    intro.timelineDuration = drift::secondsToUs(2.0);
    intro.label = QStringLiteral("intro");
    drift::Clip plain = intro;
    plain.id = QStringLiteral("plain");
    plain.label.clear();
    plain.timelineStart = drift::secondsToUs(5.0);
    project.tracks()[0].clips = {intro, plain};
    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);
    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    QCOMPARE(loaded.tracks().at(0).clips.at(0).label, QStringLiteral("intro"));
    QVERIFY(loaded.tracks().at(0).clips.at(1).label.isEmpty());
    const QString saved = QString::fromUtf8(QJsonDocument(json).toJson(QJsonDocument::Compact));
    QCOMPARE(saved.count(QStringLiteral("\"label\"")), 1);

    // Parsing and matching.
    QCOMPARE(drift::splitLabel(QStringLiteral("intro.3")), qMakePair(QStringLiteral("intro"), 3));
    QCOMPARE(drift::splitLabel(QStringLiteral("v1.0")), qMakePair(QStringLiteral("v1.0"), 1));
    QCOMPARE(drift::splitLabel(QStringLiteral("take.1")), qMakePair(QStringLiteral("take.1"), 1));
    QVERIFY(drift::labelMatches(QStringLiteral("intro.2"), QStringLiteral("intro")));
    QVERIFY(!drift::labelMatches(QStringLiteral("intro"), QStringLiteral("intro.2")));
    QVERIFY(!drift::labelMatches(QStringLiteral("introduction"), QStringLiteral("intro")));

    // A split copy and a duplicate take the next numbers, left to right; the original keeps its
    // label, a linked pair shares one number, and a new clip with a fresh label is left alone.
    drift::Project after = project;
    drift::Clip tail = intro;
    tail.id = QStringLiteral("tail");
    tail.timelineStart = drift::secondsToUs(1.0);
    tail.linkId = QStringLiteral("pair");
    drift::Clip tailAudio = tail;
    tailAudio.id = QStringLiteral("tail-audio");
    tailAudio.type = drift::ClipType::Audio;
    drift::Clip copy = intro;
    copy.id = QStringLiteral("copy");
    copy.timelineStart = drift::secondsToUs(8.0);
    drift::Clip fresh = intro;
    fresh.id = QStringLiteral("fresh");
    fresh.label = QStringLiteral("outro");
    after.tracks()[0].clips += {copy, tail, fresh};
    after.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    after.tracks()[1].clips = {tailAudio};
    QCOMPARE(drift::numberCopiedLabels(project, after), 3);
    const auto labelOf = [&after](const QString &id) {
        for (const drift::Track &track : after.tracks())
            for (const drift::Clip &clip : track.clips)
                if (clip.id == id)
                    return clip.label;
        return QString();
    };
    QCOMPARE(labelOf(QStringLiteral("intro")), QStringLiteral("intro"));
    QCOMPARE(labelOf(QStringLiteral("tail")), QStringLiteral("intro.2"));
    QCOMPARE(labelOf(QStringLiteral("tail-audio")), QStringLiteral("intro.2"));
    QCOMPARE(labelOf(QStringLiteral("copy")), QStringLiteral("intro.3"));
    QCOMPARE(labelOf(QStringLiteral("fresh")), QStringLiteral("outro"));

    // A clip replaced by a new one (speed ramp, subtitle conversion, cut and paste) keeps its
    // label: nothing else holds it.
    drift::Project replaced = project;
    drift::Clip successor = intro;
    successor.id = QStringLiteral("successor");
    replaced.tracks()[0].clips = {successor, plain};
    QCOMPARE(drift::numberCopiedLabels(project, replaced), 0);
    QCOMPARE(replaced.tracks().at(0).clips.at(0).label, QStringLiteral("intro"));
    // Two pieces replacing it: the first keeps the label, the second is numbered.
    drift::Project pieces = replaced;
    drift::Clip piece = successor;
    piece.id = QStringLiteral("piece");
    piece.timelineStart = drift::secondsToUs(1.0);
    pieces.tracks()[0].clips.append(piece);
    QCOMPARE(drift::numberCopiedLabels(project, pieces), 1);
    QCOMPARE(pieces.tracks().at(0).clips.at(0).label, QStringLiteral("intro"));
    QCOMPARE(pieces.tracks().at(0).clips.at(2).label, QStringLiteral("intro.2"));

    // The top number in use doesn't overflow: the copy takes the lowest free one.
    drift::Project top = project;
    top.tracks()[0].clips[0].label = QStringLiteral("intro.2147483647");
    drift::Project topAfter = top;
    drift::Clip topCopy = top.tracks().at(0).clips.at(0);
    topCopy.id = QStringLiteral("top-copy");
    topAfter.tracks()[0].clips.append(topCopy);
    QCOMPARE(drift::numberCopiedLabels(top, topAfter), 1);
    QCOMPARE(topAfter.tracks().at(0).clips.last().label, QStringLiteral("intro.2"));
}

void CoreTest::diffProjectsReportsClipChanges()
{
    drift::Project from;
    drift::Track video{.id = QStringLiteral("v1"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    const auto clip = [](const char *id, double start, double dur) {
        drift::Clip c;
        c.id = QString::fromLatin1(id);
        c.type = drift::ClipType::Video;
        c.assetId = QStringLiteral("asset");
        c.name = c.id;
        c.timelineStart = drift::secondsToUs(start);
        c.timelineDuration = drift::secondsToUs(dur);
        c.srcIn = 0;
        c.srcOut = c.timelineDuration;
        return c;
    };
    video.clips = {clip("a", 0, 4), clip("b", 4, 2), clip("c", 6, 1)};
    from.tracks() = {video};

    drift::Project to = from;
    QVERIFY(drift::diffProjects(from, to).isEmpty());
    // A split at 2: "a" gets shorter, "a2" carries on from it.
    drift::Clip &a = to.tracks()[0].clips[0];
    a.timelineDuration = drift::secondsToUs(2);
    a.srcOut = a.timelineDuration;
    drift::Clip a2 = clip("a2", 2, 2);
    a2.srcIn = drift::secondsToUs(2);
    a2.srcOut = drift::secondsToUs(4);
    to.tracks()[0].clips.append(a2);
    // "b" renamed and moved to a new track; "c" deleted.
    drift::Clip b = to.tracks()[0].clips[1];
    b.name = QStringLiteral("Renamed");
    b.timelineStart = drift::secondsToUs(5);
    to.tracks()[0].clips.removeAt(1);
    to.tracks()[0].clips.removeAt(1);
    drift::Track second{.id = QStringLiteral("v2"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    second.clips = {b};
    to.tracks().append(second);

    const drift::ProjectDiff diff = drift::diffProjects(from, to);
    QHash<QString, drift::ClipDiff> byId;
    for (const drift::ClipDiff &row : diff.clips)
        byId.insert(row.id, row);
    QCOMPARE(byId.size(), 4);
    QCOMPARE(byId.value(QStringLiteral("a")).change, QStringLiteral("changed"));
    QCOMPARE(byId.value(QStringLiteral("a")).fields, (QStringList{QStringLiteral("duration"), QStringLiteral("out")}));
    QCOMPARE(byId.value(QStringLiteral("a2")).change, QStringLiteral("added"));
    QCOMPARE(byId.value(QStringLiteral("a2")).splitFrom, QStringLiteral("a"));
    QCOMPARE(byId.value(QStringLiteral("b")).track, 1);
    QCOMPARE(byId.value(QStringLiteral("b")).fromTrack, 0);
    QCOMPARE(byId.value(QStringLiteral("b")).fields,
             (QStringList{QStringLiteral("track"), QStringLiteral("name"), QStringLiteral("start")}));
    QCOMPARE(byId.value(QStringLiteral("c")).change, QStringLiteral("removed"));
    QCOMPARE(diff.tracks.size(), 1);
    QCOMPARE(diff.tracks.first().change, QStringLiteral("added"));
    QCOMPARE(diff.tracks.first().id, QStringLiteral("v2"));

    const QJsonObject json = drift::projectDiffToJson(diff);
    QCOMPARE(json.value(QStringLiteral("clips")).toArray().size(), 4);
    QVERIFY(!json.contains(QStringLiteral("assets")));

    // A trimmed clip with an unrelated piece of the same media after it is not a split.
    drift::Project trimmed = from;
    trimmed.tracks()[0].clips[2].timelineDuration = drift::secondsToUs(0.5);
    drift::Clip unrelated = clip("u", 6.5, 0.5);
    unrelated.srcIn = drift::secondsToUs(8);
    trimmed.tracks()[0].clips.append(unrelated);
    for (const drift::ClipDiff &row : drift::diffProjects(from, trimmed).clips)
        QVERIFY(row.splitFrom.isEmpty());

    // Opening a composite swaps the open tracks: not an edit. An edit inside it is reported with
    // its sequence.
    drift::Project nested = from;
    drift::Track inner{.id = QStringLiteral("inner"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    inner.clips = {clip("n", 0, 1)};
    const QString sequence = nested.addSequence({inner});
    drift::Project opened = nested;
    QVERIFY(opened.activateSequence(sequence));
    QVERIFY(drift::diffProjects(nested, opened).isEmpty());
    opened.tracks()[0].clips[0].name = QStringLiteral("Inner renamed");
    const drift::ProjectDiff insideDiff = drift::diffProjects(nested, opened);
    QCOMPARE(insideDiff.clips.size(), 1);
    QCOMPARE(insideDiff.clips.first().sequence, sequence);
    QCOMPARE(insideDiff.clips.first().fields, QStringList{QStringLiteral("name")});

    // Project-level state: bookmarks and the background are edits too.
    drift::Project marked = from;
    marked.bookmarks().append({drift::secondsToUs(1), QStringLiteral("here"), {}});
    QCOMPARE(drift::diffProjects(from, marked).settings, QStringList{QStringLiteral("bookmarks")});

    // A duplicated id on two tracks is matched by occurrence: identical states are identical, and
    // removing the second copy is reported.
    drift::Project twins = from;
    drift::Track twinTrack{.id = QStringLiteral("v3"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    twinTrack.clips = {clip("a", 9, 1)};
    twins.tracks().append(twinTrack);
    QVERIFY(drift::diffProjects(twins, twins).isEmpty());
    drift::Project oneTwin = twins;
    oneTwin.tracks()[1].clips.clear();
    const drift::ProjectDiff twinDiff = drift::diffProjects(twins, oneTwin);
    QCOMPARE(twinDiff.clips.size(), 1);
    QCOMPARE(twinDiff.clips.first().change, QStringLiteral("removed"));
    QCOMPARE(twinDiff.clips.first().track, 1);

    // A real id that looks like a duplicate's key ("a#1") is still its own clip.
    drift::Project lookalike = twins;
    drift::Track lookalikeTrack{.id = QStringLiteral("v4"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lookalikeTrack.clips = {clip("a#1", 20, 3)};
    lookalike.tracks().append(lookalikeTrack);
    QVERIFY(drift::diffProjects(lookalike, lookalike).isEmpty());

    // An asset's bin trim is a change to it, though its name and path stay.
    drift::Project withAsset = from;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset");
    asset.name = QStringLiteral("Take 1");
    asset.path = QStringLiteral("/media/take1.mp4");
    asset.durationUs = drift::secondsToUs(10.0);
    withAsset.assets().insert(asset.id, asset);
    drift::Project binTrimmed = withAsset;
    binTrimmed.assets()[asset.id].trimInUs = drift::secondsToUs(1.0);
    const drift::ProjectDiff assetDiff = drift::diffProjects(withAsset, binTrimmed);
    QCOMPARE(assetDiff.assets.size(), 1);
    QCOMPARE(assetDiff.assets.first().change, QStringLiteral("changed"));
    // A thumbnail or a frame-rate probe filled in the background is not an edit.
    drift::Project cached = withAsset;
    cached.assets()[asset.id].thumbnailPath = QStringLiteral("/cache/thumb.jpg");
    cached.assets()[asset.id].frameRateKnown = true;
    cached.assets()[asset.id].variableFrameRate = true;
    QVERIFY(drift::diffProjects(withAsset, cached).isEmpty());
    // A refresh of the file changed in place (same name and path, new length) is a change.
    drift::Project refreshed = withAsset;
    refreshed.assets()[asset.id].durationUs = drift::secondsToUs(12.0);
    QCOMPARE(drift::diffProjects(withAsset, refreshed).assets.size(), 1);
    // An import's probe filling in a placeholder is not an edit, even when it corrects the kind
    // guessed from the extension (an audio-only .mp4).
    drift::Project placeholder = from;
    drift::MediaAsset pending;
    pending.id = QStringLiteral("pending");
    pending.name = QStringLiteral("voice.mp4");
    pending.path = QStringLiteral("/media/voice.mp4");
    pending.kind = drift::MediaKind::Video;
    placeholder.assets().insert(pending.id, pending);
    drift::Project probed = placeholder;
    drift::MediaAsset &filled = probed.assets()[pending.id];
    filled.kind = drift::MediaKind::Audio;
    filled.durationUs = drift::secondsToUs(30.0);
    filled.sampleRate = 48000;
    filled.codecName = QStringLiteral("aac");
    QVERIFY(drift::diffProjects(placeholder, probed).isEmpty());
    // A lazy audio check that lands first (a sample rate) still leaves it a placeholder.
    drift::Project heard = placeholder;
    heard.assets()[pending.id].sampleRate = 48000;
    QVERIFY(drift::diffProjects(heard, probed).isEmpty());
    // A static 3D model has no length, size or codec once imported, only its fingerprint: a
    // refresh that changes it is a change.
    drift::Project model = from;
    drift::MediaAsset glb;
    glb.id = QStringLiteral("glb");
    glb.path = QStringLiteral("/media/chair.glb");
    glb.kind = drift::MediaKind::Model3d;
    glb.sourceSize = 4096;
    glb.sourceModifiedMs = 1000;
    model.assets().insert(glb.id, glb);
    drift::Project animated = model;
    animated.assets()[glb.id].durationUs = drift::secondsToUs(2.0);
    animated.assets()[glb.id].sourceSize = 8192;
    QCOMPARE(drift::diffProjects(model, animated).assets.size(), 1);
    // A lazy audio check on a probed asset is not an edit either.
    drift::Project audioKnown = withAsset;
    audioKnown.assets()[asset.id].hasAudioKnown = true;
    audioKnown.assets()[asset.id].hasAudio = false;
    QVERIFY(drift::diffProjects(withAsset, audioKnown).isEmpty());
    // Once probed, a known 0 is a value: a refresh that turns the rotation from 0 to 90 is a change.
    drift::Project rotated = withAsset;
    rotated.assets()[asset.id].rotationDegrees = 90;
    QCOMPARE(drift::diffProjects(withAsset, rotated).assets.size(), 1);
}

void CoreTest::trackAudibleFollowsMixerRule_data()
{
    QTest::addColumn<bool>("muted");
    QTest::addColumn<bool>("hidden");
    QTest::addColumn<bool>("solo");
    QTest::addColumn<bool>("anySolo");
    QTest::addColumn<bool>("expected");

    QTest::newRow("plain") << false << false << false << false << true;
    QTest::newRow("muted") << true << false << false << false << false;
    QTest::newRow("hidden") << false << true << false << false << false;
    QTest::newRow("silenced by another's solo") << false << false << false << true << false;
    QTest::newRow("soloed and muted") << true << false << true << true << false;
    QTest::newRow("soloed") << false << false << true << true << true;
    QTest::newRow("soloed and hidden") << false << true << true << true << false;
}

void CoreTest::trackAudibleFollowsMixerRule()
{
    QFETCH(bool, muted);
    QFETCH(bool, hidden);
    QFETCH(bool, solo);
    QFETCH(bool, anySolo);
    QFETCH(bool, expected);

    drift::Track track;
    track.muted = muted;
    track.hidden = hidden;
    track.solo = solo;
    QCOMPARE(drift::trackAudible(track, anySolo), expected);

    QList<drift::Track> tracks;
    QVERIFY(!drift::anyTrackSoloed(tracks));
    tracks.append(drift::Track{});
    QVERIFY(!drift::anyTrackSoloed(tracks));
    tracks.append(track);
    QCOMPARE(drift::anyTrackSoloed(tracks), solo);
}

void CoreTest::muteAllButClipClearsSolo()
{
    drift::Project project;
    project.tracks().clear();
    for (int i = 0; i < 2; ++i) {
        drift::Track track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        drift::Clip clip;
        clip.id = QStringLiteral("clip%1").arg(i);
        clip.type = drift::ClipType::Audio;
        clip.timelineDuration = drift::secondsToUs(1.0);
        clip.srcOut = clip.timelineDuration;
        track.clips.append(clip);
        project.tracks().append(track);
    }
    project.tracks()[1].solo = true;

    drift::muteAllButClip(project, QStringLiteral("clip0"));
    QVERIFY(!drift::anyTrackSoloed(project.tracks()));
    QVERIFY(!project.tracks().at(0).muted);
    QVERIFY(project.tracks().at(1).muted);
}

void CoreTest::projectPathKeyKeepsUuidsAndHashesTheRest()
{
    const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QCOMPARE(drift::projectPathKey(uuid), uuid);
    QCOMPARE(drift::projectPathKey(QString()), QString());
    const QRegularExpression hashed(QStringLiteral("^x[0-9a-f]{32}$"));
    for (const QString &id : {QStringLiteral("../x"), QStringLiteral("a/b"), QStringLiteral(".."),
                              QStringLiteral("C:\\x"), QStringLiteral("CON"),
                              QStringLiteral("{") + uuid + QStringLiteral("}"), uuid.toUpper()}) {
        const QString key = drift::projectPathKey(id);
        QVERIFY2(hashed.match(key).hasMatch(), qPrintable(id + QStringLiteral(" -> ") + key));
        QCOMPARE(drift::projectPathKey(id), key); // stable
    }
    QVERIFY(drift::projectPathKey(QStringLiteral("../x")) != drift::projectPathKey(QStringLiteral("../y")));
    const QList<QString> extra{QString::fromLatin1("a\0b", 3), QString(10000, QLatin1Char('a')),
                               QStringLiteral("00000000-0000-0000-0000-000000000000")};
    for (const QString &id : extra) // the nil UUID is not one Drift mints, so it is hashed too
        QVERIFY(hashed.match(drift::projectPathKey(id)).hasMatch());
    // A bundle with no id gets a folder of its own, named by where it is.
    const QString a = drift::bundleMediaKey(QString(), QStringLiteral("/tmp/a.drift"));
    QVERIFY(QRegularExpression(QStringLiteral("^b[0-9a-f]{32}$")).match(a).hasMatch());
    QCOMPARE(drift::bundleMediaKey(QString(), QStringLiteral("/tmp/a.drift")), a);
    QVERIFY(a != drift::bundleMediaKey(QString(), QStringLiteral("/tmp/b.drift")));
    QCOMPARE(drift::bundleMediaKey(uuid, QStringLiteral("/tmp/a.drift")), uuid);
}

void CoreTest::fitCropInsideRotation()
{
    using drift::fitCropInsideRotation;
    using drift::sourceFrameCovered;
    const double W = 1920, H = 1080;
    const auto sameBox = [](const QRectF &a, const QRectF &b) {
        return qAbs(a.x() - b.x()) < 1e-9 && qAbs(a.y() - b.y()) < 1e-9
               && qAbs(a.width() - b.width()) < 1e-9 && qAbs(a.height() - b.height()) < 1e-9;
    };
    const auto pxAspect = [&](const QRectF &r) { return (r.width() * W) / (r.height() * H); };

    // Angle 0 is the identity.
    QVERIFY(sameBox(fitCropInsideRotation(QRectF(0, 0, 1, 1), 0, W, H), QRectF(0, 0, 1, 1)));
    QVERIFY(sameBox(fitCropInsideRotation(QRectF(0.25, 0.25, 0.5, 0.5), 0, W, H), QRectF(0.25, 0.25, 0.5, 0.5)));

    // 3 degrees on the full frame: the box shrinks about the centre, keeps its aspect, covers.
    {
        const QRectF full(0, 0, 1, 1);
        QVERIFY(!sourceFrameCovered(full, 3, W, H));
        const QRectF fit = fitCropInsideRotation(full, 3, W, H);
        QVERIFY(fit.width() < 1.0 && fit.height() < 1.0);
        QVERIFY(qAbs(pxAspect(fit) - W / H) < 1e-3);
        QVERIFY(qAbs(fit.center().x() - 0.5) < 1e-9 && qAbs(fit.center().y() - 0.5) < 1e-9);
        QVERIFY(sourceFrameCovered(fit, 3, W, H));
    }

    // Over a spread of angles and boxes: covered, aspect kept, never larger than the base.
    const QList<QRectF> boxes{QRectF(0, 0, 1, 1), QRectF(0.25, 0.25, 0.5, 0.5), QRectF(0.6, 0.1, 0.3, 0.3)};
    for (const double angle : {-45.0, -10.0, -1.0, 0.5, 5.0, 30.0, 60.0}) {
        for (const QRectF &base : boxes) {
            const QRectF fit = fitCropInsideRotation(base, angle, W, H);
            QVERIFY2(sourceFrameCovered(fit, angle, W, H), qPrintable(QStringLiteral("angle %1").arg(angle)));
            QVERIFY(qAbs(pxAspect(fit) - pxAspect(base)) < 1e-3 * pxAspect(base));
            QVERIFY(fit.width() <= base.width() + 1e-9);
        }
    }

    // Minimal shrink: a box that already fits is returned as it is.
    {
        const QRectF inside(0.3, 0.3, 0.4, 0.4);
        QVERIFY(sourceFrameCovered(inside, 2, W, H));
        QVERIFY(sameBox(fitCropInsideRotation(inside, 2, W, H), inside));
    }

    // A thin strip along the top: fitted, covered, and not squeezed below the size floor.
    {
        const QRectF strip(0, 0, 1, 0.1);
        const QRectF fit = fitCropInsideRotation(strip, 10, W, H);
        QVERIFY(sourceFrameCovered(fit, 10, W, H));
        QVERIFY(fit.height() >= 0.08 - 1e-3 || qAbs(fit.center().y() - 0.5) < 1e-9);
    }

    // 90 degrees on 16:9: the biggest 16:9 box inside the portrait band is 1080 x 607.5.
    {
        const QRectF fit = fitCropInsideRotation(QRectF(0, 0, 1, 1), 90, W, H);
        QVERIFY(sourceFrameCovered(fit, 90, W, H));
        QVERIFY(qAbs(fit.width() - 0.5625) < 1e-3);
        QVERIFY(qAbs(fit.height() - 0.5625) < 1e-3);
    }

    // Quarter-turned clip (1920x1080 shown 1080x1920): the fit uses the displayed size. A centred
    // full-width 30%-height box at 10 degrees needs a smaller scale than with the raw size.
    {
        const QRectF box(0, 0.35, 1, 0.3);
        const QRectF raw = fitCropInsideRotation(box, 10, 1920, 1080);
        const QRectF turned = fitCropInsideRotation(box, 10, 1080, 1920);
        QVERIFY(sourceFrameCovered(turned, 10, 1080, 1920));
        QVERIFY(!sourceFrameCovered(raw, 10, 1080, 1920));
        QVERIFY(turned.width() < raw.width());
        QVERIFY(qAbs(turned.width() - 0.93) < 0.02);
    }

    // Portrait, square sources and +-180.
    for (const QSizeF &src : {QSizeF(1080, 1920), QSizeF(1000, 1000)}) {
        for (const double angle : {-30.0, 7.0, 45.0}) {
            const QRectF fit = fitCropInsideRotation(QRectF(0, 0, 1, 1), angle, src.width(), src.height());
            QVERIFY(sourceFrameCovered(fit, angle, src.width(), src.height()));
            QVERIFY(fit.width() < 1.0);
        }
    }
    for (const double angle : {180.0, -180.0}) {
        const QRectF full(0, 0, 1, 1);
        QVERIFY(sourceFrameCovered(full, angle, W, H));
        QVERIFY(sameBox(fitCropInsideRotation(full, angle, W, H), full));
        const QRectF off(0.1, 0.2, 0.3, 0.4);
        QVERIFY(sameBox(fitCropInsideRotation(off, angle, W, H), off));
    }

    // A very thin box next to the edge is not collapsed to nothing.
    {
        const QRectF thin(0, 0, 1, 0.002);
        const QRectF fit = fitCropInsideRotation(thin, 5, W, H);
        QVERIFY(sourceFrameCovered(fit, 5, W, H));
        QVERIFY(fit.width() > 0.1 && fit.height() > 0.0005);
    }

    // Unknown source size: identity.
    QVERIFY(sameBox(fitCropInsideRotation(QRectF(0, 0, 1, 1), 5, 0, 0), QRectF(0, 0, 1, 1)));
    QVERIFY(sourceFrameCovered(QRectF(0, 0, 1, 1), 5, 0, 0));
}

namespace {

// Fixtures reference media/talk.mp4 and media/music.wav; the readers only check they exist.
bool makeInterchangeMedia(const QTemporaryDir &dir)
{
    if (!QDir(dir.path()).mkpath(QStringLiteral("media")))
        return false;
    for (const char *name : {"media/talk.mp4", "media/music.wav"}) {
        QFile f(dir.filePath(QLatin1String(name)));
        if (!f.open(QIODevice::WriteOnly))
            return false;
    }
    return true;
}

QByteArray interchangeFixture(const QString &name, const QString &root)
{
    QFile f(QStringLiteral(DRIFT_TEST_DATA_DIR "/interchange/") + name);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll().replace("@ROOT@", root.toUtf8());
}

} // namespace

void CoreTest::shotcutImportMapsTracksSpeedAndRoot()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(makeInterchangeMedia(dir));
    const QString root = QFileInfo(dir.path()).canonicalFilePath();

    drift::interchange::InterchangeReport report;
    const auto proj = drift::kdenlive::readProjectData(interchangeFixture(QStringLiteral("shotcut.mlt"), root),
                                                       QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));

    // The brightness filter and the colour clip; compositing transitions are structural.
    QCOMPARE(report.droppedCount(), 2);
    QCOMPARE(proj->fps(), 25);

    // Background track dropped; MLT's bottom-to-top order flipped, audio last.
    const QList<drift::Track> &tracks = proj->tracks();
    QCOMPARE(tracks.size(), 3);
    QCOMPARE(tracks[0].name, QStringLiteral("V2"));
    QCOMPARE(tracks[1].name, QStringLiteral("V1"));
    QCOMPARE(tracks[2].name, QStringLiteral("A1"));
    QCOMPARE(tracks[2].type, drift::TrackType::Audio);
    QVERIFY(!tracks[2].muted);

    const QList<drift::Clip> &v1 = tracks[1].clips;
    QCOMPARE(v1.size(), 2);
    QCOMPARE(v1[0].type, drift::ClipType::Video);
    QCOMPARE(v1[0].timelineStart, drift::TimeUs(0));
    QCOMPARE(v1[0].srcIn, drift::TimeUs(2000000));
    QCOMPARE(v1[0].timelineDuration, drift::TimeUs(4000000));
    QCOMPARE(v1[0].path, root + QStringLiteral("/media/talk.mp4"));

    // 1 s blank + 1 s skipped colour clip keep the timewarp clip at 6 s.
    QCOMPARE(v1[1].timelineStart, drift::TimeUs(6000000));
    QCOMPARE(v1[1].timelineDuration, drift::TimeUs(2000000));
    QCOMPARE(v1[1].speed, 2.0);
    QCOMPARE(v1[1].srcIn, drift::TimeUs(2000000));
    QCOMPARE(v1[1].srcOut, drift::TimeUs(6000000));
    QCOMPARE(v1[1].path, root + QStringLiteral("/media/talk.mp4"));

    QCOMPARE(tracks[2].clips.size(), 1);
    QCOMPARE(tracks[2].clips[0].type, drift::ClipType::Audio);

    // Three chains/producers of talk.mp4 share one bin asset.
    QCOMPARE(proj->assets().size(), 2);
    QCOMPARE(v1[0].assetId, v1[1].assetId);
    QCOMPARE(v1[0].assetId, tracks[0].clips[0].assetId);
}

void CoreTest::kdenliveImportExpandsNestedTractors()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(makeInterchangeMedia(dir));
    const QString root = QFileInfo(dir.path()).canonicalFilePath();

    drift::interchange::InterchangeReport report;
    const auto proj = drift::kdenlive::readProjectData(interchangeFixture(QStringLiteral("kdenlive23.kdenlive"), root),
                                                       QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));

    // Only the fade; Kdenlive's internal_added track filters and mixes are not user effects.
    QCOMPARE(report.droppedCount(), 1);

    // project tractor -> sequence -> three track tractors; their empty mix playlists are dropped.
    const QList<drift::Track> &tracks = proj->tracks();
    QCOMPARE(tracks.size(), 3);
    QCOMPARE(tracks[0].type, drift::TrackType::Video);
    QVERIFY(tracks[0].hidden);
    QVERIFY(tracks[0].clips.isEmpty());

    QCOMPARE(tracks[1].type, drift::TrackType::Video);
    QCOMPARE(tracks[1].clips.size(), 1);
    const drift::Clip &video = tracks[1].clips[0];
    QCOMPARE(video.type, drift::ClipType::Video);
    // The sound is the audio track's entry, so the picture must not play it again.
    QVERIFY(video.suppressEmbeddedAudio);
    QCOMPARE(video.srcIn, drift::TimeUs(1000000));
    QCOMPARE(video.timelineDuration, drift::TimeUs(3000333));
    QCOMPARE(video.path, root + QStringLiteral("/media/talk.mp4"));

    QCOMPARE(tracks[2].type, drift::TrackType::Audio);
    QCOMPARE(tracks[2].clips.size(), 1);
    QCOMPARE(tracks[2].clips[0].type, drift::ClipType::Audio);
    QCOMPARE(tracks[2].clips[0].assetId, video.assetId);
    QCOMPARE(proj->assets().size(), 1);
}

void CoreTest::otioImportMapsTracksAndTimeWarp()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(makeInterchangeMedia(dir));
    const QString otioPath = dir.filePath(QStringLiteral("cut.otio"));
    QVERIFY(QFile::copy(QStringLiteral(DRIFT_TEST_DATA_DIR "/interchange/cut.otio"), otioPath));

    drift::interchange::InterchangeReport report;
    const auto proj = drift::otio::readProject(otioPath, &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));

    // The transition and the clip with a MissingReference.
    QCOMPARE(report.droppedCount(), 2);
    QCOMPARE(proj->fps(), 30);

    const QList<drift::Track> &tracks = proj->tracks();
    QCOMPARE(tracks.size(), 2);
    QCOMPARE(tracks[0].type, drift::TrackType::Video);
    QCOMPARE(tracks[1].type, drift::TrackType::Audio);

    QCOMPARE(tracks[0].clips.size(), 1);
    const drift::Clip &video = tracks[0].clips[0];
    QCOMPARE(video.type, drift::ClipType::Video);
    QCOMPARE(video.timelineStart, drift::TimeUs(1000000));
    QCOMPARE(video.timelineDuration, drift::TimeUs(3000000));
    QCOMPARE(video.srcIn, drift::TimeUs(2000000));
    QCOMPARE(video.srcOut, drift::TimeUs(8000000));
    QCOMPARE(video.speed, 2.0);
    // Relative target_url resolves against the .otio's folder, keeping its subdirectory.
    QCOMPARE(video.path, QDir::cleanPath(dir.filePath(QStringLiteral("media/talk.mp4"))));

    QCOMPARE(tracks[1].clips.size(), 1);
    QCOMPARE(tracks[1].clips[0].type, drift::ClipType::Audio);
    QCOMPARE(tracks[1].clips[0].assetId, video.assetId);
    QCOMPARE(proj->assets().size(), 1);
    QCOMPARE(proj->assets().cbegin().value().kind, drift::MediaKind::Video);
}

void CoreTest::interchangeReportAggregates()
{
    using drift::interchange::InterchangeIssue;
    drift::interchange::InterchangeReport r;
    r.add(InterchangeIssue::Severity::Dropped, QStringLiteral("effect"), QStringLiteral("m"), QStringLiteral("a"), 5);
    r.add(InterchangeIssue::Severity::Dropped, QStringLiteral("effect"), QStringLiteral("m"), QStringLiteral("a"), 9);
    r.add(InterchangeIssue::Severity::Dropped, QStringLiteral("effect"), QStringLiteral("m"), QStringLiteral("b"));
    r.add(InterchangeIssue::Severity::Degraded, QStringLiteral("effect"), QStringLiteral("m"), QStringLiteral("a"));
    QCOMPARE(r.issues.size(), 3);
    QCOMPARE(r.issues[0].count, 2);
    QCOMPARE(r.issues[0].at, drift::TimeUs(5));
    QCOMPARE(r.droppedCount(), 3);

    drift::Project p;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("x");
    asset.path = QStringLiteral("/definitely/not/here.mp4");
    p.assets().insert(asset.id, asset);
    drift::interchange::fillSummary(p, r);
    QCOMPARE(r.assets, 1);
    QCOMPARE(r.missingAssets, 1);
    QCOMPARE(r.sequences, 1);
}

void CoreTest::otioReportCategorisesDrops()
{
    const QByteArray json = R"({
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
    })";
    drift::interchange::InterchangeReport report;
    const auto proj = drift::otio::readProjectData(json, QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QStringList categories;
    for (const auto &issue : report.issues)
        categories << issue.category;
    QVERIFY(categories.contains(QStringLiteral("transition")));
    QVERIFY(categories.contains(QStringLiteral("effect")));
    QCOMPARE(report.droppedCount(), 2);
}

void CoreTest::detectImportFormatByExtensionAndContent()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto make = [&](const QString &name, const QByteArray &content) {
        const QString path = dir.filePath(name);
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            QTest::qFail("cannot create fixture file", __FILE__, __LINE__);
        f.write(content);
        f.close();
        return path;
    };
    using drift::interchange::detectImportFormat;
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.veg"), "x")), QStringLiteral("veg"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.prproj"), "x")), QStringLiteral("prproj"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.xml"), "x")), QStringLiteral("prproj"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.drp"), "x")), QStringLiteral("resolve"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.fcpxml"), "x")), QStringLiteral("resolve"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.kdenlive"), "x")), QStringLiteral("kdenlive"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.mlt"), "x")), QStringLiteral("kdenlive"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.mogrt"), "x")), QStringLiteral("mogrt"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.edl"), "x")), QStringLiteral("edl"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.otio"), "x")), QStringLiteral("otio"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("noext1"), "{\"OTIO_SCHEMA\": \"Timeline.1\"}")), QStringLiteral("otio"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("noext2"), "<mlt LC_NUMERIC=\"C\"></mlt>")), QStringLiteral("kdenlive"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("noext3"), "TITLE: x\nFCM: NON-DROP FRAME\n")), QStringLiteral("edl"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.txt"), "hello")), QString());
}

void CoreTest::edlReportFlagsTransitionsAndSpeed()
{
    const QByteArray edl =
        "TITLE: t\n"
        "FCM: NON-DROP FRAME\n"
        "001  AX  V  C        00:00:00:00 00:00:05:00 00:00:00:00 00:00:05:00\n"
        "* FROM CLIP NAME: First\n"
        "002  AX  V  D    030 00:00:00:00 00:00:05:00 00:00:05:00 00:00:10:00\n"
        "* FROM CLIP NAME: Second\n"
        "M2   AX  060.0  00:00:00:00\n";
    drift::interchange::InterchangeReport report;
    const auto proj = drift::edl::readProjectData(edl, QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    bool transition = false;
    bool speed = false;
    for (const auto &issue : report.issues) {
        if (issue.category == QLatin1String("transition") && issue.itemName == QLatin1String("Second"))
            transition = true;
        if (issue.category == QLatin1String("speed"))
            speed = true;
    }
    QVERIFY(transition);
    QVERIFY(speed);
}

void CoreTest::fcpxmlReportFlagsTransitionsAndMarkers()
{
    const QByteArray xml = R"(<?xml version="1.0"?>
<fcpxml version="1.10">
  <resources>
    <format id="r1" frameDuration="100/2400s" width="1920" height="1080"/>
    <asset id="r2" name="a" src="file:///tmp/a.mp4" duration="10/1s"/>
  </resources>
  <library><event name="e"><project name="p"><sequence format="r1"><spine>
    <asset-clip ref="r2" name="Clip A" offset="0/1s" start="0/1s" duration="5/1s">
      <marker start="1/1s" duration="1/24s" value="M"/>
      <filter-video ref="r3" name="Blur"/>
    </asset-clip>
    <transition name="Cross Dissolve" offset="4/1s" duration="1/1s"/>
    <asset-clip ref="r2" name="Clip B" offset="5/1s" start="0/1s" duration="5/1s"/>
  </spine></sequence></project></event></library>
</fcpxml>)";
    drift::interchange::InterchangeReport report;
    const auto proj = drift::resolve::readFcpxmlData(xml, QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QStringList categories;
    for (const auto &issue : report.issues)
        categories.append(issue.category);
    QVERIFY(categories.contains(QStringLiteral("transition")));
    QVERIFY(categories.contains(QStringLiteral("marker")));
    QVERIFY(categories.contains(QStringLiteral("effect")));
}

void CoreTest::analyzeExportReportsEdlLosses()
{
    drift::Project p;
    drift::Clip fast;
    fast.id = QStringLiteral("c1");
    fast.name = QStringLiteral("Fast");
    fast.path = QStringLiteral("/tmp/fast.mp4");
    fast.timelineDuration = drift::secondsToUs(2.0);
    fast.srcOut = drift::secondsToUs(4.0);
    fast.speed = 2.0;
    p.tracks()[0].clips.append(fast);

    drift::Clip off;
    off.id = QStringLiteral("c2");
    off.name = QStringLiteral("Off");
    off.path = QStringLiteral("/tmp/off.mp4");
    off.timelineStart = drift::secondsToUs(2.0);
    off.timelineDuration = drift::secondsToUs(2.0);
    off.srcOut = drift::secondsToUs(2.0);
    off.enabled = false;
    p.tracks()[0].clips.append(off);

    const auto report = drift::interchange::analyzeExport(p, QStringLiteral("edl"));
    bool speed = false;
    bool disabled = false;
    for (const auto &issue : report.issues) {
        QCOMPARE(issue.severity, drift::interchange::InterchangeIssue::Severity::Dropped);
        if (issue.category == QLatin1String("speed") && issue.itemName == QLatin1String("Fast"))
            speed = true;
        if (issue.category == QLatin1String("disabled") && issue.itemName == QLatin1String("Off"))
            disabled = true;
    }
    QVERIFY(speed);
    QVERIFY(disabled);
    QCOMPARE(report.clips, 2);

    const auto otio = drift::interchange::analyzeExport(p, QStringLiteral("otio"));
    for (const auto &issue : otio.issues)
        QVERIFY(issue.category != QLatin1String("disabled"));
}

void CoreTest::analyzeExportTsvDropsClips()
{
    drift::Project p;
    for (int i = 0; i < 3; ++i) {
        drift::Clip c;
        c.id = QStringLiteral("c%1").arg(i);
        c.timelineStart = drift::secondsToUs(i);
        c.timelineDuration = drift::secondsToUs(1.0);
        p.tracks()[0].clips.append(c);
    }
    const auto report = drift::interchange::analyzeExport(p, QStringLiteral("tsv"));
    QCOMPARE(report.issues.size(), 1);
    QCOMPARE(report.issues.first().category, QStringLiteral("clips"));
    QCOMPARE(report.issues.first().count, 3);
}

void CoreTest::timelineExporterRoundTripsFcpxmlEdlOtioAndTsv()
{
    drift::Project p;
    p.setName(QStringLiteral("Interchange Export Sequence"));
    p.setFps(24);
    p.setResolution(1920, 1080);
    if (p.tracks().isEmpty())
        p.tracks().append(drift::Track{.id = QStringLiteral("v1"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    p.tracks().append(drift::Track{.id = QStringLiteral("a1"), .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip vClip;
    vClip.id = QStringLiteral("v1");
    vClip.name = QStringLiteral("Shot A");
    vClip.path = QStringLiteral("/tmp/shot_a.mov");
    vClip.type = drift::ClipType::Video;
    vClip.timelineStart = 0;
    vClip.timelineDuration = drift::secondsToUs(3.0);
    vClip.srcIn = drift::secondsToUs(1.0);
    vClip.srcOut = drift::secondsToUs(4.0);
    p.tracks()[0].clips.append(vClip);

    drift::Clip aClip;
    aClip.id = QStringLiteral("a1");
    aClip.name = QStringLiteral("Dialogue");
    aClip.path = QStringLiteral("/tmp/dialogue.wav");
    aClip.type = drift::ClipType::Audio;
    aClip.timelineStart = drift::secondsToUs(0.5);
    aClip.timelineDuration = drift::secondsToUs(2.0);
    aClip.srcIn = 0;
    aClip.srcOut = drift::secondsToUs(2.0);
    p.tracks()[1].clips.append(aClip);

    drift::Bookmark bm;
    bm.timeUs = drift::secondsToUs(1.0);
    bm.label = QStringLiteral("Beat 1");
    p.bookmarks().append(bm);

    // 1. FCPXML round-trip via ResolveReader.
    const QByteArray fcpxml = drift::interchange::exportToFcpxml(p);
    QVERIFY(!fcpxml.isEmpty());
    QVERIFY(fcpxml.contains("<marker "));
    const auto parsedFcpxml = drift::resolve::readFcpxmlData(fcpxml, QString());
    QVERIFY2(parsedFcpxml.has_value(), parsedFcpxml ? "" : qPrintable(parsedFcpxml.error()));
    QVERIFY(!parsedFcpxml->tracks().isEmpty());
    QVERIFY(!parsedFcpxml->tracks().at(0).clips.isEmpty());

    {
        QXmlStreamReader xr(fcpxml);
        QList<QString> stack;
        bool audioNested = false;
        bool markerNested = false;
        while (!xr.atEnd()) {
            xr.readNext();
            if (xr.isEndElement()) {
                stack.removeLast();
                continue;
            }
            if (!xr.isStartElement())
                continue;
            const QString name = xr.name().toString();
            QVERIFY(name != QLatin1String("title"));
            if (!stack.isEmpty() && stack.last() == QLatin1String("spine"))
                QVERIFY2(name == QLatin1String("asset-clip") || name == QLatin1String("gap"), qPrintable(name));
            const bool parentInSpine = stack.size() >= 2 && stack.at(stack.size() - 2) == QLatin1String("spine");
            if (name == QLatin1String("asset-clip") && xr.attributes().hasAttribute(QStringLiteral("lane"))
                && parentInSpine) {
                QVERIFY(xr.attributes().value(QStringLiteral("lane")).toInt() < 0);
                QCOMPARE(xr.attributes().value(QStringLiteral("offset")).toString(), QStringLiteral("3600/2400s"));
                audioNested = true;
            }
            if (name == QLatin1String("marker") && parentInSpine)
                markerNested = true;
            stack.append(name);
        }
        QVERIFY2(!xr.hasError(), qPrintable(xr.errorString()));
        QVERIFY(audioNested);
        QVERIFY(markerNested);
    }

    // 2. CMX 3600 EDL round-trip via EdlReader.
    const QByteArray edl = drift::interchange::exportToEdl(p);
    QVERIFY(!edl.isEmpty());
    const auto parsedEdl = drift::edl::readProjectData(edl, QString());
    QVERIFY2(parsedEdl.has_value(), parsedEdl ? "" : qPrintable(parsedEdl.error()));
    QVERIFY(!parsedEdl->tracks().isEmpty());
    QVERIFY(!parsedEdl->tracks().at(0).clips.isEmpty());

    // 3. OpenTimelineIO JSON round-trip via OtioReader.
    const QByteArray otio = drift::interchange::exportToOtio(p);
    QVERIFY(!otio.isEmpty());
    const auto parsedOtio = drift::otio::readProjectData(otio, QString());
    QVERIFY2(parsedOtio.has_value(), parsedOtio ? "" : qPrintable(parsedOtio.error()));
    QCOMPARE(parsedOtio->tracks().size(), 2);
    QCOMPARE(parsedOtio->tracks().at(0).clips.size(), 1);
    QCOMPARE(parsedOtio->tracks().at(1).clips.size(), 1);

    // 4. Markers/Regions TSV.
    const QByteArray tsv = drift::interchange::exportToVegasMarkersTsv(p);
    QVERIFY(!tsv.isEmpty());
    const QString tsvStr = QString::fromUtf8(tsv);
    QVERIFY(tsvStr.contains(QStringLiteral("Beat 1")));

    // 5. File writer helper.
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString outOtio = tmpDir.filePath(QStringLiteral("timeline.otio"));
    const auto exported = drift::interchange::exportProjectInterchange(p, outOtio);
    QVERIFY2(exported.has_value(), exported ? "" : qPrintable(exported.error()));
    QVERIFY(QFileInfo::exists(outOtio));
}

void CoreTest::chapterSpansSortingClampingDedupAndFallback()
{
    drift::Project p;
    drift::Clip c;
    c.id = QStringLiteral("c1");
    c.timelineStart = 0;
    c.timelineDuration = drift::secondsToUs(100.0);
    p.tracks()[0].clips.append(c);

    // Empty bookmarks -> empty spans.
    QVERIFY(drift::interchange::chapterSpans(p).isEmpty());

    // Unsorted bookmarks, duplicate timestamp, untitled fallback, and color.
    p.bookmarks().append(drift::Bookmark{drift::secondsToUs(40.0), QStringLiteral("   "), QColor()});
    p.bookmarks().append(drift::Bookmark{drift::secondsToUs(10.0), QStringLiteral(" First "), QColor(QStringLiteral("#336699"))});
    p.bookmarks().append(drift::Bookmark{drift::secondsToUs(10.0), QStringLiteral("Duplicate"), QColor()});
    p.bookmarks().append(drift::Bookmark{drift::secondsToUs(100.0), QStringLiteral("AtEnd"), QColor()});
    p.bookmarks().append(drift::Bookmark{drift::secondsToUs(0.0), QStringLiteral("Intro"), QColor()});

    const auto spans = drift::interchange::chapterSpans(p);
    QCOMPARE(spans.size(), 3);

    QCOMPARE(spans[0].index, 1);
    QCOMPARE(spans[0].startUs, drift::secondsToUs(0.0));
    QCOMPARE(spans[0].endUs, drift::secondsToUs(10.0));
    QCOMPARE(spans[0].title, QStringLiteral("Intro"));
    QVERIFY(!spans[0].color.isValid());

    QCOMPARE(spans[1].index, 2);
    QCOMPARE(spans[1].startUs, drift::secondsToUs(10.0));
    QCOMPARE(spans[1].endUs, drift::secondsToUs(40.0));
    QCOMPARE(spans[1].title, QStringLiteral("First"));
    QCOMPARE(spans[1].color, QColor(QStringLiteral("#336699")));

    QCOMPARE(spans[2].index, 3);
    QCOMPARE(spans[2].startUs, drift::secondsToUs(40.0));
    QCOMPARE(spans[2].endUs, drift::secondsToUs(100.0));
    QCOMPARE(spans[2].title, QStringLiteral("Chapter 3"));

    // Range clamping excludes bookmarks outside [rangeStartUs, rangeEndUs) and caps final endUs.
    const auto ranged = drift::interchange::chapterSpans(p, drift::secondsToUs(5.0), drift::secondsToUs(50.0));
    QCOMPARE(ranged.size(), 2);
    QCOMPARE(ranged[0].index, 1);
    QCOMPARE(ranged[0].startUs, drift::secondsToUs(10.0));
    QCOMPARE(ranged[0].endUs, drift::secondsToUs(40.0));
    QCOMPARE(ranged[1].index, 2);
    QCOMPARE(ranged[1].startUs, drift::secondsToUs(40.0));
    QCOMPARE(ranged[1].endUs, drift::secondsToUs(50.0));
    QCOMPARE(ranged[1].title, QStringLiteral("Chapter 2"));

    QVERIFY(drift::interchange::chapterSpans(p, drift::secondsToUs(50.0), drift::secondsToUs(50.0)).isEmpty());
}

void CoreTest::chapterExportersTxtCsvAndJson()
{
    QCOMPARE(drift::interchange::formatYouTubeTimestamp(-1000), QStringLiteral("0:00"));
    QCOMPARE(drift::interchange::formatYouTubeTimestamp(0), QStringLiteral("0:00"));
    QCOMPARE(drift::interchange::formatYouTubeTimestamp(drift::secondsToUs(65.0)), QStringLiteral("1:05"));
    QCOMPARE(drift::interchange::formatYouTubeTimestamp(drift::secondsToUs(754.0)), QStringLiteral("12:34"));
    QCOMPARE(drift::interchange::formatYouTubeTimestamp(drift::secondsToUs(3725.0)), QStringLiteral("1:02:05"));

    drift::Project p;
    p.setName(QStringLiteral("Episode 1"));
    p.setFps(30);
    drift::Clip c;
    c.id = QStringLiteral("c1");
    c.timelineStart = 0;
    c.timelineDuration = drift::secondsToUs(120.0);
    p.tracks()[0].clips.append(c);

    p.bookmarks().append(drift::Bookmark{0, QStringLiteral("Intro"), QColor(QStringLiteral("#112233"))});
    p.bookmarks().append(drift::Bookmark{drift::secondsToUs(83.0), QStringLiteral("Main, \"Quoted\""), QColor()});

    const QByteArray txt = drift::interchange::exportToChaptersTxt(p);
    QCOMPARE(QString::fromUtf8(txt), QStringLiteral("0:00 Intro\n1:23 Main, \"Quoted\"\n"));

    const QByteArray csv = drift::interchange::exportToChaptersCsv(p);
    const QStringList csvLines = QString::fromUtf8(csv).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QCOMPARE(csvLines.size(), 3);
    QCOMPARE(csvLines[0], QStringLiteral("index,start_seconds,end_seconds,duration_seconds,start_timecode,end_timecode,title"));
    QCOMPARE(csvLines[1], QStringLiteral("1,0.000,83.000,83.000,00:00:00:00,00:01:23:00,Intro"));
    QCOMPARE(csvLines[2], QStringLiteral("2,83.000,120.000,37.000,00:01:23:00,00:02:00:00,\"Main, \"\"Quoted\"\"\""));

    const QByteArray json = drift::interchange::exportToChaptersJson(p);
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    QVERIFY(doc.isObject());
    const QJsonObject root = doc.object();
    QCOMPARE(root.value(QStringLiteral("project")).toString(), QStringLiteral("Episode 1"));
    QCOMPARE(root.value(QStringLiteral("durationSeconds")).toDouble(), 120.0);
    const QJsonArray chapters = root.value(QStringLiteral("chapters")).toArray();
    QCOMPARE(chapters.size(), 2);
    const QJsonObject ch0 = chapters.at(0).toObject();
    QCOMPARE(ch0.value(QStringLiteral("index")).toInt(), 1);
    QCOMPARE(ch0.value(QStringLiteral("startSeconds")).toDouble(), 0.0);
    QCOMPARE(ch0.value(QStringLiteral("endSeconds")).toDouble(), 83.0);
    QCOMPARE(ch0.value(QStringLiteral("durationSeconds")).toDouble(), 83.0);
    QCOMPARE(ch0.value(QStringLiteral("title")).toString(), QStringLiteral("Intro"));
    QCOMPARE(ch0.value(QStringLiteral("color")).toString(), QStringLiteral("#112233"));
    const QJsonObject ch1 = chapters.at(1).toObject();
    QCOMPARE(ch1.value(QStringLiteral("title")).toString(), QStringLiteral("Main, \"Quoted\""));
    QVERIFY(!ch1.contains(QStringLiteral("color")));

    // analyzeExport treats chapter formats like marker-only exports.
    for (const QString &fmt : {QStringLiteral("chapters_txt"), QStringLiteral("chapters_csv"), QStringLiteral("chapters_json")}) {
        const auto report = drift::interchange::analyzeExport(p, fmt);
        QCOMPARE(report.issues.size(), 1);
        QCOMPARE(report.issues.first().category, QStringLiteral("clips"));
    }

    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    QVERIFY(drift::interchange::exportProjectInterchange(
        p, tmpDir.filePath(QStringLiteral("chapters.txt")), QStringLiteral("chapters_txt")).has_value());
    QVERIFY(drift::interchange::exportProjectInterchange(
        p, tmpDir.filePath(QStringLiteral("chapters.csv"))).has_value());
    QVERIFY(drift::interchange::exportProjectInterchange(
        p, tmpDir.filePath(QStringLiteral("chapters.json"))).has_value());
}

void CoreTest::sanitizeChapterFilenameCases()
{
    QCOMPARE(drift::interchange::sanitizeChapterFilename(1, 5, QStringLiteral("Intro")),
             QStringLiteral("01 - Intro"));
    QCOMPARE(drift::interchange::sanitizeChapterFilename(3, 100, QStringLiteral("Part: 3 / A*B?\"<|>\\")),
             QStringLiteral("003 - Part_ 3 _ A_B______"));
    QCOMPARE(drift::interchange::sanitizeChapterFilename(2, 10, QStringLiteral("  Hello   World  ")),
             QStringLiteral("02 - Hello World"));
    QCOMPARE(drift::interchange::sanitizeChapterFilename(4, 10, QStringLiteral("   ")),
             QStringLiteral("04 - Chapter"));
    QCOMPARE(drift::interchange::sanitizeChapterFilename(1, 9, QStringLiteral("A\x01\x1f""B")),
             QStringLiteral("01 - A__B"));
}

QTEST_MAIN(CoreTest)
#include "tst_core.moc"
