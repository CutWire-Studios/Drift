#include <QtTest>
#include "app/jobs/vision/SceneDetectController.h"
#include "app/editor/PreferencesController.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/sessions/MaskingController.h"
#include "app/mcp/McpController.h"
#include "app/editor/AppControllerDetail.h"
#include "app/editor/appcontroller/AppControllerInternal.h"
#include "app/mcp/ViewJson.h"
#include "app/editor/sessions/TeleprompterController.h"
#include "app/jobs/JobRegistry.h"
#include "app/jobs/render/BakeController.h"
#include "app/jobs/render/BakeFingerprint.h"
#include "core/base/CacheRoot.h"
#include "engine/compositor/GpuCompositor.h"
#include "engine/encode/bake/BakeFile.h"
#include <QUuid>
#include "core/project/Transcript.h"
#include "app/online/CloudProviders.h"

#include <QAbstractSocket>
#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>
#include <QImage>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include "engine/encode/proxies/ProxyLocation.h"
#include "engine/encode/proxies/ProxyNaming.h"
#include "engine/encode/proxies/ReverseProxyCache.h"
#include <QSignalSpy>

#include <filesystem>
#include <QTimer>
#include <QUrlQuery>

#include <atomic>
#include <thread>

#include "app/mcp/args/McpOpRegistry.h"
#include "app/mcp/tools/McpCatalog.h"
#include "app/mcp/tools/McpDispatcher.h"
#include "app/mcp/tools/McpWorkspace.h"
#include "engine/addons/AddonRegistry.h"
#include "app/mcp/transport/McpServer.h"
#include "app/mcp/transport/McpServer.h"
#include "app/mcp/protocol/McpJson.h"
#include "app/mcp/protocol/McpProtocol.h"
#include "app/mcp/protocol/McpSession.h"
#include "app/mcp/transport/McpBridge.h"
#include "app/platform/RunningInstances.h"
#include "app/mcp/transport/McpStdio.h"
#include "engine/addons/AddonPackage.h"
#include "engine/packages/audio/AudioEffectCatalog.h"
#include "engine/ml/audio/AstClassifier.h"
#include "engine/ml/audio/ClapTagger.h"
#include "engine/ml/vision/depth/DepthSidecar.h"
#include "engine/packages/animations/AnimationCatalog.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/gpu/GlRuntime.h"
#include "engine/packages/transitions/TransitionCatalog.h"
#include "engine/compositor/GpuCompositor.h"
#include "engine/ml/vision/detection/ObjectDetector.h"
#include "engine/render2d/pdf/PdfiumRuntime.h"
#include "core/effects/EffectStackStore.h"
#include "app/online/addons/AddonManager.h"
#include "app/editor/AppController.h"
#include "ui/preview/PreviewController.h"
#include "app/jobs/render/BakeController.h"
#include "TestZip.h"
#include "app/bin/AssetLibrary.h"
#include "engine/EngineTuning.h"
#include "engine/decode/hw/HwAccel.h"
#include "engine/decode/readers/ClipReader.h"
#include "app/bin/MediaBinController.h"
#include "app/online/downloads/DownloadCenter.h"
#include "app/online/assets/DriftAssetStore.h"
#include "app/online/assets/SfxLibrary.h"
#include "app/online/marketplace/CommunityInstaller.h"
#include "app/online/marketplace/MarketInstallRouter.h"
#include "app/online/marketplace/MarketplaceManifest.h"
#include "app/online/marketplace/StockInstaller.h"

#include <cmath>
#include <cstdio>

namespace {

// A homepage tool's args read and range-checked without running it: {} when fine, else the error.
QJsonObject checkHomepageArgs(const QString &name, const QJsonObject &args)
{
    const QJsonObject reply = drift::mcp::runRegisteredOp(*drift::mcp::homepageOp(name), nullptr, args);
    return reply.value(QStringLiteral("ok")).toBool() ? QJsonObject() : reply;
}

} // namespace

class McpTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Warm GlRuntime on the GUI thread once so background workers in tests never block waiting
        // for a queued GUI-thread offscreen surface creation while the test thread joins them.
        (void)GpuCompositor::isAvailable();
    }
    void catalogListsToolboxes();
    void sceneToolboxExposesSchemas();
    void sceneOpsRequireAnalysisFirst();
    void sceneWorkflowEndToEnd();
    void aiCapabilitiesReportsMissingModels();
    void audioTagToolsNeedTheirAddons();
    void audioTagToolsAnalyseImportedAudio();
    void catalogOpsIncludeWhen();
    void newTimelineOpensAndInspectFollows();
    void newTimelineOpenFalseLeavesEditedTimeline();
    void newTimelineNamesAndUndo();
    void newTimelineInApplyAtomicAndDryRun();
    void closeTimelineFallsBackToMain();
    void removeAssetDeletesUnplacedTimeline();
    void toolboxDescriptionsIncludeWhen();
    void segmentationOutputDefaultsToAdjustment();
    void agentNotificationsPreferenceOverMcp();
    void teleprompterOpsReadAndWrite();
    void teleprompterInApplyBatches();
    void deleteClipWithEffectsRemovesPinnedAdjustments();
    void copyEffectsGradesSeveralClipsInOneStep();
    void removeAllEffectsOp();
    void proxySuggestionFollowsThePreference();
    void captureFilesStayOutOfTheProject();
    void subtitleClipKeepsItsChosenName();
    void setSubtitleCuesKeepsPerWordData();
    void subtitleWordTools();
    void splittingANamedSubtitleClipNumbersThePieces();
    void insertClipRipplesTheTrack();
    void deleteClipsClosesTheSpace();
    void mutatingOpsReturnFinalGeometry();
    void rippleTrimMovesTheRest();
    void slipClipKeepsPlacement();
    void slipClipEdgeCases();
    void closeGapsClosesEveryHole();
    void closeGapsHonoursDecimalBounds();
    void reorderClipsKeepsTheSpacing();
    void replaceClipKeepsTheSlot();
    void setSequenceLaysOutTheTrack();
    void setTransformKeysOnlyInsideTheClip();
    void clipLabelsSurviveSplitsAndFind();
    void setClipLoopRepeatsTheRange();
    void setClipPreservePitch();
    void inspectFiltersTracksAndFields();
    void changeFeedListsEditsBySource();
    void dirtyDetailTellsTimelineFromView();
    void homepageToolsRejectUnknownArgs();
    void setEffectEnabledTargetsOneEffect();
    void replaceAssetWaitsForTheReprobe();
    void toolboxAnnotationsPresent();
    void toolboxUnknownIsError();
    void toolboxReturnsSchemas();
    void protocolInitializeAndToolsList();
    void protocolUnknownOp();
    void protocolNotificationHasNoReply();
    void sessionFileRoundTrip();
    void sessionFileMissing();
    void sessionRegistryListsInstancesNewestFirst();
    void sessionRegistryPrunesDeadInstances();
    void stdioBridgeStaysOnAttachedInstance();
    void bridgeServesToolsWithoutInstance();
    void bridgeRefusesToGuessBetweenInstances();
    void bridgeLaunchRejectsMissingProject();
    void bridgeNotificationBatchSendsNothing();
    void isolatedSessionLeavesUserStateAlone();
    void sessionRecordReportsProjectLoad();
    void extractionSweepSparesOtherInstances();
    void startupLockExcludesConcurrentStartup();
    void quitInstanceOnlyEndsIsolatedSessions();
    void bridgeCloseRefusesUsersEditor();
    void sessionRecordTracksProject();
    void stdioFramingIsNewlineDelimited();
    void stdioWriteEscapesEmbeddedNewlines();
    void stdioReadsNewlineDelimited();
    void stdioReadsCrlfBomAndBlankLines();
    void stdioReadsLegacyContentLength();
    void stdioReadsLargeMessage();
    void stdioReadsEofAndTrailingMessage();
    void serverRequiresBearerToken();
    void serverInitializeWithToken();
    void serverNotificationReturns202();
    void serverBindsChosenHost();
    void serverRefusesTakenExactPort();
    void serverRefusesOversizedRequests();
    void serverHealthReportsOpenGl();
    void mcpStartOnLaunchAppliesOnlyWhenInvoked();
    void mcpDisablingResetsStartOnLaunch();
    void applyUnknownOp();
    void depthToolsSampleAndClear();
    void catalogDispatcherParity();
    void workspaceListFilesStaysInside();
    void workspaceImportUrl();
    void workspaceFileUrl();
    void systemAddonRootMergesUnderUserRoot();
    void authoredEffectLifecycle();
    void authoredEffectTimeHistory();
    void proceduralAuthoringLifecycle();
    void generatorsAndScriptedText();
    void effectPresetHousekeeping();
    void textResultRoundsNumbers();
    void validateRejectsWrongType();
    void setTransformWrites3dPose();
    void setTransformIgnoreCamera();
    void setTransformLayer3dOnAlways3dClips();
    void clipCropRoundTrip();
    void setClipCropFitsStraighten();
    void validateEnumAndRange();
    void registryOpsParseStrictly();
    void effectParamWritesRejectUnknownKeys();
    void setTransformKeysOnlyAnimatedOrAutoKeyed();
    void setTransformScaleKeepsPosition();
    void transformLayerTools();
    void faceAndDepthEffectsStayOffAdjustmentLayers();
    void unknownOpSuggests();
    void listEffectsCompactAndById();
    void listEmojiHasIds();
    void listHistoryLimitAndShort();
    void applyFailureNotDuplicated();
    void searchFindsOps();
    void captureBeyondEndFlags();
    void previewViewTools();
    void relinkMediaMovesAFolder();
    void textVideoFillReferencesABinAsset();
    void applyBatchStopsAndUndoRevertsPrefix();
    void undoToCarriesTheSelectionById();
    void applyBatchOfNoOpsAddsNoUndoStep();
    void inspectIsCompact();
    void validateProjectListsProblems();
    void inspectLabelsTracksStably();
    void waitIdleWaitsForBackgroundWork();
    void transportStopAndRotateDuringAWait();
    void applyAtomicRollsBack();
    void applyDryRunChecksWithoutChanging();
    void importWithoutPreviewsDefersThumbnails();
    void inspectDetailRowIsCompact();
    void inspectClipAndTrackFilters();
    void mergeClipsMergesSubtitleTrack();
    void generateSubtitlesRejectsOverlappingSources();
    void inspectJobsCollapsed();
    void inspectIncludesProjectFields();
    void placeHonorsOverlapToggle();
    void moveToTrackCanOpenANewTrack();
    void workAreaRoundTrip();
    void exportOptionsAndSettings();
    void exportDoesNotInheritAudioOnlyFromAnEarlierRender();
    void exportVideoRequiresPath();
    void videoExportRejectsPendingFrameSave();
    void projectSetupRoundTrip();
    void projectSetupAnswersLayoutChooser();
    void newProjectWithCanvas();
    void closeProjectShowsStartScreen();
    void captureDoesNotInsertClip();
    void framesUniformReturnsN();
    void framesChangesDedupesFourShotClip();
    void framesAtRendersExactTimes();
    void framesAtNamesTheClipShowing();
    void framesClipModeReportsSourceAndTimeline();
    void framesReturnPathWritesJpeg();
    void activityPeaksLandOnCuts();
    void activityClipModeSkipsAudioWhenAsked();
    void waveformImageReturnsPngAndSummary();
    void applyRejectsWaveformImage();
    void toolboxEndpointAllowsFramesAndActivity();
    void listScenesExposesThumb();
    void marketOpsNeedConfiguredService();
    void marketStatusAndSectionSearch();
    void marketSearchPagesWithMore();
    void marketPreviewReturnsRawImage();
    void marketInstallPlacesAsOneUndoStep();
    void marketDownloadsListInjectedJobs();
    void marketCancelAndRetryRouteByKind();
    void marketDownloadAliasStillInstalls();
    void sceneOpsAcceptClipRef();
    void addEffectReportsHost();
    void graphicsAtTheSameTimeStackOnTheirOwnLanes();
    void autoReframeKeepsTheSourceAspectAndReportsItsScale();
    void splitClipKeepsEffectsOnBothHalves();
    void framesFlagsBeyondEnd();
    void inspectRevisionUnchanged();
    void listEffectsIncludesParams();
    void audioToolboxReturnsSchemas();
    void waveformReturnsPeaksOnFirstCall();
    void waveformReportsSilenceAsZero();
    void clipAnalysisIgnoresOtherTracksSolo();
    void detectBeatsRejectsShortRange();
    void detectBeatsFindsClickTempoAndPublishes();
    void splitOnBeatsCutsAndUndoesAsOneStep();
    void snapClipsToBeatsRespectsMaxDistance();
    void setVolumeRoundTrips();
    void adjustVolumeShiftsWholeCurve();
    void writingAtAKeyframeReadbackTimeReusesTheKey();
    void keyframeWritesStayInsideTheClip();
    void keyframeEasingThroughMcp();
    void bulkSmoothKeyframesAndUnlinkedTangents();
    void normalizeVolumeIsRelativeAndIdempotent();
    void duckUnderIsIdempotentAndKeepsTheEnvelope();
    void audioReadOpsAreNotUndoable();
    void armedBeatGridMakesMoveClipSnap();
    void undoExemptOpsMatchCatalogLimitations();
    void selectionBasedOpsExcludePlayheadOps();
    void inspectReportsSelectionAndUndo();
    void listHistoryLabelsApplyBatch();
    void unusedAssetsAreListedAndRemoved();
    void memoryStatsAndClearCache();
    void listHistoryReflectsTheHistoryLimit();
    void historyOpsSeeTheTrimmedStack();
    void historyHousekeepingOps();
    void applyWithoutHistoryJoinsTheNewestStep();
    void undoToRestoresSnapshot();
    void setRippleIsNotUndoable();
    void closeGapClosesOneHole();
    void closeGapAllTracksMovesEmptyTracks();
    void closeGapsAllTracksClosesEachHole();
    void closeGapAllTracksSnapsAndRefusesCleanly();
    void reimportOfFileChangedInPlaceReprobes();
    void refreshInFlightAcrossProjectReplaceIsDropped();
    void replaceInFlightAcrossProjectReplaceIsDropped();
    void replaceInFlightSurvivesBinModelRefresh();
    void saveProjectWithoutPathUsesCurrent();
    void detectSilenceFindsInjectedGap();
    void removeSilenceCutsMiddleGapWithDeclick();
    void removeSilenceKeepsSeparatedVideo();
    void getTranscriptReadsPhrasesAndWords();
    void generateSubtitlesUsesStoredTranscript();
    void transcribeReportsCachedAndJobs();
    void cloudOpsNeedKeyAndConsent();
    void localVoiceOpsValidateArgs();
    void scribeResponseBecomesTranscript();
    void keepRangesRebuildsLinkedPair();
    void assembleAppendsMultiAssetEdl();
    void cutWordsByTextAndIndex();
    void getWaveformImageReportsWords();
    void getWaveformWordsFollowTrackAudibility();
    void setEffectStringParamSetsFileParam();
    void addShapeReturnsMintedId();
    void shapeStyleLayersAndKeyframes();
    void motionToolboxIsCatalogued();
    void addLottieReportsDocument();
    void setLottieSlotValidatesTypes();
    void inspectLottieAddsNothing();
    void addSvgShowsInCapture();
    void svgOverridesThroughMcp();
    void importSvgBecomesVectorAsset();
    void model3dToolboxIsCatalogued();
    void importGlbBecomesModel3dAsset();
    void pdfClipOptionsAndKeyframes();
    void model3dKeyframesAndOptions();
    void sceneCameraTools();
    void lottieBatchUndoesAsOneStep();
    void setTextStyleAcceptsAnimation();
    void setTextStyleSolid3dMerges();
    void setFadeCurveTakesAnEdge();
    void textKeyframesThroughSetKeyframe();
    void importMediaTakesLottieBundles();
    void reviewTrackIsLeftOutOfExport();
    void setTrackSolo();
    void historyEntriesHaveHashes();
    void undoToByHash();
    void snapshotFileHashMatchesHistory();
    void linearHistoryDropsRedo();
    void updateBookmarkKeepsTimeWhenAtOmitted();
    void setMaskRoundTripsFreeformPoints();
    void setMaskAcceptsPointPairs();
    void useAsMaskMovesClipsIntoALiveMask();
    void useAsMaskInApplyAtomicAndDryRun();
    void convertClipToMaskMakesALaneMatte();
    void setMaskKeepsTheAspectLock();
    void setTransitionKindRejectsUnknownId();
    void textOpsRejectWrongClipKindAndUnknownPreset();
    void shapeOpsRejectUnknownKindAndWrongClip();
    void applyTextLookSameLookMergesParams();
    void paintDiscoveryOpsListPresets();
    void duplicateLayerAndUserPresetLifecycle();
    void rotationOpsRoundTripThroughInspect();
    void proxyOpsCreateCheckAndRemove();
    void bakeOpsListDeleteAndRefuse();
    void bakeRangeBakesAndGoesStale();
    void bakeWorkAreaRefusedInCompositeTab();
    void exportVideoRendersStaleBakesLive();
    void rebakeAllStaleSeesAnEditAtOnce();
    void bakeStaleBadgeFollowsSourcesAndSetup();
    void bakeStaleBadgeFollowsBlurScale();
    void splitBakeCountsSharedGopsOnce();
    void rebakeAllStaleQueuesNothingWhileBusy();
    void proxyLocationPreference();
    void performanceSettingsRoundTrip();
    void getPerformanceReplyShape();
    void binFolderOps();
    void removeAssetRefusesLockedTimeline();
    void exportChaptersReturnsFormatsAndWritesFile();
    void chapterOpsSchemasAndErrorPaths();
};

static QJsonObject rpc(const QString &method, const QJsonObject &params = {}, int id = 1)
{
    QJsonObject o{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("id"), id},
        {QStringLiteral("method"), method},
    };
    if (!params.isEmpty())
        o.insert(QStringLiteral("params"), params);
    return o;
}

static QByteArray httpPost(quint16 port, const QByteArray &auth, const QByteArray &body,
                           int *statusOut = nullptr)
{
    QTcpSocket socket;
    QEventLoop loop;
    QObject::connect(&socket, &QTcpSocket::connected, &loop, &QEventLoop::quit);
    QTimer::singleShot(2000, &loop, &QEventLoop::quit);
    socket.connectToHost(QStringLiteral("127.0.0.1"), port);
    if (socket.state() != QAbstractSocket::ConnectedState)
        loop.exec();
    if (socket.state() != QAbstractSocket::ConnectedState)
        return {};

    QByteArray req = "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n";
    if (!auth.isEmpty()) {
        req += "Authorization: ";
        req += auth;
        req += "\r\n";
    }
    req += "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n";
    req += body;
    socket.write(req);

    QByteArray response;
    QObject::connect(&socket, &QTcpSocket::readyRead, &loop, [&]() {
        response += socket.readAll();
        if (response.contains("\r\n\r\n")) {
            const int sep = response.indexOf("\r\n\r\n");
            const QByteArray header = response.left(sep);
            const int length = [&] {
                const QByteArray lower = header.toLower();
                const int at = lower.indexOf("content-length:");
                if (at < 0)
                    return 0;
                return header.mid(at + 15).trimmed().toInt();
            }();
            if (response.size() >= sep + 4 + length)
                loop.quit();
        }
    });
    QObject::connect(&socket, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    loop.exec();
    response += socket.readAll();

    const int sep = response.indexOf("\r\n\r\n");
    if (sep < 0)
        return {};
    if (statusOut) {
        const QByteArray line = response.left(response.indexOf('\n'));
        const auto parts = line.split(' ');
        *statusOut = parts.size() >= 2 ? parts.at(1).toInt() : 0;
    }
    return response.mid(sep + 4);
}

void McpTest::catalogListsToolboxes()
{
    const QJsonObject cat = drift::mcp::catalogPayload();
    QVERIFY(cat.value(QStringLiteral("ok")).toBool());
    const QJsonArray boxes = cat.value(QStringLiteral("toolboxes")).toArray();
    QCOMPARE(boxes.size(), 24);
    QStringList names;
    for (const QJsonValue &v : boxes)
        names.append(v.toObject().value(QStringLiteral("name")).toString());
    QVERIFY(names.contains(QStringLiteral("media")));
    QVERIFY(names.contains(QStringLiteral("timeline")));
    QVERIFY(names.contains(QStringLiteral("canvas")));
    QVERIFY(names.contains(QStringLiteral("project")));
    QVERIFY(names.contains(QStringLiteral("audio")));
    QVERIFY(names.contains(QStringLiteral("scene")));
    QVERIFY(names.contains(QStringLiteral("multicam")));
}

void McpTest::catalogOpsIncludeWhen()
{
    const QJsonObject compact = drift::mcp::catalogPayload();
    QVERIFY(!compact.contains(QStringLiteral("endpoints")));
    QVERIFY(!compact.contains(QStringLiteral("guide")));
    QVERIFY(!compact.contains(QStringLiteral("hint")));
    // Budgets, not targets: ~270 ops with one-line "when" hints. Raise only with new ops.
    const qsizetype compactSize = QJsonDocument(compact).toJson(QJsonDocument::Compact).size();
    // Raise for the bake ops, new_timeline/close_timeline, get/set_teleprompter, use_as_mask/convert_clip_to_mask,
    // slip_clip, mask_faces, the capture ops, the generator and text script ops, title templates, the beat-sync ops,
    // set_clip_preserve_pitch, the chapter ops, and the media repair and voice isolation ops.
    QVERIFY2(compactSize < 30500, qPrintable(QString::number(compactSize)));
    const qsizetype briefSize = QJsonDocument(drift::mcp::catalogPayload({.brief = true, .guide = {}, .endpoints = {}}))
                                    .toJson(QJsonDocument::Compact).size();
    QVERIFY2(briefSize < 14500, qPrintable(QString::number(briefSize))); // raise for the bake, animation, timeline, teleprompter, mask, generator, text script, title template, beat-sync, preserve pitch, chapter, repair and voice isolation ops

    const QJsonObject cat = drift::mcp::catalogPayload({.brief = {}, .guide = true, .endpoints = true});
    const QJsonArray boxes = cat.value(QStringLiteral("toolboxes")).toArray();
    QVERIFY(cat.contains(QStringLiteral("endpoints")));
    QVERIFY(cat.contains(QStringLiteral("guide")));
    const QString guide = cat.value(QStringLiteral("guide")).toString();
    QVERIFY(guide.contains(QStringLiteral("YOUR own tools")));
    QString limitations;
    for (const QJsonValue &v : cat.value(QStringLiteral("limitations")).toArray())
        limitations += v.toString();
    QVERIFY(limitations.contains(QStringLiteral("filesystem tools")));
    for (const QJsonValue &v : boxes) {
        const QJsonArray ops = v.toObject().value(QStringLiteral("ops")).toArray();
        QVERIFY(!ops.isEmpty());
        for (const QJsonValue &op : ops) {
            const QString line = op.toString();
            const int sep = line.indexOf(QStringLiteral(" — "));
            QVERIFY2(sep > 0, qPrintable(line));
            const QString when = line.mid(sep + 3);
            QVERIFY2(when.split(QLatin1Char(' ')).size() >= 3, qPrintable(line));
            QVERIFY2(when.size() <= 72, qPrintable(line));
        }
    }
}

// The cutout now always lands as a mask layer, so "adjustment" is the default. The two older
// spellings stay in the enum: repointing them silently would change what every existing agent
// call does, and dropping them would make previously valid calls fail.
void McpTest::segmentationOutputDefaultsToAdjustment()
{
    const QJsonObject payload = drift::mcp::toolboxPayload(QStringLiteral("segmentation"));
    const QJsonArray tools = payload.value(QStringLiteral("tools")).toArray();

    int checked = 0;
    for (const QJsonValue &v : tools) {
        const QJsonObject tool = v.toObject();
        const QString name = tool.value(QStringLiteral("name")).toString();
        if (name != QLatin1String("segment_clip") && name != QLatin1String("run_segmentation"))
            continue;

        const QJsonObject output = tool.value(QStringLiteral("inputSchema"))
                                       .toObject()
                                       .value(QStringLiteral("properties"))
                                       .toObject()
                                       .value(QStringLiteral("output"))
                                       .toObject();
        QVERIFY2(!output.isEmpty(), qPrintable(name));
        QCOMPARE(output.value(QStringLiteral("default")).toString(), QStringLiteral("adjustment"));

        QStringList values;
        for (const QJsonValue &e : output.value(QStringLiteral("enum")).toArray())
            values.append(e.toString());
        QVERIFY2(values.contains(QStringLiteral("adjustment")), qPrintable(name));
        QVERIFY2(values.contains(QStringLiteral("clips")), qPrintable(name));
        QVERIFY2(values.contains(QStringLiteral("mask")), qPrintable(name));

        // The description must not still promise the old two-track behaviour.
        QVERIFY2(!output.value(QStringLiteral("description"))
                      .toString()
                      .contains(QStringLiteral("splits the subject onto its own clip")),
                 qPrintable(name));
        ++checked;
    }
    QCOMPARE(checked, 2);
}

// The agent can turn its own notifications down (a global, persisted preference) and read it back.
void McpTest::agentNotificationsPreferenceOverMcp()
{
    AssetLibrary library;
    AppController state(&library);
    const QString saved = state.preferences()->agentNotifications();
    const auto restore = qScopeGuard([&] { state.preferences()->setAgentNotifications(saved); });
    drift::mcp::McpDispatcher dispatcher(&state);

    QJsonObject set = dispatcher.applyOne(QStringLiteral("set_ui_preferences"),
                                          {{QStringLiteral("agentNotifications"), QStringLiteral("all")}});
    QVERIFY2(set.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(set).toJson()));
    QCOMPARE(set.value(QStringLiteral("agentNotifications")).toString(), QStringLiteral("all"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("get_ui_preferences"), {}).value(QStringLiteral("agentNotifications")).toString(),
             QStringLiteral("all"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_ui_preferences"), {{QStringLiteral("agentNotifications"), QStringLiteral("loud")}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    // none would hide the agent's own warnings, so only the user can pick it.
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_ui_preferences"), {{QStringLiteral("agentNotifications"), QStringLiteral("none")}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(state.preferences()->agentNotifications(), QStringLiteral("all"));
    state.preferences()->setAgentNotifications(QStringLiteral("none"));

    // Through the server (where the agent scope applies): with notifications off, an op whose
    // error detail is the editor's message still returns that detail -- quiet only skips the toast.
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    drift::mcp::McpServer server(&state);
    const QJsonObject request{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                              {QStringLiteral("id"), 1},
                              {QStringLiteral("method"), QStringLiteral("tools/call")},
                              {QStringLiteral("params"),
                               QJsonObject{{QStringLiteral("name"), QStringLiteral("generate_subtitles")},
                                           {QStringLiteral("arguments"),
                                            QJsonObject{{QStringLiteral("track"), 0},
                                                        {QStringLiteral("start"), 1.0},
                                                        {QStringLiteral("end"), 1.0}}}}}};
    const QJsonObject result = server.handleRpc(QString(), request).toObject().value(QStringLiteral("result")).toObject();
    const QJsonObject payload = QJsonDocument::fromJson(result.value(QStringLiteral("content")).toArray().first().toObject()
                                                            .value(QStringLiteral("text")).toString().toUtf8()).object();
    QCOMPARE(payload.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY2(!payload.value(QStringLiteral("detail")).toString().isEmpty(), qPrintable(QJsonDocument(payload).toJson()));
    QVERIFY(!state.mcp()->inAgentCall());
}

// get_teleprompter / set_teleprompter: the script is saved with the project but not undoable; the
// settings are the user's global ones.
void McpTest::teleprompterOpsReadAndWrite()
{
    AssetLibrary library;
    AppController state(&library);
    TeleprompterController *prompter = state.teleprompter();
    const double speed = prompter->speed();
    const int size = prompter->fontSize();
    const bool overlay = prompter->overlayEnabled();
    const bool follow = prompter->followRecording();
    const auto restore = qScopeGuard([&] {
        prompter->setSpeed(speed);
        prompter->setFontSize(size);
        prompter->setOverlayEnabled(overlay);
        prompter->setFollowRecording(follow);
    });
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto script = [&] { return dispatcher.applyOne(QStringLiteral("get_teleprompter"), {}).value(QStringLiteral("script")).toString(); };

    QVERIFY(drift::mcp::isReadOnlyOp(QStringLiteral("get_teleprompter")));
    QVERIFY(drift::mcp::undoExemptOps().contains(QStringLiteral("set_teleprompter")));
    prompter->setScript(QString());
    const QJsonObject empty = dispatcher.applyOne(QStringLiteral("get_teleprompter"), {});
    QVERIFY2(empty.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(empty).toJson()));
    QCOMPARE(empty.value(QStringLiteral("script")).toString(), QString());
    QCOMPARE(empty.value(QStringLiteral("lines")).toInt(), 0);

    const qsizetype depth = state.undoHistory().size();
    const QJsonObject set = dispatcher.applyOne(
        QStringLiteral("set_teleprompter"),
        {{QStringLiteral("script"), QStringLiteral("Line one\r\nLine two")},
         {QStringLiteral("speed"), 1.5},
         {QStringLiteral("font_size"), 48},
         {QStringLiteral("overlay"), true},
         {QStringLiteral("follow_recording"), false}});
    QVERIFY2(set.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(set).toJson()));
    QCOMPARE(set.value(QStringLiteral("lines")).toInt(), 2);
    QCOMPARE(set.value(QStringLiteral("chars")).toInt(), 17);
    QCOMPARE(set.value(QStringLiteral("speed")).toDouble(), 1.5);
    QCOMPARE(set.value(QStringLiteral("font_size")).toInt(), 48);
    QVERIFY(set.value(QStringLiteral("overlay")).toBool());
    QVERIFY(!set.value(QStringLiteral("follow_recording")).toBool());
    QVERIFY(!set.contains(QStringLiteral("script")));
    QCOMPARE(prompter->script(), QStringLiteral("Line one\nLine two"));
    QCOMPARE(state.project()->teleprompterScript(), QStringLiteral("Line one\nLine two"));
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    QCOMPARE(state.undoHistory().size(), depth);
    QCOMPARE(script(), QStringLiteral("Line one\nLine two"));

    const QJsonObject detail = dispatcher.inspect({{QStringLiteral("dirty_detail"), true}})
                                   .value(QStringLiteral("dirty_detail")).toObject();
    QVERIFY2(detail.value(QStringLiteral("other")).toArray().contains(QStringLiteral("teleprompter_script")),
             qPrintable(QJsonDocument(detail).toJson()));
    QVERIFY(!detail.value(QStringLiteral("timeline")).toBool());

    const QJsonObject conflict = dispatcher.applyOne(QStringLiteral("set_teleprompter"), {{QStringLiteral("script"), QStringLiteral("Other")}});
    QCOMPARE(conflict.value(QStringLiteral("error")).toString(), QStringLiteral("conflict"));
    QCOMPARE(script(), QStringLiteral("Line one\nLine two"));

    // Settings sent alongside a conflicting script stay unchanged.
    const QJsonObject conflictWithSettings = dispatcher.applyOne(
        QStringLiteral("set_teleprompter"),
        {{QStringLiteral("script"), QStringLiteral("Other")}, {QStringLiteral("speed"), 4.0}, {QStringLiteral("font_size"), 80},
         {QStringLiteral("overlay"), false}, {QStringLiteral("follow_recording"), true}});
    QCOMPARE(conflictWithSettings.value(QStringLiteral("error")).toString(), QStringLiteral("conflict"));
    QCOMPARE(prompter->speed(), 1.5);
    QCOMPARE(prompter->fontSize(), 48);
    QVERIFY(prompter->overlayEnabled());
    QVERIFY(!prompter->followRecording());

    // Echoing back exactly what get_teleprompter returned never conflicts, even with CRLF stored.
    const QJsonObject echoed = dispatcher.applyOne(QStringLiteral("set_teleprompter"), {{QStringLiteral("script"), script()}});
    QVERIFY2(echoed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(echoed).toJson()));
    prompter->setScript(QStringLiteral("Line one\r\nLine two"));
    prompter->setPosition(4.0);
    const QJsonObject crlfEcho = dispatcher.applyOne(QStringLiteral("set_teleprompter"), {{QStringLiteral("script"), QStringLiteral("Line one\r\nLine two")}});
    QVERIFY2(crlfEcho.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(crlfEcho).toJson()));
    QCOMPARE(script(), QStringLiteral("Line one\nLine two")); // stored with LF from then on
    QCOMPARE(prompter->position(), 0.0);                       // the stored text changed, so it starts from the top
    prompter->setScript(QStringLiteral("Line one\nLine two"));

    prompter->setPosition(5.0);
    const QJsonObject replaced = dispatcher.applyOne(QStringLiteral("set_teleprompter"),
                                                     {{QStringLiteral("script"), QStringLiteral("Other")}, {QStringLiteral("replace"), true}});
    QVERIFY2(replaced.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(replaced).toJson()));
    QCOMPARE(script(), QStringLiteral("Other"));
    QCOMPARE(prompter->position(), 0.0);

    prompter->setPosition(3.0);
    const QJsonObject same = dispatcher.applyOne(QStringLiteral("set_teleprompter"), {{QStringLiteral("script"), QStringLiteral("Other")}});
    QVERIFY2(same.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(same).toJson()));
    QCOMPARE(prompter->position(), 3.0);   // an identical script is not a new one: no reset

    // An empty script over a non-empty one conflicts without replace and clears with it; reset stops playback.
    const QJsonObject clearConflict = dispatcher.applyOne(QStringLiteral("set_teleprompter"), {{QStringLiteral("script"), QString()}});
    QCOMPARE(clearConflict.value(QStringLiteral("error")).toString(), QStringLiteral("conflict"));
    QCOMPARE(script(), QStringLiteral("Other"));
    prompter->setPlaying(true);
    const QJsonObject cleared = dispatcher.applyOne(QStringLiteral("set_teleprompter"), {{QStringLiteral("script"), QString()}, {QStringLiteral("replace"), true}});
    QVERIFY2(cleared.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(cleared).toJson()));
    QCOMPARE(script(), QString());
    QVERIFY(!prompter->playing());
    QVERIFY(!cleared.value(QStringLiteral("playing")).toBool());
    QCOMPARE(prompter->position(), 0.0);
    prompter->setScript(QStringLiteral("Other"));

    // Null values are absent: the script and every setting stay as they were.
    const QJsonObject nulls = dispatcher.applyOne(QStringLiteral("set_teleprompter"),
                                                  {{QStringLiteral("script"), QJsonValue(QJsonValue::Null)},
                                                   {QStringLiteral("speed"), QJsonValue(QJsonValue::Null)},
                                                   {QStringLiteral("font_size"), QJsonValue(QJsonValue::Null)},
                                                   {QStringLiteral("overlay"), QJsonValue(QJsonValue::Null)},
                                                   {QStringLiteral("follow_recording"), QJsonValue(QJsonValue::Null)}});
    QVERIFY2(nulls.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(nulls).toJson()));
    QCOMPARE(script(), QStringLiteral("Other"));
    QCOMPARE(prompter->speed(), 1.5);
    QCOMPARE(prompter->fontSize(), 48);
    QVERIFY(prompter->overlayEnabled());
    QVERIFY(!prompter->followRecording());

    // Strict parse: bool strings, 0/1 and numeric strings are rejected, and nothing changes.
    for (const QJsonObject &bad : {QJsonObject{{QStringLiteral("overlay"), QStringLiteral("0")}},
                                   {{QStringLiteral("overlay"), QStringLiteral("true")}},
                                   {{QStringLiteral("follow_recording"), 1}},
                                   {{QStringLiteral("speed"), QStringLiteral("2")}},
                                   {{QStringLiteral("font_size"), QStringLiteral("40")}},
                                   {{QStringLiteral("font_size"), QStringLiteral("60.0")}},
                                   {{QStringLiteral("font_size"), QStringLiteral("5e1")}},
                                   {{QStringLiteral("font_size"), QStringLiteral("70")}}}) {
        QCOMPARE(dispatcher.applyOne(QStringLiteral("set_teleprompter"), bad).value(QStringLiteral("error")).toString(),
                 QStringLiteral("bad_args"));
    }
    QVERIFY(prompter->overlayEnabled());
    QVERIFY(!prompter->followRecording());
    QCOMPARE(prompter->speed(), 1.5);
    QCOMPARE(prompter->fontSize(), 48);
    prompter->setSpeed(1.5);
    prompter->setFontSize(48);
    prompter->setFollowRecording(false);

    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_teleprompter"), {{QStringLiteral("speed"), 9}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_teleprompter"), {{QStringLiteral("font_size"), 8}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(prompter->speed(), 1.5);
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_teleprompter"), {}).value(QStringLiteral("ok")).toBool());
}

void McpTest::teleprompterInApplyBatches()
{
    AssetLibrary library;
    AppController state(&library);
    TeleprompterController *prompter = state.teleprompter();
    prompter->setScript(QString());
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [](const QString &tool, const QJsonObject &args) {
        return QJsonObject{{QStringLiteral("tool"), tool}, {QStringLiteral("args"), args}};
    };

    qsizetype depth = state.undoHistory().size();
    QJsonObject reply = dispatcher.apply({{QStringLiteral("ops"), QJsonArray{call(QStringLiteral("set_teleprompter"), {{QStringLiteral("script"), QStringLiteral("Read me")}})}}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    QCOMPARE(state.undoHistory().size(), depth);
    QVERIFY(state.projectFile()->hasUnsavedChanges());

    reply = dispatcher.apply({{QStringLiteral("ops"),
                               QJsonArray{call(QStringLiteral("set_teleprompter"), {{QStringLiteral("script"), QStringLiteral("Second")}, {QStringLiteral("replace"), true}}),
                                          call(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("T")}, {QStringLiteral("at"), 0}})}}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    QCOMPARE(state.undoHistory().size(), depth + 1);
    const QString hashWithText = state.project()->contentHash();
    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());
    QVERIFY(state.project()->contentHash() != hashWithText);
    QCOMPARE(prompter->script(), QStringLiteral("Second"));

    reply = dispatcher.apply({{QStringLiteral("atomic"), true},
                              {QStringLiteral("ops"), QJsonArray{call(QStringLiteral("set_teleprompter"), {{QStringLiteral("script"), QStringLiteral("x")}, {QStringLiteral("replace"), true}})}}});
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY2(reply.value(QStringLiteral("detail")).toString().contains(QStringLiteral("atomic")), qPrintable(QJsonDocument(reply).toJson()));
    QCOMPARE(prompter->script(), QStringLiteral("Second"));

    reply = dispatcher.apply({{QStringLiteral("atomic"), true},
                              {QStringLiteral("ops"), QJsonArray{call(QStringLiteral("get_teleprompter"), {})}}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));

    reply = dispatcher.apply({{QStringLiteral("dry_run"), true},
                              {QStringLiteral("ops"), QJsonArray{call(QStringLiteral("set_teleprompter"), {{QStringLiteral("font_size"), 500}})}}});
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("dry_run_failed"));
    QCOMPARE(reply.value(QStringLiteral("problems")).toArray().first().toObject().value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
}

// delete_clip leaves a graded clip's adjustments behind by default (unlinked, still grading
// whatever moves under them); with_effects:true removes them with the clip.
void McpTest::deleteClipWithEffectsRemovesPinnedAdjustments()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    for (int i = 0; i < 2; ++i) {
        drift::Clip clip;
        clip.id = QStringLiteral("clip-%1").arg(i);
        clip.type = drift::ClipType::Video;
        clip.timelineStart = drift::secondsToUs(2.0 * i);
        clip.timelineDuration = drift::secondsToUs(2.0);
        clip.srcIn = 0;
        clip.srcOut = clip.timelineDuration;
        state.project()->tracks()[0].clips.append(clip);
    }
    state.project()->ensureTrackIds();

    drift::mcp::McpDispatcher dispatcher(&state);
    for (const QString &id : {QStringLiteral("clip-0"), QStringLiteral("clip-1")}) {
        const QJsonObject added = dispatcher.applyOne(
            QStringLiteral("add_effect"),
            {{QStringLiteral("clip"), id}, {QStringLiteral("effect"), QStringLiteral("adjust.contrast")}});
        QVERIFY2(added.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(added).toJson()));
    }
    const auto adjustmentsLinkedTo = [&](const QString &id) {
        int n = 0;
        for (const drift::Track &track : state.project()->tracks())
            for (const drift::Clip &clip : track.clips)
                n += clip.type == drift::ClipType::Adjustment && clip.linkedClipId == id;
        return n;
    };
    const auto unlinkedAdjustments = [&]() {
        int n = 0;
        for (const drift::Track &track : state.project()->tracks())
            for (const drift::Clip &clip : track.clips)
                n += clip.type == drift::ClipType::Adjustment && clip.linkedClipId.isEmpty();
        return n;
    };
    QCOMPARE(adjustmentsLinkedTo(QStringLiteral("clip-0")), 1);
    QCOMPARE(adjustmentsLinkedTo(QStringLiteral("clip-1")), 1);

    QJsonObject removed = dispatcher.applyOne(
        QStringLiteral("delete_clip"),
        {{QStringLiteral("clip"), QStringLiteral("clip-1")}, {QStringLiteral("with_effects"), true}});
    QVERIFY2(removed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(removed).toJson()));
    QCOMPARE(adjustmentsLinkedTo(QStringLiteral("clip-1")), 0);
    QCOMPARE(unlinkedAdjustments(), 0);
    QCOMPARE(adjustmentsLinkedTo(QStringLiteral("clip-0")), 1);

    removed = dispatcher.applyOne(QStringLiteral("delete_clip"), {{QStringLiteral("clip"), QStringLiteral("clip-0")}});
    QVERIFY2(removed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(removed).toJson()));
    QCOMPARE(unlinkedAdjustments(), 1);
}

// copy_effects copies a clip's grade onto several clips in one undo step, appending, and refuses
// before changing anything when a target is unknown or the source has no effects.
void McpTest::copyEffectsGradesSeveralClipsInOneStep()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    for (int i = 0; i < 3; ++i) {
        drift::Clip clip;
        clip.id = QStringLiteral("clip-%1").arg(i);
        clip.type = drift::ClipType::Video;
        clip.timelineStart = drift::secondsToUs(2.0 * i);
        clip.timelineDuration = drift::secondsToUs(2.0);
        clip.srcOut = clip.timelineDuration;
        state.project()->tracks()[0].clips.append(clip);
    }
    drift::mcp::McpDispatcher dispatcher(&state);
    for (const QString &effect : {QStringLiteral("adjust.contrast"), QStringLiteral("film_grain")})
        QVERIFY(dispatcher.applyOne(QStringLiteral("add_effect"),
                                    {{QStringLiteral("clip"), QStringLiteral("clip-0")}, {QStringLiteral("effect"), effect}})
                    .value(QStringLiteral("ok")).toBool());
    const auto stackOf = [&](const QString &id) {
        QStringList ids;
        const QPair<int, int> at = state.mcp()->locateClip(id);
        for (const EffectView &e : state.clipAt(at.first, at.second).effects)
            ids.append(e.catalogId);
        return ids;
    };
    const QStringList grade = stackOf(QStringLiteral("clip-0"));
    QCOMPARE(grade.size(), 2);

    // Unknown target or an empty source: refused, nothing changed.
    const int steps = state.undoHistory().size();
    QCOMPARE(dispatcher.applyOne(QStringLiteral("copy_effects"),
                                 {{QStringLiteral("from"), QStringLiteral("clip-0")},
                                  {QStringLiteral("to"), QJsonArray{QStringLiteral("clip-1"), QStringLiteral("nope")}}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QVERIFY(stackOf(QStringLiteral("clip-1")).isEmpty());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("copy_effects"),
                                 {{QStringLiteral("from"), QStringLiteral("clip-2")},
                                  {QStringLiteral("to"), QJsonArray{QStringLiteral("clip-1")}}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QCOMPARE(state.undoHistory().size(), steps);

    // Two targets, one undo step; clip-2 already has an effect, which stays first.
    QVERIFY(dispatcher.applyOne(QStringLiteral("add_effect"),
                                {{QStringLiteral("clip"), QStringLiteral("clip-2")}, {QStringLiteral("effect"), QStringLiteral("adjust.hue")}})
                .value(QStringLiteral("ok")).toBool());
    const int before = state.undoHistory().size();
    const QJsonObject copied = dispatcher.applyOne(QStringLiteral("copy_effects"),
                                                   {{QStringLiteral("from"), QStringLiteral("clip-0")},
                                                    {QStringLiteral("to"), QJsonArray{QStringLiteral("clip-1"), QStringLiteral("clip-2")}}});
    QVERIFY2(copied.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(copied).toJson()));
    const QJsonArray perTarget = copied.value(QStringLiteral("to")).toArray();
    QCOMPARE(perTarget.size(), 2);
    QCOMPARE(perTarget.at(0).toObject().value(QStringLiteral("effects")).toInt(), 2);
    QCOMPARE(perTarget.at(1).toObject().value(QStringLiteral("effects")).toInt(), 2);
    QCOMPARE(stackOf(QStringLiteral("clip-1")), grade);
    QCOMPARE(stackOf(QStringLiteral("clip-2")), QStringList{QStringLiteral("adjust.hue")} + grade);
    QCOMPARE(state.undoHistory().size(), before + 1);

    state.undo();
    QVERIFY(stackOf(QStringLiteral("clip-1")).isEmpty());
    QCOMPARE(stackOf(QStringLiteral("clip-2")), QStringList{QStringLiteral("adjust.hue")});

    // A repeated target gets one copy; an adjustment target is refused up front.
    QVERIFY(dispatcher.applyOne(QStringLiteral("copy_effects"),
                                {{QStringLiteral("from"), QStringLiteral("clip-0")},
                                 {QStringLiteral("to"), QJsonArray{QStringLiteral("clip-1"), QStringLiteral("clip-1")}}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(stackOf(QStringLiteral("clip-1")), grade);
    QString host;
    for (const drift::Track &track : state.project()->tracks())
        for (const drift::Clip &c : track.clips)
            if (c.type == drift::ClipType::Adjustment)
                host = c.id;
    QVERIFY(!host.isEmpty());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("copy_effects"),
                                 {{QStringLiteral("from"), QStringLiteral("clip-0")},
                                  {QStringLiteral("to"), QJsonArray{QStringLiteral("clip-2"), host}}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(stackOf(QStringLiteral("clip-2")), QStringList{QStringLiteral("adjust.hue")});

    // Targets on two tracks, the first on the top track with no effect lane yet: minting its lane
    // shifts the second target's track, which is why targets are located again by id.
    state.project()->tracks().prepend(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip top;
    top.id = QStringLiteral("top");
    top.type = drift::ClipType::Video;
    top.timelineDuration = drift::secondsToUs(2.0);
    top.srcOut = top.timelineDuration;
    state.project()->tracks()[0].clips.append(top);
    state.project()->ensureTrackIds();
    state.mcp()->bumpEditRevision(); // edited behind the controller's back: refresh its clip index
    const QJsonObject spread = dispatcher.applyOne(QStringLiteral("copy_effects"),
                                                   {{QStringLiteral("from"), QStringLiteral("clip-0")},
                                                    {QStringLiteral("to"), QJsonArray{QStringLiteral("top"), QStringLiteral("clip-2")}}});
    QVERIFY2(spread.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(spread).toJson()));
    QCOMPARE(stackOf(QStringLiteral("top")), grade);
    QCOMPARE(stackOf(QStringLiteral("clip-2")), QStringList{QStringLiteral("adjust.hue")} + grade);

    // An effect whose addon isn't installed is copied, named in the reply, and its warning is
    // still on the status line after an outer apply batch has finished.
    for (drift::Track &track : state.project()->tracks())
        for (drift::Clip &c : track.clips)
            if (c.type == drift::ClipType::Adjustment && c.linkedClipId == QStringLiteral("clip-0")) {
                drift::Effect ghost;
                ghost.catalogId = QStringLiteral("addon.not_installed_here");
                c.effects.append(ghost);
            }
    state.mcp()->bumpEditRevision();
    const QJsonObject batch = dispatcher.apply(QJsonObject{
        {QStringLiteral("ops"),
         QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("copy_effects")},
                                {QStringLiteral("args"), QJsonObject{{QStringLiteral("from"), QStringLiteral("clip-0")},
                                                                     {QStringLiteral("to"), QJsonArray{QStringLiteral("clip-1")}}}}}}}});
    QVERIFY2(batch.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(batch).toJson()));
    const QJsonObject inner = batch.value(QStringLiteral("done")).toArray().first().toObject().value(QStringLiteral("result")).toObject();
    QCOMPARE(inner.value(QStringLiteral("not_installed")).toArray(), QJsonArray{QStringLiteral("addon.not_installed_here")});
    QCOMPARE(state.lastMessageSeverity(), QStringLiteral("warning"));
    QVERIFY2(state.lastMessage().contains(QStringLiteral("addon.not_installed_here")), qPrintable(state.lastMessage()));
}

void McpTest::removeAllEffectsOp()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("graded");
    clip.type = drift::ClipType::Video;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks()[0].clips.append(clip);

    drift::mcp::McpDispatcher dispatcher(&state);
    for (int i = 0; i < 2; ++i) {
        const QJsonObject added = dispatcher.applyOne(
            QStringLiteral("add_effect"),
            {{QStringLiteral("clip"), QStringLiteral("graded")}, {QStringLiteral("effect"), QStringLiteral("adjust.contrast")}});
        QVERIFY2(added.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(added).toJson()));
    }
    QCOMPARE(state.project()->tracks().size(), 2);

    const QJsonObject audio = dispatcher.applyOne(
        QStringLiteral("add_audio_effect"),
        {{QStringLiteral("clip"), QStringLiteral("graded")}, {QStringLiteral("effect"), QStringLiteral("space.autopan")}});
    QVERIFY2(audio.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(audio).toJson()));

    // The effect host id that add_effect reported stands for the clip.
    QString hostId;
    for (const drift::Track &track : state.project()->tracks())
        for (const drift::Clip &c : track.clips)
            if (c.type == drift::ClipType::Adjustment && c.adjustmentKind == drift::AdjustmentKind::VideoEffects)
                hostId = c.id;
    QVERIFY(!hostId.isEmpty());

    QJsonObject result = dispatcher.applyOne(QStringLiteral("remove_all_effects"),
                                             {{QStringLiteral("clip"), hostId}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(result).toJson()));
    QCOMPARE(result.value(QStringLiteral("removed")).toInt(), 2);
    QCOMPARE(result.value(QStringLiteral("id")).toString(), QStringLiteral("graded"));
    QCOMPARE(result.value(QStringLiteral("track")).toInt(), 0);
    QCOMPARE(result.value(QStringLiteral("index")).toInt(), 0);
    QCOMPARE(state.project()->tracks().size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);

    result = dispatcher.applyOne(QStringLiteral("remove_all_effects"), {{QStringLiteral("clip"), QStringLiteral("graded")}});
    QVERIFY(result.value(QStringLiteral("ok")).toBool());
    QCOMPARE(result.value(QStringLiteral("removed")).toInt(), 0);

    result = dispatcher.applyOne(QStringLiteral("remove_all_effects"), {{QStringLiteral("clip"), QStringLiteral("nope")}});
    QVERIFY(!result.value(QStringLiteral("ok")).toBool());
}

// capture({full:true}) used to write freeze-*.png into the project's media folder, where they
// piled up and a save bundled them. They go to the session's agent-image cache now, and path
// lets the agent pick the file.
void McpTest::captureFilesStayOutOfTheProject()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpCaptureTest"));
    const auto restore = qScopeGuard([&] {
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString cache = state.mcp()->imageLog()->sessionDir();
    QVERIFY(!cache.isEmpty());

    // Importing a file from the agent-image cache copies it into the project's media, so the
    // project never points at a file the cache sweep deletes. Two captures with the same name
    // stay two images. (No compositor needed.)
    QTemporaryDir otherSession(QDir(cache).absoluteFilePath(QStringLiteral("../import-test-XXXXXX")));
    QVERIFY(otherSession.isValid());
    const QString first = QDir(cache).filePath(QStringLiteral("look.png"));
    const QString second = otherSession.filePath(QStringLiteral("look.png"));
    QImage red(16, 16, QImage::Format_RGB32);
    red.fill(Qt::red);
    QImage blue(16, 16, QImage::Format_RGB32);
    blue.fill(Qt::blue);
    QVERIFY(red.save(first, "PNG"));
    QVERIFY(blue.save(second, "PNG"));
    const QJsonObject imported = dispatcher.applyOne(QStringLiteral("import_media"),
                                                     {{QStringLiteral("paths"), QJsonArray{first, second}}});
    QVERIFY2(imported.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(imported).toJson()));
    const QJsonArray copied = imported.value(QStringLiteral("copied_into_project")).toArray();
    QCOMPARE(copied.size(), 2);
    const QString redCopy = copied.at(0).toString();
    const QString blueCopy = copied.at(1).toString();
    QVERIFY(redCopy != blueCopy);
    for (const QString &path : {redCopy, blueCopy})
        QVERIFY2(path.contains(QStringLiteral("projects/%1/media").arg(state.project()->id())), qPrintable(path));
    QVERIFY(QFile::remove(first));
    QVERIFY(QFile::remove(second));
    QCOMPARE(QImage(redCopy).pixelColor(0, 0), QColor(Qt::red));
    QCOMPARE(QImage(blueCopy).pixelColor(0, 0), QColor(Qt::blue));
    QStringList assetPaths;
    for (const drift::MediaAsset &asset : state.project()->assets())
        assetPaths.append(asset.path);
    QVERIFY2(assetPaths.contains(redCopy) && assetPaths.contains(blueCopy), qPrintable(assetPaths.join(u',')));
    for (const QString &path : std::as_const(assetPaths))
        QVERIFY2(!path.startsWith(QFileInfo(cache).absolutePath()), qPrintable(path));
    QFile::remove(redCopy);
    QFile::remove(blueCopy);

    const auto textOf = [](const QJsonObject &result) {
        const QJsonArray content = result.value(QStringLiteral("content")).toArray();
        return content.isEmpty() ? QJsonObject()
                                 : QJsonDocument::fromJson(content.first().toObject().value(QStringLiteral("text")).toString().toUtf8()).object();
    };
    const QJsonObject full = dispatcher.capture({{QStringLiteral("at"), 0.5}, {QStringLiteral("full"), true}});
    if (full.value(QStringLiteral("isError")).toBool()
        && textOf(full).value(QStringLiteral("detail")).toString().contains(QStringLiteral("Compositor returned no frame")))
        QSKIP("Compositor could not produce a frame in this environment");
    QVERIFY2(!full.value(QStringLiteral("isError")).toBool(), qPrintable(QJsonDocument(full).toJson()));
    const QString written = textOf(full).value(QStringLiteral("path")).toString();
    QVERIFY2(QFileInfo::exists(written), qPrintable(written));
    QVERIFY2(written.startsWith(cache), qPrintable(written));

    // frames({return:"path"}) goes to the same cache folder.
    const QJsonObject sheet = dispatcher.frames({{QStringLiteral("at"), QJsonArray{0.5}}, {QStringLiteral("return"), QStringLiteral("path")}});
    const QString sheetPath = sheet.value(QStringLiteral("path")).toString().isEmpty()
                                  ? textOf(sheet).value(QStringLiteral("path")).toString()
                                  : sheet.value(QStringLiteral("path")).toString();
    QVERIFY2(sheetPath.startsWith(cache), qPrintable(QJsonDocument(sheet).toJson()));

    QTemporaryDir out;
    QVERIFY(out.isValid());
    const QString chosen = out.filePath(QStringLiteral("look"));
    const QJsonObject atPath = dispatcher.capture({{QStringLiteral("at"), 0.5}, {QStringLiteral("path"), chosen}});
    QVERIFY2(!atPath.value(QStringLiteral("isError")).toBool(), qPrintable(QJsonDocument(atPath).toJson()));
    QCOMPARE(textOf(atPath).value(QStringLiteral("path")).toString(), chosen + QStringLiteral(".png"));
    QVERIFY(QFileInfo::exists(chosen + QStringLiteral(".png")));

    // An existing file is not replaced unless asked; a symlink never is.
    QCOMPARE(dispatcher.capture({{QStringLiteral("path"), chosen + QStringLiteral(".png")}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("exists"));
    QVERIFY(QFile::setPermissions(chosen + QStringLiteral(".png"),
                                  QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser
                                      | QFileDevice::WriteUser | QFileDevice::ReadGroup | QFileDevice::ReadOther));
    QVERIFY(!dispatcher.capture({{QStringLiteral("path"), chosen + QStringLiteral(".png")}, {QStringLiteral("overwrite"), true}})
                 .value(QStringLiteral("isError")).toBool());
    // The replaced file keeps its permissions (the temp file it is written through is 0600).
    QVERIFY(QFileInfo(chosen + QStringLiteral(".png")).permissions().testFlag(QFileDevice::ReadOther));
    QVERIFY(QDir(out.path()).entryList({QStringLiteral(".capture-*")}, QDir::Files | QDir::Hidden).isEmpty());
    const QString victim = out.filePath(QStringLiteral("victim.txt"));
    {
        QFile f(victim);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("keep me");
    }
    const QString link = out.filePath(QStringLiteral("link.png"));
    std::error_code linkError;
    std::filesystem::create_symlink(victim.toStdString(), link.toStdString(), linkError);
    if (!linkError) {
        QCOMPARE(dispatcher.capture({{QStringLiteral("path"), link}, {QStringLiteral("overwrite"), true}})
                     .value(QStringLiteral("error")).toString(),
                 QStringLiteral("bad_args"));
        // Below the dispatcher's check (a symlink swapped in while the frame renders): the
        // overwrite replaces the link itself and never writes through it.
        const QJsonObject raced = state.mcp()->captureFrame(0.5, false, false, link, /*overwrite=*/true);
        QVERIFY2(!raced.value(QStringLiteral("isError")).toBool(), qPrintable(QJsonDocument(raced).toJson()));
        QVERIFY(!QFileInfo(link).isSymLink());
        QVERIFY(!QImage(link).isNull());
    } else {
        qWarning("symlinks unavailable here; skipping the symlink checks");
    }
    {
        QFile f(victim);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("keep me"));
    }

    // A path-only capture still shows up in the agent image log.
    const int logged = state.mcp()->imageLog()->rowCount();
    const QJsonObject args{{QStringLiteral("at"), 0.5}, {QStringLiteral("path"), out.filePath(QStringLiteral("logged.png"))}};
    state.mcp()->imageLog()->recordResult(1, QStringLiteral("capture"), args, dispatcher.capture(args));
    QCOMPARE(state.mcp()->imageLog()->rowCount(), logged + 1);

    QCOMPARE(dispatcher.capture({{QStringLiteral("path"), QStringLiteral("relative.png")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(dispatcher.capture({{QStringLiteral("path"), out.filePath(QStringLiteral("missing/dir/x.png"))}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
}

// set_clip_name on a subtitle clip used to be overwritten with "Subtitles (N)" by the next cue edit.
void McpTest::subtitleClipKeepsItsChosenName()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("subs");
    clip.type = drift::ClipType::Subtitle;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcOut = clip.timelineDuration;
    clip.subtitleCues = {drift::SubtitleCue{0, drift::secondsToUs(1.0), QStringLiteral("one"), {}, {}, {}, {}}};
    clip.name = drift::subtitleClipName(clip.subtitleCues);
    state.project()->tracks()[0].clips.append(clip);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject named = dispatcher.applyOne(QStringLiteral("set_clip_name"),
                                                  {{QStringLiteral("clip"), QStringLiteral("subs")},
                                                   {QStringLiteral("name"), QStringLiteral("VO script")}});
    QVERIFY2(named.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(named).toJson()));
    QList<drift::SubtitleCueView> cues{{0.0, 1.0, QStringLiteral("one"), {}, {}, {}, {}}, {1.5, 2.5, QStringLiteral("two"), {}, {}, {}, {}}};
    state.setSubtitleCues(0, 0, cues);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).subtitleCues.size(), 2);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).name, QStringLiteral("VO script"));

    // A chosen name that only looks generated stays too.
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_clip_name"),
                                {{QStringLiteral("clip"), QStringLiteral("subs")},
                                 {QStringLiteral("name"), QStringLiteral("Subtitles (002)")}})
                .value(QStringLiteral("ok")).toBool());
    cues.removeLast();
    state.setSubtitleCues(0, 0, cues);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).name, QStringLiteral("Subtitles (002)"));
}

// set_subtitle_cues used to rebuild cues from start/end/text, dropping words, roles, emoji and style.
void McpTest::setSubtitleCuesKeepsPerWordData()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("subs");
    clip.type = drift::ClipType::Subtitle;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks()[0].clips.append(clip);
    drift::mcp::McpDispatcher dispatcher(&state);

    const auto word = [](double start, double end, const char *text) {
        return QJsonObject{{QStringLiteral("start"), start}, {QStringLiteral("end"), end},
                           {QStringLiteral("text"), QString::fromLatin1(text)}};
    };
    QJsonObject loud = word(0.0, 0.5, "big");
    loud.insert(QStringLiteral("role"), 3);
    loud.insert(QStringLiteral("emoji"), QStringLiteral("x"));
    const QJsonObject cue{{QStringLiteral("start"), 0.0}, {QStringLiteral("end"), 1.0},
                          {QStringLiteral("text"), QStringLiteral("big news")},
                          {QStringLiteral("words"), QJsonArray{loud, word(0.5, 1.0, "news")}},
                          {QStringLiteral("styleId"), QStringLiteral("hormozi")}};
    const QJsonObject first = dispatcher.applyOne(QStringLiteral("set_subtitle_cues"),
                                                  {{QStringLiteral("clip"), QStringLiteral("subs")},
                                                   {QStringLiteral("cues"), QJsonArray{cue}}});
    QVERIFY2(first.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(first).toJson()));
    const auto cuesNow = [&]() { return state.project()->tracks().at(0).clips.at(0).subtitleCues; };
    QCOMPARE(cuesNow().size(), 1);
    QCOMPARE(cuesNow().at(0).words.size(), 2);
    QCOMPARE(cuesNow().at(0).words.at(0).role, 3);
    QCOMPARE(cuesNow().at(0).words.at(0).emoji, QStringLiteral("x"));
    QCOMPARE(cuesNow().at(0).styleId, QStringLiteral("hormozi"));

    const QJsonObject textOnly{{QStringLiteral("start"), 0.0}, {QStringLiteral("end"), 1.0},
                               {QStringLiteral("text"), QStringLiteral("big breaking news")}};
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_subtitle_cues"),
                                {{QStringLiteral("clip"), QStringLiteral("subs")},
                                 {QStringLiteral("cues"), QJsonArray{textOnly}}})
                .value(QStringLiteral("ok")).toBool());
    const drift::SubtitleCue edited = cuesNow().at(0);
    QCOMPARE(edited.words.size(), 3);
    QCOMPARE(edited.words.at(0).text, QStringLiteral("big"));
    QCOMPARE(edited.words.at(0).endUs, drift::secondsToUs(0.5));
    QCOMPARE(edited.words.at(0).role, 3);
    QCOMPARE(edited.words.at(2).text, QStringLiteral("news"));
    QCOMPARE(edited.words.at(2).endUs, drift::secondsToUs(1.0));
    QCOMPARE(edited.styleId, QStringLiteral("hormozi"));
}

void McpTest::subtitleWordTools()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("subs");
    clip.type = drift::ClipType::Subtitle;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcOut = clip.timelineDuration;
    clip.subtitleCues = {drift::SubtitleCue{0, drift::secondsToUs(2.0), QStringLiteral("big breaking news"), {}, {}, {}, {}}};
    state.project()->tracks()[0].clips.append(clip);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto cues = [&]() { return state.project()->tracks().at(0).clips.at(0).subtitleCues; };
    const auto run = [&](const char *tool, QJsonObject args) {
        args.insert(QStringLiteral("clip"), QStringLiteral("subs"));
        return dispatcher.applyOne(QString::fromLatin1(tool), args).value(QStringLiteral("ok")).toBool();
    };

    QVERIFY(run("set_subtitle_word", {{QStringLiteral("cue"), 0}, {QStringLiteral("word"), 1},
                                      {QStringLiteral("role"), 3}, {QStringLiteral("emoji"), QStringLiteral("X")}}));
    QCOMPARE(cues().at(0).words.size(), 3);
    QCOMPARE(cues().at(0).words.at(1).role, 3);
    QVERIFY(cues().at(0).words.at(1).locked);
    QVERIFY(!run("set_subtitle_word", {{QStringLiteral("cue"), 0}, {QStringLiteral("word"), 7}, {QStringLiteral("role"), 3}}));

    QVERIFY(run("split_subtitle_cue", {{QStringLiteral("cue"), 0}, {QStringLiteral("word"), 1}}));
    QCOMPARE(cues().size(), 2);
    QCOMPARE(cues().at(1).text, QStringLiteral("breaking news"));
    QCOMPARE(cues().at(1).words.at(0).role, 3);
    QVERIFY(run("merge_subtitle_cues", {{QStringLiteral("cue"), 0}}));
    QCOMPARE(cues().size(), 1);
    QCOMPARE(cues().at(0).text, QStringLiteral("big breaking news"));
    QVERIFY(!run("merge_subtitle_cues", {{QStringLiteral("cue"), 0}}));
}

// A subtitle clip with a chosen name is split like any other clip: the new piece gets the next
// " (N)". One whose name is generated keeps naming each half from its own cues.
void McpTest::splittingANamedSubtitleClipNumbersThePieces()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    const auto subtitleClip = [](const QString &id) {
        drift::Clip clip;
        clip.id = id;
        clip.type = drift::ClipType::Subtitle;
        clip.timelineDuration = drift::secondsToUs(4.0);
        clip.srcOut = clip.timelineDuration;
        clip.subtitleCues = {drift::SubtitleCue{0, drift::secondsToUs(1.0), QStringLiteral("one"), {}, {}, {}, {}},
                             drift::SubtitleCue{drift::secondsToUs(2.5), drift::secondsToUs(3.5),
                                                QStringLiteral("two"), {}, {}, {}, {}}};
        clip.name = drift::subtitleClipName(clip.subtitleCues);
        return clip;
    };
    drift::Clip named = subtitleClip(QStringLiteral("named"));
    named.name = QStringLiteral("VO script");
    state.project()->tracks()[0].clips.append(named);

    state.splitClipAt(0, 0, 2.0);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).name, QStringLiteral("VO script"));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).name, QStringLiteral("VO script (2)"));

    // Generated: each half is named from the cues it keeps, never with a piece number.
    state.project()->tracks()[0].clips.clear();
    state.project()->tracks()[0].clips.append(subtitleClip(QStringLiteral("generated")));
    state.splitClipAt(0, 0, 2.0);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 2);
    for (const drift::Clip &half : state.project()->tracks().at(0).clips) {
        QVERIFY2(drift::isGeneratedSubtitleClipName(half.name), qPrintable(half.name));
        QVERIFY2(!half.name.endsWith(QStringLiteral(" (2)")), qPrintable(half.name));
    }
}

void McpTest::insertClipRipplesTheTrack()
{
    AssetLibrary library;
    AppController state(&library);
    drift::MediaAsset media;
    media.name = QStringLiteral("shot.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(10.0);
    state.project()->addAsset(media);
    library.syncToProject();
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto insert = [&](QJsonObject args) {
        args.insert(QStringLiteral("asset"), 0);
        return dispatcher.applyOne(QStringLiteral("insert_clip"), args);
    };

    // Three 2 s clips laid end to end.
    QJsonObject first = insert({{QStringLiteral("at"), 0.0}, {QStringLiteral("out"), 2.0}});
    QVERIFY2(first.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(first).toJson()));
    const QString a = first.value(QStringLiteral("id")).toString();
    const int track = first.value(QStringLiteral("track")).toInt();
    const QString b = insert({{QStringLiteral("after"), a}, {QStringLiteral("in"), 2.0}, {QStringLiteral("out"), 4.0}})
                          .value(QStringLiteral("id")).toString();
    const QString c = insert({{QStringLiteral("after"), b}, {QStringLiteral("in"), 4.0}, {QStringLiteral("out"), 6.0}})
                          .value(QStringLiteral("id")).toString();
    QVERIFY(!b.isEmpty() && !c.isEmpty());
    const int steps = state.undoHistory().size();

    // A 1.5 s clip before b pushes b and c right; the reply says where they went.
    const QJsonObject mid = insert({{QStringLiteral("before"), b}, {QStringLiteral("in"), 7.0}, {QStringLiteral("out"), 8.5}});
    QVERIFY2(mid.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(mid).toJson()));
    QCOMPARE(mid.value(QStringLiteral("start")).toDouble(), 2.0);
    QCOMPARE(mid.value(QStringLiteral("dur")).toDouble(), 1.5);
    QCOMPARE(mid.value(QStringLiteral("in")).toDouble(), 7.0);
    QCOMPARE(mid.value(QStringLiteral("moved")).toArray().size(), 2);
    const auto startOf = [&](const QString &id) {
        const QPair<int, int> loc = state.mcp()->locateClip(id);
        return drift::usToSeconds(state.project()->tracks().at(loc.first).clips.at(loc.second).timelineStart);
    };
    QCOMPARE(startOf(a), 0.0);
    QCOMPARE(startOf(b), 3.5);
    QCOMPARE(startOf(c), 5.5);
    QCOMPARE(state.undoHistory().size(), steps + 1); // one step for the insert and the ripple

    // Inside a clip is refused with ripple; no room is refused without it.
    QCOMPARE(insert({{QStringLiteral("at"), 1.0}, {QStringLiteral("out"), 1.0}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(insert({{QStringLiteral("at"), 3.5}, {QStringLiteral("out"), 1.0}, {QStringLiteral("ripple"), false}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    // Without ripple into a gap that fits.
    QVERIFY(insert({{QStringLiteral("at"), 9.0}, {QStringLiteral("out"), 1.0}, {QStringLiteral("ripple"), false}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(startOf(c), 5.5);
    QVERIFY(!insert({{QStringLiteral("at"), 1.0}, {QStringLiteral("before"), a}}).value(QStringLiteral("ok")).toBool());

    // Undo takes the insert and its ripple back together.
    state.undo();
    state.undo();
    QCOMPARE(startOf(b), 2.0);
    QCOMPARE(startOf(c), 4.0);
    QCOMPARE(state.project()->tracks().at(track).clips.size(), 3);

    // A range past the media is refused, not clamped; codes match the other ops.
    QCOMPARE(insert({{QStringLiteral("after"), c}, {QStringLiteral("in"), 9.0}, {QStringLiteral("out"), 12.0}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(insert({{QStringLiteral("after"), c}, {QStringLiteral("in"), 10.0}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(insert({{QStringLiteral("at"), 0.0}, {QStringLiteral("track"), 42}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("type_mismatch"));

    // A transition on the cut the clip goes into is removed, and the reply says so.
    {
        const QPair<int, int> locB = state.mcp()->locateClip(b);
        state.addTransition(locB.first, locB.second, QStringLiteral("crossfade"), 0.5);
        QCOMPARE(state.project()->tracks().at(track).transitions.size(), 1);
        const QJsonObject cut = insert({{QStringLiteral("after"), b}, {QStringLiteral("out"), 1.0}});
        QVERIFY2(cut.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(cut).toJson()));
        QCOMPARE(cut.value(QStringLiteral("removed_transitions")).toArray().size(), 1);
        QVERIFY(state.project()->tracks().at(track).transitions.isEmpty());
        state.undo();
        QCOMPARE(state.project()->tracks().at(track).transitions.size(), 1);
        state.redo(); // the redone insert has no transition on its cut either
        QVERIFY(state.project()->tracks().at(track).transitions.isEmpty());
        state.undo();
    }
    QCOMPARE(insert({{QStringLiteral("after"), c}, {QStringLiteral("out"), -2.0}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    // Linked audio on another track: b gets an audio partner, and an unrelated clip sits right
    // after it on that track. Inserting before b moves both, so A/V stays in sync and nothing
    // lands on the clip that would otherwise have stayed.
    {
        drift::Track audioTrack{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        const QPair<int, int> locB = state.mcp()->locateClip(b);
        drift::Clip &video = state.project()->tracks()[locB.first].clips[locB.second];
        video.linkId = QStringLiteral("b-link");
        drift::Clip partner = video;
        partner.id = QStringLiteral("b-audio");
        partner.type = drift::ClipType::Audio;
        drift::Clip follower = partner;
        follower.id = QStringLiteral("music");
        follower.linkId.clear();
        follower.timelineStart = video.timelineEnd();
        audioTrack.clips = {partner, follower};
        state.project()->tracks().append(audioTrack);
        const int audio = int(state.project()->tracks().size()) - 1;
        const QJsonObject withAudio = insert({{QStringLiteral("before"), b}, {QStringLiteral("out"), 1.0}});
        QVERIFY2(withAudio.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(withAudio).toJson()));
        QCOMPARE(startOf(b), 3.0);
        QCOMPARE(startOf(QStringLiteral("b-audio")), 3.0);
        QCOMPARE(startOf(QStringLiteral("music")), 5.0);
        state.undo();

        // An earlier clip pulled along by a loose partner that moves would land on the new clip:
        // refused. a gets a loose partner after the point; inserting at a's end moves the partner,
        // and a with it, onto the new clip's place.
        {
            // Located again after the insert: a refused one restores the project, which frees the
            // clips any earlier reference pointed into.
            const auto clipA = [&]() -> drift::Clip & {
                const QPair<int, int> loc = state.mcp()->locateClip(a);
                return state.project()->tracks()[loc.first].clips[loc.second];
            };
            clipA().linkId = QStringLiteral("a-loose");
            clipA().linkLoose = true;
            drift::Clip partnerA = clipA();
            partnerA.id = QStringLiteral("a-audio");
            partnerA.type = drift::ClipType::Audio;
            partnerA.timelineStart = drift::secondsToUs(8.0);
            state.project()->tracks()[audio].clips.append(partnerA);
            const QJsonObject pulled = insert({{QStringLiteral("at"), 2.0}, {QStringLiteral("out"), 1.0}});
            QCOMPARE(pulled.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
            QCOMPARE(startOf(a), 0.0);
            QCOMPARE(startOf(b), 2.0);
            state.project()->tracks()[audio].clips.removeLast();
            clipA().linkId.clear();
            clipA().linkLoose = false;
        }

        // A locked track the ripple would change refuses the insert.
        state.project()->tracks()[audio].locked = true;
        QCOMPARE(insert({{QStringLiteral("before"), b}, {QStringLiteral("out"), 1.0}}).value(QStringLiteral("error")).toString(),
                 QStringLiteral("bad_args"));
        QCOMPARE(startOf(b), 2.0);
        state.project()->tracks().removeLast();
        state.project()->tracks()[locB.first].clips[locB.second].linkId.clear();
    }

    // A bin trim is the default range; an explicit one wins over it, and the ripple makes room
    // for exactly the clip that lands.
    QVERIFY(library.setAssetTrim(0, drift::secondsToUs(1.0), drift::secondsToUs(5.0)));
    const QJsonObject trimmed = insert({{QStringLiteral("after"), a}});
    QVERIFY2(trimmed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(trimmed).toJson()));
    QCOMPARE(trimmed.value(QStringLiteral("in")).toDouble(), 1.0);
    QCOMPARE(trimmed.value(QStringLiteral("out")).toDouble(), 5.0);
    QCOMPARE(startOf(b), 6.0);
    state.undo();
    const QJsonObject explicitRange = insert({{QStringLiteral("after"), a}, {QStringLiteral("in"), 6.0}, {QStringLiteral("out"), 7.0}});
    QCOMPARE(explicitRange.value(QStringLiteral("in")).toDouble(), 6.0);
    QCOMPARE(explicitRange.value(QStringLiteral("dur")).toDouble(), 1.0);
    QCOMPARE(startOf(b), 3.0);
}

void McpTest::deleteClipsClosesTheSpace()
{
    AssetLibrary library;
    AppController state(&library);
    drift::MediaAsset media;
    media.name = QStringLiteral("shot.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(10.0);
    state.project()->addAsset(media);
    library.syncToProject();
    drift::mcp::McpDispatcher dispatcher(&state);
    QStringList ids;
    for (int i = 0; i < 4; ++i) {
        QJsonObject args{{QStringLiteral("asset"), 0}, {QStringLiteral("in"), i * 2.0}, {QStringLiteral("out"), i * 2.0 + 2.0}};
        if (ids.isEmpty())
            args.insert(QStringLiteral("at"), 0.0);
        else
            args.insert(QStringLiteral("after"), ids.last());
        ids.append(dispatcher.applyOne(QStringLiteral("insert_clip"), args).value(QStringLiteral("id")).toString());
    }
    QVERIFY(!state.rippleEnabled()); // the op ripples whatever the project setting
    QVERIFY(dispatcher.applyOne(QStringLiteral("add_effect"),
                                {{QStringLiteral("clip"), ids.at(1)}, {QStringLiteral("effect"), QStringLiteral("adjust.contrast")}})
                .value(QStringLiteral("ok")).toBool());
    const auto startOf = [&](const QString &id) {
        const QPair<int, int> loc = state.mcp()->locateClip(id);
        return loc.first < 0 ? -1.0 : drift::usToSeconds(state.project()->tracks().at(loc.first).clips.at(loc.second).timelineStart);
    };
    int adjustments = 0;
    for (const drift::Track &t : state.project()->tracks())
        adjustments += t.isAdjustment() ? int(t.clips.size()) : 0;
    QCOMPARE(adjustments, 1);

    // A locked lane holding the clip's effect refuses the delete, even without ripple.
    for (drift::Track &t : state.project()->tracks())
        if (t.isAdjustment())
            t.locked = true;
    QCOMPARE(dispatcher.applyOne(QStringLiteral("delete_clips"),
                                 {{QStringLiteral("clips"), QJsonArray{ids.at(1)}}, {QStringLiteral("ripple"), false}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(startOf(ids.at(1)), 2.0);
    for (drift::Track &t : state.project()->tracks())
        t.locked = false;

    // An unknown id deletes nothing.
    const QJsonObject unknown = dispatcher.applyOne(QStringLiteral("delete_clips"),
                                                    {{QStringLiteral("clips"), QJsonArray{ids.at(1), QStringLiteral("nope")}}});
    QCOMPARE(unknown.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QCOMPARE(startOf(ids.at(1)), 2.0);

    const int steps = state.undoHistory().size();
    const QJsonObject removed = dispatcher.applyOne(QStringLiteral("delete_clips"),
                                                    {{QStringLiteral("clips"), QJsonArray{ids.at(1), ids.at(2)}}});
    QVERIFY2(removed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(removed).toJson()));
    QCOMPARE(startOf(ids.at(1)), -1.0);
    QCOMPARE(startOf(ids.at(2)), -1.0);
    QCOMPARE(startOf(ids.at(0)), 0.0);
    QCOMPARE(startOf(ids.at(3)), 2.0); // closed up over both
    QCOMPARE(removed.value(QStringLiteral("moved")).toArray().size(), 1);
    QCOMPARE(removed.value(QStringLiteral("moved")).toArray().at(0).toObject().value(QStringLiteral("start")).toDouble(), 2.0);
    QVERIFY(removed.value(QStringLiteral("removed")).toArray().size() >= 3); // the clips and the grade
    adjustments = 0;
    for (const drift::Track &t : state.project()->tracks())
        adjustments += t.isAdjustment() ? int(t.clips.size()) : 0;
    QCOMPARE(adjustments, 0);
    QCOMPARE(state.undoHistory().size(), steps + 1);
    state.undo();
    QCOMPARE(startOf(ids.at(3)), 6.0);

    QCOMPARE(dispatcher.applyOne(QStringLiteral("delete_clips"), {{QStringLiteral("clips"), QJsonArray{ids.at(1), QString()}}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    // Linked audio: ids[1] and ids[3] get audio partners on another track. Deleting ids[1] clears
    // its range on both tracks; the following pair moves back once (2 s), not once per track.
    {
        drift::Track audioTrack{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        for (const int i : {1, 3}) {
            const QPair<int, int> loc = state.mcp()->locateClip(ids.at(i));
            drift::Clip &video = state.project()->tracks()[loc.first].clips[loc.second];
            video.linkId = QStringLiteral("link-%1").arg(i);
            drift::Clip audio = video;
            audio.id = QStringLiteral("audio-%1").arg(i);
            audio.type = drift::ClipType::Audio;
            audioTrack.clips.append(audio);
        }
        state.project()->tracks().append(audioTrack);
        const QJsonObject pair = dispatcher.applyOne(QStringLiteral("delete_clips"), {{QStringLiteral("clips"), QJsonArray{ids.at(1)}}});
        QVERIFY2(pair.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(pair).toJson()));
        QCOMPARE(startOf(QStringLiteral("audio-1")), -1.0);
        QCOMPARE(startOf(ids.at(2)), 2.0);
        QCOMPARE(startOf(ids.at(3)), 4.0);
        QCOMPARE(startOf(QStringLiteral("audio-3")), 4.0);
        state.undo();
        QCOMPARE(startOf(ids.at(3)), 6.0);

        // A clip in the way on a linked track refuses the delete, and nothing changes.
        drift::Track &audio = state.project()->tracks().last();
        drift::Clip inside = audio.clips.first();
        inside.id = QStringLiteral("in-the-way");
        inside.linkId.clear();
        inside.timelineStart = drift::secondsToUs(4.5);
        inside.timelineDuration = drift::secondsToUs(1.0);
        audio.clips.insert(1, inside);
        const QPair<int, int> selected = state.mcp()->locateClip(ids.at(0));
        state.selectClip(selected.first, selected.second);
        const QJsonObject blocked = dispatcher.applyOne(QStringLiteral("delete_clips"), {{QStringLiteral("clips"), QJsonArray{ids.at(2)}}});
        QCOMPARE(state.selectedTrack(), selected.first); // a refused delete leaves the selection alone
        QCOMPARE(state.selectedClip(), selected.second);
        QCOMPARE(blocked.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QVERIFY(blocked.value(QStringLiteral("detail")).toString().contains(QStringLiteral("in-the-way")));
        QCOMPARE(startOf(ids.at(2)), 4.0);
        QCOMPARE(startOf(ids.at(3)), 6.0);
        state.project()->tracks().removeLast();
        for (const int i : {1, 3}) {
            const QPair<int, int> loc = state.mcp()->locateClip(ids.at(i));
            state.project()->tracks()[loc.first].clips[loc.second].linkId.clear();
        }
    }

    // ripple:false leaves the gap.
    QVERIFY(dispatcher.applyOne(QStringLiteral("delete_clips"),
                                {{QStringLiteral("clips"), QJsonArray{ids.at(2)}}, {QStringLiteral("ripple"), false}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(startOf(ids.at(2)), -1.0);
    QCOMPARE(startOf(ids.at(3)), 6.0);
}

// #20: an op that changes the timeline returns the final start/dur/in/out of every clip it moved,
// trimmed or created, ripple followers and split pieces included, so no inspect is needed after.
void McpTest::mutatingOpsReturnFinalGeometry()
{
    AssetLibrary library;
    AppController state(&library);
    drift::MediaAsset media;
    media.name = QStringLiteral("shot.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(10.0);
    state.project()->addAsset(media);
    library.syncToProject();
    drift::mcp::McpDispatcher dispatcher(&state);
    QStringList ids;
    for (int i = 0; i < 4; ++i) {
        QJsonObject args{{QStringLiteral("asset"), 0}, {QStringLiteral("in"), i * 2.0}, {QStringLiteral("out"), i * 2.0 + 2.0}};
        if (ids.isEmpty())
            args.insert(QStringLiteral("at"), 0.0);
        else
            args.insert(QStringLiteral("after"), ids.last());
        ids.append(dispatcher.applyOne(QStringLiteral("insert_clip"), args).value(QStringLiteral("id")).toString());
    }
    const auto rows = [](const QJsonObject &reply) {
        QHash<QString, QJsonObject> out;
        for (const QJsonValue &row : reply.value(QStringLiteral("geometry")).toArray())
            out.insert(row.toObject().value(QStringLiteral("id")).toString(), row.toObject());
        return out;
    };

    // A ripple delete: the clips after it moved; the one before it didn't.
    const QJsonObject deleted = dispatcher.applyOne(
        QStringLiteral("delete_clips"), {{QStringLiteral("clips"), QJsonArray{ids.at(1)}}, {QStringLiteral("ripple"), true}});
    QVERIFY2(deleted.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(deleted).toJson()));
    QHash<QString, QJsonObject> moved = rows(deleted);
    QCOMPARE(moved.size(), 2);
    QCOMPARE(moved.value(ids.at(2)).value(QStringLiteral("start")).toDouble(), 2.0);
    QCOMPARE(moved.value(ids.at(3)).value(QStringLiteral("start")).toDouble(), 4.0);
    QCOMPARE(moved.value(ids.at(3)).value(QStringLiteral("dur")).toDouble(), 2.0);
    QCOMPARE(moved.value(ids.at(3)).value(QStringLiteral("in")).toDouble(), 6.0);
    QCOMPARE(moved.value(ids.at(3)).value(QStringLiteral("out")).toDouble(), 8.0);
    QCOMPARE(moved.value(ids.at(3)).value(QStringLiteral("track")).toInt(), 0);
    QCOMPARE(deleted.value(QStringLiteral("removed_clips")).toArray(), QJsonArray{ids.at(1)});

    // A split: the left piece got shorter, the right one is new.
    const QJsonObject split = dispatcher.applyOne(QStringLiteral("split_clip"),
                                                  {{QStringLiteral("clip"), ids.at(0)}, {QStringLiteral("at"), 0.5}});
    QHash<QString, QJsonObject> pieces = rows(split);
    QCOMPARE(pieces.size(), 2);
    QCOMPARE(pieces.value(ids.at(0)).value(QStringLiteral("dur")).toDouble(), 0.5);
    const QString tail = split.value(QStringLiteral("clips")).toArray().at(1).toString();
    QCOMPARE(pieces.value(tail).value(QStringLiteral("start")).toDouble(), 0.5);
    QCOMPARE(pieces.value(tail).value(QStringLiteral("in")).toDouble(), 0.5);

    // Undo reports what it put back, and the piece it took away.
    const QJsonObject undone = dispatcher.applyOne(QStringLiteral("undo"), {});
    QCOMPARE(rows(undone).value(ids.at(0)).value(QStringLiteral("dur")).toDouble(), 2.0);
    QCOMPARE(undone.value(QStringLiteral("removed_clips")).toArray(), QJsonArray{tail});

    // A track added above shifts every row index below it, but moves no clip: nothing listed.
    const QJsonObject added = dispatcher.applyOne(QStringLiteral("add_track"), {{QStringLiteral("type"), QStringLiteral("video")}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(added).toJson()));
    QVERIFY(!added.contains(QStringLiteral("geometry")));
    QVERIFY(!added.contains(QStringLiteral("removed_clips")));

    // A batch reports once, with the final values; its ops don't.
    const QJsonObject batch = dispatcher.apply(
        {{QStringLiteral("ops"),
          QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("move_clip")},
                                 {QStringLiteral("args"), QJsonObject{{QStringLiteral("clip"), ids.at(3)}, {QStringLiteral("at"), 10.0}}}},
                     QJsonObject{{QStringLiteral("tool"), QStringLiteral("move_clip")},
                                 {QStringLiteral("args"), QJsonObject{{QStringLiteral("clip"), ids.at(3)}, {QStringLiteral("at"), 12.0}}}}}}});
    QVERIFY2(batch.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(batch).toJson()));
    QCOMPARE(rows(batch).size(), 1);
    QCOMPARE(rows(batch).value(ids.at(3)).value(QStringLiteral("start")).toDouble(), 12.0);
    for (const QJsonValue &done : batch.value(QStringLiteral("done")).toArray())
        QVERIFY(!done.toObject().value(QStringLiteral("result")).toObject().contains(QStringLiteral("geometry")));

    // Nothing moved, nothing listed: a read, and an edit that leaves every clip where it was.
    QVERIFY(!dispatcher.inspect({}).contains(QStringLiteral("geometry")));
    const QJsonObject renamed = dispatcher.applyOne(QStringLiteral("set_track"),
                                                    {{QStringLiteral("track"), 0}, {QStringLiteral("muted"), true}});
    QVERIFY2(renamed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(renamed).toJson()));
    QVERIFY(!renamed.contains(QStringLiteral("geometry")));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    // Save As gives the open project a new id, but its clips stay: a batch still reports the move.
    const QJsonObject savedAs = dispatcher.apply(
        {{QStringLiteral("ops"),
          QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("move_clip")},
                                 {QStringLiteral("args"), QJsonObject{{QStringLiteral("clip"), ids.at(3)}, {QStringLiteral("at"), 14.0}}}},
                     QJsonObject{{QStringLiteral("tool"), QStringLiteral("save_project")},
                                 {QStringLiteral("args"), QJsonObject{{QStringLiteral("path"), dir.filePath(QStringLiteral("copy.drift"))},
                                                                      {QStringLiteral("saveAs"), true}}}}}}});
    QVERIFY2(savedAs.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(savedAs).toJson()));
    QCOMPARE(rows(savedAs).value(ids.at(3)).value(QStringLiteral("start")).toDouble(), 14.0);
    // ...and a clip it deleted before the Save As.
    const QJsonObject deletedThenSaved = dispatcher.apply(
        {{QStringLiteral("ops"),
          QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("delete_clips")},
                                 {QStringLiteral("args"), QJsonObject{{QStringLiteral("clips"), QJsonArray{ids.at(2)}},
                                                                      {QStringLiteral("ripple"), false}}}},
                     QJsonObject{{QStringLiteral("tool"), QStringLiteral("save_project")},
                                 {QStringLiteral("args"), QJsonObject{{QStringLiteral("path"), dir.filePath(QStringLiteral("copy2.drift"))},
                                                                      {QStringLiteral("saveAs"), true}}}}}}});
    QVERIFY2(deletedThenSaved.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(deletedThenSaved).toJson()));
    QCOMPARE(deletedThenSaved.value(QStringLiteral("removed_clips")).toArray(), QJsonArray{ids.at(2)});

    // Another project's clips aren't changes to this one: none listed after a load.
    const QString path = dir.filePath(QStringLiteral("geometry.drift"));
    QVERIFY(dispatcher.applyOne(QStringLiteral("save_project"), {{QStringLiteral("path"), path}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("new_project"), {}).value(QStringLiteral("ok")).toBool());
    const QJsonObject loaded = dispatcher.applyOne(QStringLiteral("load_project"), {{QStringLiteral("path"), path}});
    QVERIFY2(loaded.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(loaded).toJson()));
    QVERIFY(!loaded.contains(QStringLiteral("geometry")));
    // Not even a project made from this one (Save As above), which shares its clip ids.
    const QJsonObject loadedCopy = dispatcher.applyOne(QStringLiteral("load_project"),
                                                       {{QStringLiteral("path"), dir.filePath(QStringLiteral("copy.drift"))}});
    QVERIFY2(loadedCopy.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(loadedCopy).toJson()));
    QVERIFY(!loadedCopy.contains(QStringLiteral("geometry")));
    QVERIFY(!loadedCopy.contains(QStringLiteral("removed_clips")));
}

void McpTest::slipClipKeepsPlacement()
{
    AssetLibrary library;
    AppController state(&library);
    drift::MediaAsset media;
    media.id = QStringLiteral("slip-media");
    media.name = QStringLiteral("shot.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(10.0);
    state.project()->addAsset(media);
    drift::MediaAsset shortMedia = media;
    shortMedia.id = QStringLiteral("slip-short");
    shortMedia.name = QStringLiteral("short.wav");
    shortMedia.kind = drift::MediaKind::Audio;
    shortMedia.path = QStringLiteral("/nonexistent/short.wav");
    shortMedia.durationUs = drift::secondsToUs(8.0);
    state.project()->addAsset(shortMedia);
    library.syncToProject();
    drift::mcp::McpDispatcher dispatcher(&state);

    const QString id = dispatcher.applyOne(QStringLiteral("insert_clip"),
                                           {{QStringLiteral("asset"), 0}, {QStringLiteral("in"), 3.0},
                                            {QStringLiteral("out"), 6.0}, {QStringLiteral("at"), 2.0}})
                           .value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());
    const auto clipOf = [&](const QString &clipId) -> const drift::Clip & {
        const QPair<int, int> loc = state.mcp()->locateClip(clipId);
        return state.project()->tracks().at(loc.first).clips.at(loc.second);
    };
    const auto slip = [&](const QJsonObject &args) {
        QJsonObject full = args;
        full.insert(QStringLiteral("clip"), id);
        return dispatcher.applyOne(QStringLiteral("slip_clip"), full);
    };
    const auto errorOf = [](const QJsonObject &r) { return r.value(QStringLiteral("error")).toString(); };
    const auto sec = [](drift::TimeUs us) { return drift::usToSeconds(us); };

    // 1. by.
    int steps = state.undoHistory().size();
    QJsonObject r = slip({{QStringLiteral("by"), 2.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
    QCOMPARE(sec(clipOf(id).srcIn), 5.0);
    QCOMPARE(sec(clipOf(id).srcOut), 8.0);
    QCOMPARE(sec(clipOf(id).timelineStart), 2.0);
    QCOMPARE(sec(clipOf(id).timelineDuration), 3.0);
    QCOMPARE(r.value(QStringLiteral("slipped")).toDouble(), 2.0);
    QCOMPARE(r.value(QStringLiteral("requested")).toDouble(), 2.0);
    QVERIFY(!r.contains(QStringLiteral("reason")));
    QCOMPARE(state.undoHistory().size(), steps + 1);
    bool inGeometry = false;
    for (const QJsonValue &g : r.value(QStringLiteral("geometry")).toArray()) {
        if (g.toObject().value(QStringLiteral("id")).toString() == id)
            inGeometry = g.toObject().value(QStringLiteral("in")).toDouble() == 5.0;
    }
    QVERIFY(inGeometry);

    // 2. in.
    r = slip({{QStringLiteral("in"), 1.0}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(sec(clipOf(id).srcIn), 1.0);
    QCOMPARE(sec(clipOf(id).srcOut), 4.0);

    // 3. Clamped at the media's ends.
    r = slip({{QStringLiteral("by"), 100.0}});
    QCOMPARE(sec(clipOf(id).srcIn), 7.0);
    QCOMPARE(sec(clipOf(id).srcOut), 10.0);
    QCOMPARE(r.value(QStringLiteral("reason")).toString(), QStringLiteral("media_end"));
    QCOMPARE(r.value(QStringLiteral("slipped")).toDouble(), 6.0);
    r = slip({{QStringLiteral("by"), -100.0}});
    QCOMPARE(sec(clipOf(id).srcIn), 0.0);
    QCOMPARE(r.value(QStringLiteral("reason")).toString(), QStringLiteral("media_start"));

    // 4. A no-op, and a slip stopped dead at a limit, add no undo step.
    steps = state.undoHistory().size();
    r = slip({{QStringLiteral("by"), 0.0}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("slipped")).toDouble(), 0.0);
    r = slip({{QStringLiteral("by"), -1.0}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("slipped")).toDouble(), 0.0);
    QCOMPARE(state.undoHistory().size(), steps);

    // 5. Argument errors.
    QCOMPARE(errorOf(slip({{QStringLiteral("by"), 1.0}, {QStringLiteral("in"), 1.0}})), QStringLiteral("bad_args"));
    QCOMPARE(errorOf(slip({})), QStringLiteral("bad_args"));
    QCOMPARE(errorOf(slip({{QStringLiteral("by"), QStringLiteral("2")}})), QStringLiteral("bad_args"));
    const QString text = dispatcher.applyOne(QStringLiteral("add_text"),
                                             {{QStringLiteral("text"), QStringLiteral("t")}, {QStringLiteral("at"), 0.0}})
                             .value(QStringLiteral("id")).toString();
    QCOMPARE(errorOf(dispatcher.applyOne(QStringLiteral("slip_clip"),
                                         {{QStringLiteral("clip"), text}, {QStringLiteral("by"), 1.0}})),
             QStringLiteral("bad_args"));
    const int videoTrack = state.mcp()->locateClip(id).first;
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_track"), {{QStringLiteral("track"), videoTrack}, {QStringLiteral("locked"), true}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(errorOf(slip({{QStringLiteral("by"), 1.0}})), QStringLiteral("bad_args"));
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_track"), {{QStringLiteral("track"), videoTrack}, {QStringLiteral("locked"), false}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(sec(clipOf(id).srcIn), 0.0);
    QVERIFY(slip({{QStringLiteral("in"), 3.0}}).value(QStringLiteral("ok")).toBool());

    // 6. Linked audio slips with the clip; a loose link keeps its own range.
    drift::Track audioTrack{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    {
        const QPair<int, int> loc = state.mcp()->locateClip(id);
        drift::Clip &video = state.project()->tracks()[loc.first].clips[loc.second];
        video.linkId = QStringLiteral("slip-link");
        drift::Clip audio = video;
        audio.id = QStringLiteral("slip-audio");
        audio.type = drift::ClipType::Audio;
        audioTrack.clips.append(audio);
    }
    state.project()->tracks().append(audioTrack);
    r = slip({{QStringLiteral("by"), 1.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
    QCOMPARE(sec(clipOf(id).srcIn), 4.0);
    QCOMPARE(sec(clipOf(QStringLiteral("slip-audio")).srcIn), 4.0);
    QCOMPARE(sec(clipOf(QStringLiteral("slip-audio")).srcOut), 7.0);
    bool audioListed = false;
    for (const QJsonValue &g : r.value(QStringLiteral("geometry")).toArray())
        audioListed = audioListed || g.toObject().value(QStringLiteral("id")).toString() == QStringLiteral("slip-audio");
    QVERIFY(audioListed);

    // 7. The partner's shorter media limits the slip (8 s: its out stops there).
    {
        const QPair<int, int> loc = state.mcp()->locateClip(QStringLiteral("slip-audio"));
        state.project()->tracks()[loc.first].clips[loc.second].assetId = shortMedia.id;
    }
    r = slip({{QStringLiteral("by"), 100.0}});
    QCOMPARE(sec(clipOf(id).srcOut), 8.0);
    QCOMPARE(sec(clipOf(QStringLiteral("slip-audio")).srcOut), 8.0);
    QCOMPARE(r.value(QStringLiteral("reason")).toString(), QStringLiteral("media_end"));

    // 8. Undo puts both back together.
    state.undo();
    QCOMPARE(sec(clipOf(id).srcIn), 4.0);
    QCOMPARE(sec(clipOf(QStringLiteral("slip-audio")).srcIn), 4.0);
    state.undo();
    QCOMPARE(sec(clipOf(id).srcIn), 3.0);
    QCOMPARE(sec(clipOf(id).srcOut), 6.0);
    QCOMPARE(sec(clipOf(QStringLiteral("slip-audio")).srcIn), 3.0);

    // Loose link: the partner keeps its range.
    {
        const QPair<int, int> loc = state.mcp()->locateClip(id);
        state.project()->tracks()[loc.first].clips[loc.second].linkLoose = true;
    }
    QVERIFY(slip({{QStringLiteral("by"), 1.0}}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(sec(clipOf(id).srcIn), 4.0);
    QCOMPARE(sec(clipOf(QStringLiteral("slip-audio")).srcIn), 3.0);
    state.undo();
    {
        const QPair<int, int> loc = state.mcp()->locateClip(id);
        state.project()->tracks()[loc.first].clips[loc.second].linkLoose = false;
    }

    // 10. Source-indexed data and baked keys are reported, not touched.
    {
        const QPair<int, int> loc = state.mcp()->locateClip(id);
        state.project()->tracks()[loc.first].clips[loc.second].faceTrackPath = QStringLiteral("/nonexistent/face.json");
    }
    r = slip({{QStringLiteral("by"), 0.5}});
    QCOMPARE(r.value(QStringLiteral("source_data")).toArray(), QJsonArray{QStringLiteral("face_track")});
    QVERIFY(!r.contains(QStringLiteral("baked_keys")));
    state.undo();

    // 11. A generated caption follows its words; a cue whose words slip out is removed.
    {
        drift::Track subs{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        drift::Clip sub;
        sub.id = QStringLiteral("slip-subs");
        sub.type = drift::ClipType::Subtitle;
        sub.timelineStart = drift::secondsToUs(2.0);
        sub.timelineDuration = drift::secondsToUs(3.0);
        sub.srcOut = sub.timelineDuration;
        sub.subtitleCues = {
            drift::SubtitleCue{0, drift::secondsToUs(1.0), QStringLiteral("gone"), media.id, {}, {}, {}},
            drift::SubtitleCue{drift::secondsToUs(1.0), drift::secondsToUs(2.0), QStringLiteral("kept"), media.id, {}, {}, {}}};
        subs.clips.append(sub);
        state.project()->tracks().append(subs);
    }
    r = slip({{QStringLiteral("by"), 1.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
    QCOMPARE(r.value(QStringLiteral("retimed_subtitles")).toArray(), QJsonArray{QStringLiteral("slip-subs")});
    {
        const drift::Clip &sub = clipOf(QStringLiteral("slip-subs"));
        QCOMPARE(sub.subtitleCues.size(), qsizetype(1));
        QCOMPARE(sub.subtitleCues.first().text, QStringLiteral("kept"));
        // "kept" sat 1 s into the clip (source 4-5); after +1 s of slip its words play at the start.
        QCOMPARE(sec(sub.timelineStart + sub.subtitleCues.first().startUs), 2.0);
        QCOMPARE(sec(sub.timelineStart + sub.subtitleCues.first().endUs), 3.0);
    }
    state.undo();
    QCOMPARE(clipOf(QStringLiteral("slip-subs")).subtitleCues.size(), qsizetype(2));

    // 9. A looped clip shifts its repeat; `in` is refused.
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_clip_loop"), {{QStringLiteral("clip"), id}, {QStringLiteral("loop"), true}})
                .value(QStringLiteral("ok")).toBool());
    r = slip({{QStringLiteral("by"), 0.5}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
    QCOMPARE(r.value(QStringLiteral("loop_offset")).toDouble(), 0.5);
    QCOMPARE(sec(clipOf(id).srcIn), 3.0);
    QCOMPARE(sec(clipOf(id).srcOut), 6.0);
    QCOMPARE(errorOf(slip({{QStringLiteral("in"), 1.0}})), QStringLiteral("bad_args"));
}

void McpTest::slipClipEdgeCases()
{
    AssetLibrary library;
    AppController state(&library);
    drift::MediaAsset media;
    media.id = QStringLiteral("edge-media");
    media.name = QStringLiteral("shot.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(10.0);
    state.project()->addAsset(media);
    drift::MediaAsset audioMedia = media;
    audioMedia.id = QStringLiteral("edge-audio");
    audioMedia.name = QStringLiteral("shot.wav");
    audioMedia.kind = drift::MediaKind::Audio;
    audioMedia.path = QStringLiteral("/nonexistent/shot.wav");
    state.project()->addAsset(audioMedia);
    library.syncToProject();
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto sec = [](drift::TimeUs us) { return drift::usToSeconds(us); };
    const auto clipOf = [&](const QString &clipId) -> const drift::Clip & {
        const QPair<int, int> loc = state.mcp()->locateClip(clipId);
        return state.project()->tracks().at(loc.first).clips.at(loc.second);
    };
    const auto insert = [&](int asset, double in, double out, double at) {
        return dispatcher.applyOne(QStringLiteral("insert_clip"),
                                   {{QStringLiteral("asset"), asset}, {QStringLiteral("in"), in},
                                    {QStringLiteral("out"), out}, {QStringLiteral("at"), at}})
            .value(QStringLiteral("id")).toString();
    };
    // A caption track holding one clip over [start, start + cueSeconds.size() s) with one cue per second.
    const auto addCaption = [&](const QString &capId, const QString &assetId, double start, int cues) {
        drift::Track subs{.id = capId + QStringLiteral("-track"), .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        drift::Clip sub;
        sub.id = capId;
        sub.type = drift::ClipType::Subtitle;
        sub.timelineStart = drift::secondsToUs(start);
        sub.timelineDuration = drift::secondsToUs(double(cues));
        sub.srcOut = sub.timelineDuration;
        for (int i = 0; i < cues; ++i)
            sub.subtitleCues.append(drift::SubtitleCue{drift::secondsToUs(double(i)), drift::secondsToUs(double(i + 1)),
                                                       QStringLiteral("cue%1").arg(i), assetId, {}, {}, {}});
        subs.clips.append(sub);
        state.project()->tracks().append(subs);
    };
    const auto hasClip = [&](const QString &clipId) { return state.mcp()->locateClip(clipId).first >= 0; };
    const auto laneIndex = [&]() {
        for (int t = 0; t < state.project()->tracks().size(); ++t) {
            if (state.project()->tracks().at(t).isAdjustmentLane())
                return t;
        }
        return -1;
    };
    const auto slip = [&](const QString &id, double by) {
        return dispatcher.applyOne(QStringLiteral("slip_clip"), {{QStringLiteral("clip"), id}, {QStringLiteral("by"), by}});
    };

    // 1. Slip by at least the clip's length (and far backwards): captions lose every cue, the
    // emptied caption clip is removed, the reply lists it, undo restores it.
    for (const double by : {4.0, 3.0, -3.0}) {
        state.project()->tracks().clear();
        state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        const QString id = insert(0, 3.0, 6.0, 2.0);
        QVERIFY(!id.isEmpty());
        addCaption(QStringLiteral("far-subs"), media.id, 2.0, 3);
        const int steps = int(state.undoHistory().size());
        const QJsonObject r = slip(id, by);
        QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
        QCOMPARE(r.value(QStringLiteral("retimed_subtitles")).toArray(), QJsonArray{QStringLiteral("far-subs")});
        QVERIFY(!hasClip(QStringLiteral("far-subs")));
        QCOMPARE(int(state.undoHistory().size()), steps + 1);
        state.undo();
        QVERIFY(hasClip(QStringLiteral("far-subs")));
        QCOMPARE(clipOf(QStringLiteral("far-subs")).subtitleCues.size(), qsizetype(3));
        QCOMPARE(sec(clipOf(id).srcIn), 3.0);
    }

    // 2. Rounding: by 4.35 lands on exactly 7.35 s, not 7.349999.
    {
        state.project()->tracks().clear();
        state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        const QString id = insert(0, 1.0, 2.0, 0.0);
        QVERIFY(slip(id, 4.35).value(QStringLiteral("ok")).toBool());
        QCOMPARE(clipOf(id).srcIn, qRound64(5.35 * 1e6));
    }

    // 3. A looped clip slipped by exactly its range is a no-op: no undo step.
    {
        state.project()->tracks().clear();
        state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        const QString id = insert(0, 3.0, 6.0, 0.0);
        QVERIFY(dispatcher.applyOne(QStringLiteral("set_clip_loop"), {{QStringLiteral("clip"), id}, {QStringLiteral("loop"), true}})
                    .value(QStringLiteral("ok")).toBool());
        const int steps = int(state.undoHistory().size());
        const QString hash = state.project()->contentHash();
        const QJsonObject r = slip(id, 3.0);
        QVERIFY(r.value(QStringLiteral("ok")).toBool());
        QCOMPARE(int(state.undoHistory().size()), steps);
        QCOMPARE(state.project()->contentHash(), hash);
        QVERIFY(slip(id, 6.0).value(QStringLiteral("ok")).toBool());
        QCOMPARE(int(state.undoHistory().size()), steps);
    }

    // 4. A caption spanning two clips of the same media: slipping one moves only its words.
    {
        state.project()->tracks().clear();
        state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        const QString a = insert(0, 0.0, 2.0, 0.0);
        const QString b = insert(0, 4.0, 6.0, 2.0);
        addCaption(QStringLiteral("span-subs"), media.id, 0.0, 4);
        QVERIFY(slip(b, 1.0).value(QStringLiteral("ok")).toBool());
        {
            const drift::Clip &sub = clipOf(QStringLiteral("span-subs"));
            // b's words (cues 2 and 3, source 4-5 and 5-6) now sit at source 5-7: cue2 is gone, cue3 plays
            // at the start of b (2-3 s); a's cues stay put.
            QCOMPARE(sub.subtitleCues.size(), qsizetype(3));
            QCOMPARE(sec(sub.timelineStart), 0.0);
            QCOMPARE(sec(sub.timelineEnd()), 3.0);
            const double starts[] = {0.0, 1.0, 2.0};
            for (int i = 0; i < 3; ++i) {
                QCOMPARE(sec(sub.timelineStart + sub.subtitleCues.at(i).startUs), starts[i]);
                QCOMPARE(sec(sub.timelineStart + sub.subtitleCues.at(i).endUs), starts[i] + 1.0);
            }
            QCOMPARE(sub.subtitleCues.at(2).text, QStringLiteral("cue3"));
            QCOMPARE(sec(clipOf(a).srcIn), 0.0);
        }
        state.undo();
        QCOMPARE(clipOf(QStringLiteral("span-subs")).subtitleCues.size(), qsizetype(4));
        // A far slip of b loses all of its words; only a's remain and the caption shrinks to them.
        QVERIFY(slip(b, 4.0).value(QStringLiteral("ok")).toBool());
        {
            const drift::Clip &sub = clipOf(QStringLiteral("span-subs"));
            QCOMPARE(sub.subtitleCues.size(), qsizetype(2));
            QCOMPARE(sec(sub.timelineStart), 0.0);
            QCOMPARE(sec(sub.timelineEnd()), 2.0);
            QCOMPARE(sub.subtitleCues.at(1).text, QStringLiteral("cue1"));
        }
        state.undo();
        QCOMPARE(clipOf(QStringLiteral("span-subs")).subtitleCues.size(), qsizetype(4));
    }

    // 5. A composite slips its nested window.
    {
        state.project()->tracks().clear();
        state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        const QString inner = insert(0, 0.0, 10.0, 0.0);
        QVERIFY(dispatcher.applyOne(QStringLiteral("select_clips"), {{QStringLiteral("clips"), QJsonArray{inner}}})
                    .value(QStringLiteral("ok")).toBool());
        const QJsonObject made = dispatcher.applyOne(QStringLiteral("make_composite"), {});
        QVERIFY2(made.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(made).toJson()));
        struct { QString id; } comp{made.value(QStringLiteral("clip")).toString()};
        QVERIFY(hasClip(comp.id));
        QVERIFY2(dispatcher.applyOne(QStringLiteral("set_trim"), {{QStringLiteral("clip"), comp.id}, {QStringLiteral("in"), 3.0},
                                                                  {QStringLiteral("out"), 6.0}})
                     .value(QStringLiteral("ok")).toBool(), "trim composite");
        QJsonObject r = slip(comp.id, 2.0);
        QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
        QCOMPARE(sec(clipOf(comp.id).srcIn), 5.0);
        r = slip(comp.id, 100.0);
        QCOMPARE(sec(clipOf(comp.id).srcOut), 10.0);
        QCOMPARE(r.value(QStringLiteral("reason")).toString(), QStringLiteral("media_end"));
    }

    // 6. Speed retimes captions too (same helper): doubling the speed halves a cue.
    {
        state.project()->tracks().clear();
        state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        const QString id = insert(0, 3.0, 6.0, 2.0);
        addCaption(QStringLiteral("speed-subs"), media.id, 2.0, 3);
        const QJsonObject r = dispatcher.applyOne(QStringLiteral("set_clip_speed"),
                                                  {{QStringLiteral("clip"), id}, {QStringLiteral("speed"), 2.0}});
        QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
        const drift::Clip &sub = clipOf(QStringLiteral("speed-subs"));
        QVERIFY(!sub.subtitleCues.isEmpty());
        QCOMPARE(sec(sub.subtitleCues.first().endUs - sub.subtitleCues.first().startUs), 0.5);
    }

    // 7. Atomic batch: a failing second op rolls the slip back, captions included.
    {
        state.project()->tracks().clear();
        state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        const QString id = insert(0, 3.0, 6.0, 2.0);
        addCaption(QStringLiteral("atomic-subs"), media.id, 2.0, 3);
        const int steps = int(state.undoHistory().size());
        const QJsonObject reply = dispatcher.apply(
            {{QStringLiteral("atomic"), true},
             {QStringLiteral("ops"),
              QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("slip_clip")},
                                     {QStringLiteral("args"), QJsonObject{{QStringLiteral("clip"), id}, {QStringLiteral("by"), 4.0}}}},
                         QJsonObject{{QStringLiteral("tool"), QStringLiteral("slip_clip")},
                                     {QStringLiteral("args"), QJsonObject{{QStringLiteral("clip"), QStringLiteral("no-such")}, {QStringLiteral("by"), 1.0}}}}}}});
        QCOMPARE(reply.value(QStringLiteral("ok")).toBool(), false);
        QCOMPARE(reply.value(QStringLiteral("rolled_back")).toBool(), true);
        QVERIFY2(hasClip(QStringLiteral("atomic-subs")), "caption restored");
        QCOMPARE(clipOf(QStringLiteral("atomic-subs")).subtitleCues.size(), qsizetype(3));
        QCOMPARE(sec(clipOf(id).srcIn), 3.0);
        QCOMPARE(clipOf(QStringLiteral("atomic-subs")).subtitleCues.first().startUs, 0);
        QCOMPARE(int(state.undoHistory().size()), steps);
    }

    // 8. A partial slip that drops the caption's only cue removes the emptied caption clip (and the
    // effect pinned to it), though the caption's own span did not collapse.
    {
        state.project()->tracks().clear();
        state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        const QString id = insert(0, 3.0, 6.0, 2.0);
        addCaption(QStringLiteral("partial-subs"), media.id, 2.0, 1);
        {
            drift::Clip &cap = state.project()->tracks()[1].clips[0];
            cap.timelineDuration = drift::secondsToUs(3.0);
            cap.srcOut = cap.timelineDuration;
        }
        drift::Track adj{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        drift::Clip pinned;
        pinned.id = QStringLiteral("partial-pinned");
        pinned.type = drift::ClipType::Adjustment;
        pinned.linkedClipId = QStringLiteral("partial-subs");
        pinned.timelineStart = drift::secondsToUs(2.0);
        pinned.timelineDuration = drift::secondsToUs(3.0);
        adj.clips.append(pinned);
        state.project()->ensureTrackIds();
        adj.adjustmentScope = drift::AdjustmentScope::ParentTrack;
        adj.parentTrackId = state.project()->tracks().at(0).id;
        state.project()->tracks().append(adj);
        state.project()->ensureTrackIds();
        const int trackCount = int(state.project()->tracks().size());
        const int steps = int(state.undoHistory().size());
        // The lane this removal empties goes with it.
        const QJsonObject r = slip(id, 1.0);
        QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
        QCOMPARE(r.value(QStringLiteral("retimed_subtitles")).toArray(), QJsonArray{QStringLiteral("partial-subs")});
        QVERIFY(!hasClip(QStringLiteral("partial-subs")));
        QVERIFY(!hasClip(QStringLiteral("partial-pinned")));
        QCOMPARE(int(state.project()->tracks().size()), trackCount - 1);
        QCOMPARE(int(state.undoHistory().size()), steps + 1);
        state.undo();
        QVERIFY(hasClip(QStringLiteral("partial-subs")));
        QVERIFY(hasClip(QStringLiteral("partial-pinned")));
        QCOMPARE(int(state.project()->tracks().size()), trackCount);
        QCOMPARE(sec(clipOf(QStringLiteral("partial-subs")).timelineEnd()), 5.0);

        // A free adjustment clip sharing the lane keeps it, and a selection on that clip stays.
        {
            drift::Clip freeAdj;
            freeAdj.id = QStringLiteral("partial-free");
            freeAdj.type = drift::ClipType::Adjustment;
            freeAdj.timelineStart = drift::secondsToUs(8.0);
            freeAdj.timelineDuration = drift::secondsToUs(1.0);
            QVERIFY2(laneIndex() >= 0, "lane after undo");
            state.project()->tracks()[laneIndex()].clips.append(freeAdj);
        }
        {
            // Pinned clip first, free clip second, on the lane.
            const int lane = laneIndex();
            QVERIFY(lane >= 0);
            QCOMPARE(state.project()->tracks().at(lane).clips.size(), qsizetype(2));
            state.selectClip(lane, 1);
        }
        const QJsonObject r2 = slip(id, 1.0);
        QVERIFY2(r2.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r2).toJson()));
        QVERIFY(!hasClip(QStringLiteral("partial-pinned")));
        QCOMPARE(int(state.project()->tracks().size()), trackCount);
        // (Normalization may re-id the hand-built clip; it is the lane's only clip now.)
        QCOMPARE(state.selectedTrack(), laneIndex());
        QCOMPARE(state.project()->tracks().at(laneIndex()).clips.size(), qsizetype(1));
        QCOMPARE(state.selectedClip(), 0);
        QCOMPARE(int(state.selection().size()), 1);
        state.undo();
    }

    // 8b. A lock on a track the slip would change refuses the whole slip: an error, no undo step,
    // nothing changed, the selection where it was.
    for (const bool lockLane : {false, true}) {
        state.project()->tracks().clear();
        state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        const QString id = insert(0, 3.0, 6.0, 2.0);
        addCaption(QStringLiteral("lock-subs"), media.id, 2.0, 1);
        {
            drift::Clip &cap = state.project()->tracks()[1].clips[0];
            cap.timelineDuration = drift::secondsToUs(3.0);
            cap.srcOut = cap.timelineDuration;
        }
        state.project()->ensureTrackIds();
        drift::Track adj{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        adj.adjustmentScope = drift::AdjustmentScope::ParentTrack;
        adj.parentTrackId = state.project()->tracks().at(0).id;
        drift::Clip pinned;
        pinned.id = QStringLiteral("lock-pinned");
        pinned.type = drift::ClipType::Adjustment;
        pinned.linkedClipId = QStringLiteral("lock-subs");
        pinned.timelineStart = drift::secondsToUs(2.0);
        pinned.timelineDuration = drift::secondsToUs(3.0);
        adj.clips.append(pinned);
        state.project()->tracks().append(adj);
        state.project()->ensureTrackIds();
        const int lockedIndex = lockLane ? 2 : 1;
        state.project()->tracks()[lockedIndex].locked = true;
        {
            const QPair<int, int> loc = state.mcp()->locateClip(id);
            state.selectClip(loc.first, loc.second);
        }
        const QJsonObject projectBefore = state.project()->toJson(false);
        const int steps = int(state.undoHistory().size());
        const bool dirtyBefore = state.projectFile()->hasUnsavedChanges();
        const QJsonObject r = slip(id, 1.0);
        QCOMPARE(state.projectFile()->hasUnsavedChanges(), dirtyBefore);
        QCOMPARE(r.value(QStringLiteral("ok")).toBool(), false);
        QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QCOMPARE(r.value(QStringLiteral("detail")).toString(), QStringLiteral("Track %1 is locked").arg(lockedIndex));
        QCOMPARE(int(state.undoHistory().size()), steps);
        QCOMPARE(state.project()->toJson(false), projectBefore);
        QCOMPARE(sec(clipOf(id).srcIn), 3.0);
        QCOMPARE(sec(clipOf(id).srcOut), 6.0);
        QCOMPARE(clipOf(QStringLiteral("lock-subs")).subtitleCues.size(), qsizetype(1));
        QVERIFY(hasClip(QStringLiteral("lock-pinned")));
        QVERIFY(state.selectedTrack() >= 0 && state.selectedClip() >= 0);
        QCOMPARE(state.project()->tracks().at(state.selectedTrack()).clips.at(state.selectedClip()).id, id);
    }

    // 9. Removing a caption clip keeps the selection on the same clips (it is index based).
    for (const int selected : {0, 1, 2}) {
        state.project()->tracks().clear();
        state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        const QString id = insert(0, 3.0, 6.0, 2.0);
        addCaption(QStringLiteral("sel0"), media.id, 2.0, 1); // C0: its only cue slips out
        {
            drift::Clip &c0 = state.project()->tracks()[1].clips[0];
            c0.timelineDuration = drift::secondsToUs(3.0);
            c0.srcOut = c0.timelineDuration;
            drift::Clip c1 = c0;
            c1.id = QStringLiteral("sel1");
            c1.timelineStart = drift::secondsToUs(6.0);
            c1.subtitleCues.clear();
            drift::Clip c2 = c1;
            c2.id = QStringLiteral("sel2");
            c2.timelineStart = drift::secondsToUs(10.0);
            state.project()->tracks()[1].clips.append(c1);
            state.project()->tracks()[1].clips.append(c2);
        }
        state.selectClip(1, selected);
        QVERIFY(slip(id, 1.0).value(QStringLiteral("ok")).toBool());
        QVERIFY(!hasClip(QStringLiteral("sel0")));
        if (selected == 0) {
            // The removed clip just leaves the selection; nothing else gets selected in its place.
            const int t = state.selectedTrack();
            const int c = state.selectedClip();
            const bool onClip = t >= 0 && c >= 0 && t < state.project()->tracks().size()
                                && c < state.project()->tracks().at(t).clips.size();
            QVERIFY2(!onClip, "selection left on a clip after its removal");
        } else {
            const QString want = selected == 1 ? QStringLiteral("sel1") : QStringLiteral("sel2");
            QVERIFY(state.selectedTrack() >= 0 && state.selectedClip() >= 0);
            QCOMPARE(state.project()->tracks().at(state.selectedTrack()).clips.at(state.selectedClip()).id, want);
        }
    }
}

void McpTest::rippleTrimMovesTheRest()
{
    AssetLibrary library;
    AppController state(&library);
    drift::MediaAsset media;
    media.name = QStringLiteral("shot.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(10.0);
    state.project()->addAsset(media);
    library.syncToProject();
    drift::mcp::McpDispatcher dispatcher(&state);
    QStringList ids;
    for (int i = 0; i < 3; ++i) {
        QJsonObject args{{QStringLiteral("asset"), 0}, {QStringLiteral("in"), i * 2.0}, {QStringLiteral("out"), i * 2.0 + 2.0}};
        if (ids.isEmpty())
            args.insert(QStringLiteral("at"), 0.0);
        else
            args.insert(QStringLiteral("after"), ids.last());
        ids.append(dispatcher.applyOne(QStringLiteral("insert_clip"), args).value(QStringLiteral("id")).toString());
    }
    const auto startOf = [&](const QString &id) {
        const QPair<int, int> loc = state.mcp()->locateClip(id);
        return drift::usToSeconds(state.project()->tracks().at(loc.first).clips.at(loc.second).timelineStart);
    };
    const auto trim = [&](double in, double out, bool ripple) {
        return dispatcher.applyOne(QStringLiteral("set_trim"),
                                   {{QStringLiteral("clip"), ids.at(1)}, {QStringLiteral("in"), in},
                                    {QStringLiteral("out"), out}, {QStringLiteral("ripple"), ripple}});
    };
    const int steps = state.undoHistory().size();

    // Lengthen the middle clip by 1 s: the last one moves right by 1 s, in one step.
    QJsonObject longer = trim(2.0, 5.0, true);
    QVERIFY2(longer.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(longer).toJson()));
    QCOMPARE(longer.value(QStringLiteral("dur")).toDouble(), 3.0);
    QCOMPARE(startOf(ids.at(2)), 5.0);
    QCOMPARE(longer.value(QStringLiteral("moved")).toArray().size(), 1);
    QCOMPARE(state.undoHistory().size(), steps + 1);

    // Shorten it to 1 s: the last one closes up.
    QVERIFY(trim(2.0, 3.0, true).value(QStringLiteral("ok")).toBool());
    QCOMPARE(startOf(ids.at(2)), 3.0);
    QCOMPARE(startOf(ids.at(0)), 0.0);

    // Without ripple nothing else moves (the old behaviour).
    QVERIFY(trim(2.0, 3.5, false).value(QStringLiteral("ok")).toBool());
    QCOMPARE(startOf(ids.at(2)), 3.0);

    state.undo();
    state.undo();
    state.undo();
    QCOMPARE(startOf(ids.at(2)), 4.0);

    // Linked audio: the middle clip's partner takes the same trim, and the last clip's partner
    // moves with it. A clip in the space a shorter trim gives up refuses it.
    drift::Track audioTrack{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    for (const int i : {1, 2}) {
        const QPair<int, int> loc = state.mcp()->locateClip(ids.at(i));
        drift::Clip &video = state.project()->tracks()[loc.first].clips[loc.second];
        video.linkId = QStringLiteral("link-%1").arg(i);
        drift::Clip audio = video;
        audio.id = QStringLiteral("audio-%1").arg(i);
        audio.type = drift::ClipType::Audio;
        audioTrack.clips.append(audio);
    }
    state.project()->tracks().append(audioTrack);
    QVERIFY(trim(2.0, 5.0, true).value(QStringLiteral("ok")).toBool());
    const auto durOf = [&](const QString &id) {
        const QPair<int, int> loc = state.mcp()->locateClip(id);
        return drift::usToSeconds(state.project()->tracks().at(loc.first).clips.at(loc.second).timelineDuration);
    };
    QCOMPARE(durOf(QStringLiteral("audio-1")), 3.0);
    QCOMPARE(startOf(ids.at(2)), 5.0);
    QCOMPARE(startOf(QStringLiteral("audio-2")), 5.0);

    drift::Clip inside = state.project()->tracks().last().clips.first();
    inside.id = QStringLiteral("in-the-way");
    inside.linkId.clear();
    inside.timelineStart = drift::secondsToUs(4.5);
    inside.timelineDuration = drift::secondsToUs(0.5);
    state.project()->tracks().last().clips.removeFirst();
    state.project()->tracks().last().clips.insert(0, inside);
    const QJsonObject blocked = trim(2.0, 3.0, true);
    QCOMPARE(blocked.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(startOf(ids.at(2)), 5.0);
    QCOMPARE(durOf(ids.at(1)), 3.0);

    // A loose partner keeps its own length, so a shorter trim that would close the following clip
    // onto it is refused rather than overlap.
    {
        // The clip in the way makes room for a loose partner of the middle clip.
        const QPair<int, int> loc = state.mcp()->locateClip(ids.at(1));
        drift::Clip &video = state.project()->tracks()[loc.first].clips[loc.second];
        video.linkLoose = true;
        drift::Clip partner = video;
        partner.id = QStringLiteral("audio-1");
        partner.type = drift::ClipType::Audio;
        state.project()->tracks().last().clips.removeFirst();
        state.project()->tracks().last().clips.insert(0, partner);
    }
    // A free adjustment clip: its locked track refuses the trim; unlocked, the trim leaves the
    // other adjustments alone (an adjustment track never ripples).
    {
        drift::Track lane{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        drift::Clip adj;
        adj.id = QStringLiteral("free-grade");
        adj.type = drift::ClipType::Adjustment;
        adj.timelineDuration = drift::secondsToUs(2.0);
        adj.srcOut = adj.timelineDuration;
        drift::Clip later = adj;
        later.id = QStringLiteral("later-grade");
        later.timelineStart = drift::secondsToUs(5.0);
        lane.clips = {adj, later};
        lane.locked = true;
        state.project()->tracks().append(lane);
        // By track and index: the lane was added outside an edit, so ids are not indexed yet.
        const int laneIndex = int(state.project()->tracks().size()) - 1;
        const auto trimAdj = [&](double out) {
            return dispatcher.applyOne(QStringLiteral("set_trim"),
                                       {{QStringLiteral("track"), laneIndex}, {QStringLiteral("index"), 0},
                                        {QStringLiteral("in"), 0.0}, {QStringLiteral("out"), out},
                                        {QStringLiteral("ripple"), true}});
        };
        QCOMPARE(trimAdj(3.0).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        state.project()->tracks().last().locked = false;
        const QJsonObject trimmedAdj = trimAdj(3.0);
        QVERIFY2(trimmedAdj.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(trimmedAdj).toJson()));
        double laterStart = -1;
        for (const drift::Clip &clip : state.project()->tracks().at(laneIndex).clips)
            if (clip.id == QLatin1String("later-grade"))
                laterStart = drift::usToSeconds(clip.timelineStart);
        QCOMPARE(laterStart, 5.0);
        state.project()->tracks().removeLast();
    }

    const QJsonObject loose = trim(2.0, 3.0, true);
    QCOMPARE(loose.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(durOf(ids.at(1)), 3.0);
    QCOMPARE(startOf(QStringLiteral("audio-2")), 5.0);
}

void McpTest::closeGapsClosesEveryHole()
{
    AssetLibrary library;
    AppController state(&library);
    drift::MediaAsset media;
    media.name = QStringLiteral("shot.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(10.0);
    state.project()->addAsset(media);
    library.syncToProject();
    drift::mcp::McpDispatcher dispatcher(&state);
    // Clips at [1,2), [3,4), [6,7): gaps [0,1), [2,3), [4,6).
    QStringList ids;
    for (const double at : {1.0, 3.0, 6.0}) {
        const QJsonObject placed = dispatcher.applyOne(
            QStringLiteral("insert_clip"),
            {{QStringLiteral("asset"), 0}, {QStringLiteral("at"), at}, {QStringLiteral("out"), 1.0}, {QStringLiteral("ripple"), false}});
        QVERIFY2(placed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(placed).toJson()));
        ids.append(placed.value(QStringLiteral("id")).toString());
    }
    const int track = state.mcp()->locateClip(ids.at(0)).first;
    const auto startOf = [&](const QString &id) {
        const QPair<int, int> loc = state.mcp()->locateClip(id);
        return drift::usToSeconds(state.project()->tracks().at(loc.first).clips.at(loc.second).timelineStart);
    };
    const auto closeGaps = [&](QJsonObject args) {
        args.insert(QStringLiteral("track"), track);
        return dispatcher.applyOne(QStringLiteral("close_gaps"), args);
    };

    // Only the gaps within [2, 6].
    const QJsonObject ranged = closeGaps({{QStringLiteral("from"), 2.0}, {QStringLiteral("to"), 6.0}});
    QVERIFY2(ranged.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(ranged).toJson()));
    QCOMPARE(ranged.value(QStringLiteral("closed")).toArray().size(), 2);
    QCOMPARE(startOf(ids.at(0)), 1.0);
    QCOMPARE(startOf(ids.at(1)), 2.0);
    QCOMPARE(startOf(ids.at(2)), 3.0);
    state.undo(); // one step
    QCOMPARE(startOf(ids.at(2)), 6.0);

    // All of them, the leading one included.
    const QJsonObject all = closeGaps({});
    QCOMPARE(all.value(QStringLiteral("closed")).toArray().size(), 3);
    QCOMPARE(startOf(ids.at(0)), 0.0);
    QCOMPARE(startOf(ids.at(1)), 1.0);
    QCOMPARE(startOf(ids.at(2)), 2.0);
    QCOMPARE(all.value(QStringLiteral("moved")).toArray().size(), 3);
    state.undo();

    // The first and last clips linked on the same track: closing a later gap would drag the first
    // clip with it (across 0, or leaving the hole open), so those gaps are skipped with it as
    // blocker; the leading gap still closes.
    {
        const auto setLink = [&](const QString &id, const QString &link) {
            const QPair<int, int> loc = state.mcp()->locateClip(id);
            state.project()->tracks()[loc.first].clips[loc.second].linkId = link;
        };
        setLink(ids.at(0), QStringLiteral("same-track"));
        setLink(ids.at(2), QStringLiteral("same-track"));
        const QJsonObject linked = closeGaps({});
        QVERIFY2(linked.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(linked).toJson()));
        QCOMPARE(linked.value(QStringLiteral("closed")).toArray().size(), 1);
        const QJsonArray skipped = linked.value(QStringLiteral("skipped")).toArray();
        QCOMPARE(skipped.size(), 2);
        for (const QJsonValue &gap : skipped)
            QCOMPARE(gap.toObject().value(QStringLiteral("blocker")).toString(), ids.at(0));
        QCOMPARE(startOf(ids.at(0)), 0.0);
        QCOMPARE(startOf(ids.at(1)), 2.0);
        QCOMPARE(startOf(ids.at(2)), 5.0);
        state.undo();
        setLink(ids.at(0), QString());
        setLink(ids.at(2), QString());
        QCOMPARE(startOf(ids.at(0)), 1.0);
    }

    // A clip on a linked track sitting in a gap: that gap stays open, the others close.
    {
        drift::Track audioTrack{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        const QPair<int, int> loc = state.mcp()->locateClip(ids.at(2));
        drift::Clip &video = state.project()->tracks()[loc.first].clips[loc.second];
        video.linkId = QStringLiteral("link");
        drift::Clip partner = video;
        partner.id = QStringLiteral("partner");
        partner.type = drift::ClipType::Audio;
        drift::Clip inTheWay = partner;
        inTheWay.id = QStringLiteral("in-the-way");
        inTheWay.linkId.clear();
        inTheWay.timelineStart = drift::secondsToUs(4.5);
        inTheWay.timelineDuration = drift::secondsToUs(0.5);
        audioTrack.clips = {inTheWay, partner};
        state.project()->tracks().append(audioTrack);
        const QJsonObject partly = closeGaps({});
        QVERIFY2(partly.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(partly).toJson()));
        QCOMPARE(partly.value(QStringLiteral("skipped")).toArray().size(), 1);
        QCOMPARE(partly.value(QStringLiteral("skipped")).toArray().at(0).toObject().value(QStringLiteral("blocker")).toString(),
                 QStringLiteral("in-the-way"));
        QCOMPARE(partly.value(QStringLiteral("closed")).toArray().size(), 2);
        QCOMPARE(startOf(ids.at(0)), 0.0);
        QCOMPARE(startOf(ids.at(1)), 1.0);
    }

    QCOMPARE(dispatcher.applyOne(QStringLiteral("close_gaps"), {{QStringLiteral("track"), 42}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QCOMPARE(closeGaps({{QStringLiteral("from"), 3.0}, {QStringLiteral("to"), 2.0}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    // An adjustment track is refused rather than reported closed with nothing moved.
    {
        drift::Track adjustment{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        drift::Clip grade;
        grade.id = QStringLiteral("free-grade");
        grade.type = drift::ClipType::Adjustment;
        grade.timelineStart = drift::secondsToUs(5.0);
        grade.timelineDuration = drift::secondsToUs(1.0);
        adjustment.clips = {grade};
        state.project()->tracks().append(adjustment);
        const QJsonObject refused = dispatcher.applyOne(
            QStringLiteral("close_gaps"), {{QStringLiteral("track"), int(state.project()->tracks().size()) - 1}});
        QCOMPARE(refused.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QCOMPARE(state.project()->tracks().last().clips.first().timelineStart, drift::secondsToUs(5.0));
    }
}

void McpTest::closeGapsHonoursDecimalBounds()
{
    AssetLibrary library;
    AppController state(&library);
    drift::MediaAsset media;
    media.name = QStringLiteral("shot.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(10.0);
    state.project()->addAsset(media);
    library.syncToProject();
    drift::mcp::McpDispatcher dispatcher(&state);
    QStringList ids;
    for (const double at : {1.0, 9.0}) {
        const QJsonObject placed = dispatcher.applyOne(
            QStringLiteral("insert_clip"),
            {{QStringLiteral("asset"), 0}, {QStringLiteral("at"), at}, {QStringLiteral("out"), 1.0}, {QStringLiteral("ripple"), false}});
        QVERIFY2(placed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(placed).toJson()));
        ids.append(placed.value(QStringLiteral("id")).toString());
    }
    const int track = state.mcp()->locateClip(ids.at(0)).first;
    const auto clipAt = [&](const QString &id) -> drift::Clip & {
        const QPair<int, int> loc = state.mcp()->locateClip(id);
        return state.project()->tracks()[loc.first].clips[loc.second];
    };

    // A gap ending at 8.04 s: the "to" bound must reach it.
    clipAt(ids.at(1)).timelineStart = 8'040'000;
    const QJsonObject ranged = dispatcher.applyOne(
        QStringLiteral("close_gaps"),
        {{QStringLiteral("track"), track}, {QStringLiteral("from"), 2.0}, {QStringLiteral("to"), 8.04}});
    QVERIFY2(ranged.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(ranged).toJson()));
    QCOMPARE(ranged.value(QStringLiteral("closed")).toArray().size(), 1);
    QCOMPARE(clipAt(ids.at(1)).timelineStart, drift::TimeUs{2'000'000});
    state.undo();

    // closeGap at a decimal second leaves no 1 us overlap.
    clipAt(ids.at(0)).timelineStart = 7'000'000;
    clipAt(ids.at(0)).timelineDuration = 1'040'000;
    clipAt(ids.at(1)).timelineStart = 10'000'000;
    state.closeGap(track, 8.04);
    QCOMPARE(clipAt(ids.at(1)).timelineStart, drift::TimeUs{8'040'000});

    // The work area lands on the named microsecond.
    const QJsonObject area = dispatcher.applyOne(QStringLiteral("set_work_area"),
                                                 {{QStringLiteral("in"), 8.04}, {QStringLiteral("out"), 9.0}});
    QVERIFY2(area.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(area).toJson()));
    QCOMPARE(state.project()->workAreaInUs(), drift::TimeUs{8'040'000});
}

void McpTest::reorderClipsKeepsTheSpacing()
{
    AssetLibrary library;
    AppController state(&library);
    drift::MediaAsset media;
    media.name = QStringLiteral("shot.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(10.0);
    state.project()->addAsset(media);
    library.syncToProject();
    drift::mcp::McpDispatcher dispatcher(&state);
    // A [0,1), B [1,3), C [3,4).
    QStringList ids;
    for (const auto &[at, out] : {std::pair{0.0, 1.0}, std::pair{1.0, 2.0}, std::pair{3.0, 1.0}}) {
        const QJsonObject placed = dispatcher.applyOne(
            QStringLiteral("insert_clip"),
            {{QStringLiteral("asset"), 0}, {QStringLiteral("at"), at}, {QStringLiteral("out"), out}, {QStringLiteral("ripple"), false}});
        QVERIFY2(placed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(placed).toJson()));
        ids.append(placed.value(QStringLiteral("id")).toString());
    }
    const QString a = ids.at(0), b = ids.at(1), c = ids.at(2);
    const int track = state.mcp()->locateClip(a).first;
    const auto startOf = [&](const QString &id) {
        for (const drift::Track &t : state.project()->tracks())
            for (const drift::Clip &clip : t.clips)
                if (clip.id == id)
                    return drift::usToSeconds(clip.timelineStart);
        return -1.0;
    };
    const auto move = [&](const QString &id, const char *where, const QString &neighbour) {
        return dispatcher.applyOne(QStringLiteral("move_clip"),
                                   {{QStringLiteral("clip"), id}, {QString::fromLatin1(where), neighbour}});
    };
    const auto swap = [&](const QString &x, const QString &y) {
        return dispatcher.applyOne(QStringLiteral("swap_clips"), {{QStringLiteral("a"), x}, {QStringLiteral("b"), y}});
    };

    // A to the end: B and C close up behind it.
    const QJsonObject toEnd = move(a, "after", c);
    QVERIFY2(toEnd.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(toEnd).toJson()));
    QCOMPARE(startOf(b), 0.0);
    QCOMPARE(startOf(c), 2.0);
    QCOMPARE(startOf(a), 3.0);
    QCOMPARE(toEnd.value(QStringLiteral("moved")).toArray().size(), 3);
    state.undo(); // one step
    QCOMPARE(startOf(a), 0.0);
    QCOMPARE(startOf(b), 1.0);
    QCOMPARE(startOf(c), 3.0);

    // C to the front: A and B make room.
    QVERIFY(move(c, "before", a).value(QStringLiteral("ok")).toBool());
    QCOMPARE(startOf(c), 0.0);
    QCOMPARE(startOf(a), 1.0);
    QCOMPARE(startOf(b), 2.0);
    state.undo();

    // Swaps: equal lengths across B, and unequal neighbours.
    QVERIFY(swap(c, a).value(QStringLiteral("ok")).toBool());
    QCOMPARE(startOf(c), 0.0);
    QCOMPARE(startOf(b), 1.0);
    QCOMPARE(startOf(a), 3.0);
    state.undo();
    QVERIFY(swap(a, b).value(QStringLiteral("ok")).toBool());
    QCOMPARE(startOf(b), 0.0);
    QCOMPARE(startOf(a), 2.0);
    QCOMPARE(startOf(c), 3.0);
    state.undo();

    // Bad arguments change nothing.
    QCOMPARE(move(b, "after", b).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(move(b, "after", QStringLiteral("nope")).value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("move_clip"),
                                 {{QStringLiteral("clip"), a}, {QStringLiteral("at"), 5.0}, {QStringLiteral("after"), c}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(swap(a, a).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(startOf(a), 0.0);

    // Into the middle; the reply carries the final starts.
    const QJsonObject middle = move(a, "after", b);
    QVERIFY2(middle.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(middle).toJson()));
    QCOMPARE(startOf(b), 0.0);
    QCOMPARE(startOf(a), 2.0);
    QCOMPARE(startOf(c), 3.0);
    QHash<QString, double> reported;
    for (const QJsonValue &m : middle.value(QStringLiteral("moved")).toArray())
        reported.insert(m.toObject().value(QStringLiteral("id")).toString(), m.toObject().value(QStringLiteral("start")).toDouble());
    QCOMPARE(reported.size(), 2);
    QCOMPARE(reported.value(a), 2.0);
    QCOMPARE(reported.value(b), 0.0);
    state.undo();

    // Already in place: ok, nothing moves, no undo step.
    const QJsonObject inPlace = move(b, "after", a);
    QVERIFY(inPlace.value(QStringLiteral("ok")).toBool());
    QVERIFY(inPlace.value(QStringLiteral("moved")).toArray().isEmpty());
    QCOMPARE(startOf(b), 1.0);

    // A gap between the clips moves with the block.
    state.project()->tracks()[track].clips[state.mcp()->locateClip(c).second].timelineStart = drift::secondsToUs(5.0);
    QVERIFY(move(a, "after", c).value(QStringLiteral("ok")).toBool());
    QCOMPARE(startOf(b), 0.0);
    QCOMPARE(startOf(c), 4.0);
    QCOMPARE(startOf(a), 5.0);
    state.undo();
    state.project()->tracks()[track].clips[state.mcp()->locateClip(c).second].timelineStart = drift::secondsToUs(3.0);

    // Two clips linked to each other can't be ordered against each other.
    {
        const auto setLink = [&](const QString &id, const QString &link) {
            state.project()->tracks()[track].clips[state.mcp()->locateClip(id).second].linkId = link;
        };
        setLink(a, QStringLiteral("a-c"));
        setLink(c, QStringLiteral("a-c"));
        QCOMPARE(move(a, "after", c).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QCOMPARE(swap(a, c).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QCOMPARE(startOf(a), 0.0);
        QCOMPARE(startOf(c), 3.0);
        setLink(a, QString());
        setLink(c, QString());
    }

    // Adjustment clips follow what they apply to: refused rather than half moved.
    {
        drift::Track adjustment{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        for (const auto &[id, at] : {std::pair{"adj-1", 0.0}, std::pair{"adj-2", 1.0}}) {
            drift::Clip grade;
            grade.id = QString::fromLatin1(id);
            grade.type = drift::ClipType::Adjustment;
            grade.timelineStart = drift::secondsToUs(at);
            grade.timelineDuration = drift::secondsToUs(1.0);
            adjustment.clips.append(grade);
        }
        state.project()->tracks().append(adjustment);
        // Straight to the controller: the MCP id lookup doesn't know clips added to the project directly.
        QCOMPARE(state.moveClipNextTo(QStringLiteral("adj-1"), QStringLiteral("adj-2"), true).errorCode,
                 QStringLiteral("bad_args"));
        QCOMPARE(state.swapClips(QStringLiteral("adj-1"), QStringLiteral("adj-2")).errorCode, QStringLiteral("bad_args"));
        QCOMPARE(startOf(QStringLiteral("adj-2")), 1.0);
        state.project()->tracks().removeLast();
    }

    // A's linked audio goes with it; a clip on the audio track between moves with B and C.
    {
        drift::Track audioTrack{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        drift::Clip &video = state.project()->tracks()[track].clips[state.mcp()->locateClip(a).second];
        video.linkId = QStringLiteral("a-link");
        drift::Clip partner = video;
        partner.id = QStringLiteral("a-audio");
        partner.type = drift::ClipType::Audio;
        drift::Clip under = partner;
        under.id = QStringLiteral("under-c");
        under.linkId.clear();
        under.timelineStart = drift::secondsToUs(3.0);
        audioTrack.clips = {partner, under};
        state.project()->tracks().append(audioTrack);
        QVERIFY(move(a, "after", c).value(QStringLiteral("ok")).toBool());
        QCOMPARE(startOf(a), 3.0);
        QCOMPARE(startOf(QStringLiteral("a-audio")), 3.0);
        QCOMPARE(startOf(QStringLiteral("under-c")), 2.0);
        state.undo();

        // A locked linked track refuses it.
        state.project()->tracks().last().locked = true;
        QCOMPARE(move(a, "after", c).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QCOMPARE(startOf(a), 0.0);
        state.project()->tracks().last().locked = false;

        // A clip on the audio track that would be landed on refuses it too.
        state.project()->tracks().last().clips.last().timelineStart = drift::secondsToUs(3.5);
        const QJsonObject blocked = move(a, "after", c);
        QCOMPARE(blocked.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QCOMPARE(startOf(a), 0.0);
        QCOMPARE(startOf(QStringLiteral("a-audio")), 0.0);
    }
}

void McpTest::replaceClipKeepsTheSlot()
{
    AssetLibrary library;
    AppController state(&library);
    for (const auto &[name, seconds] : {std::pair{"shot.mp4", 10.0}, std::pair{"other.mp4", 6.0}}) {
        drift::MediaAsset media;
        media.name = QString::fromLatin1(name);
        media.kind = drift::MediaKind::Video;
        media.path = QStringLiteral("/nonexistent/") + media.name;
        media.durationUs = drift::secondsToUs(seconds);
        state.project()->addAsset(media);
    }
    library.syncToProject();
    drift::mcp::McpDispatcher dispatcher(&state);
    // A [0,2), B [2,3), both from shot.mp4.
    QStringList ids;
    for (const auto &[at, out] : {std::pair{0.0, 2.0}, std::pair{2.0, 1.0}}) {
        const QJsonObject placed = dispatcher.applyOne(
            QStringLiteral("insert_clip"),
            {{QStringLiteral("asset"), 0}, {QStringLiteral("at"), at}, {QStringLiteral("out"), out}, {QStringLiteral("ripple"), false}});
        QVERIFY2(placed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(placed).toJson()));
        ids.append(placed.value(QStringLiteral("id")).toString());
    }
    const QString a = ids.at(0), b = ids.at(1);
    const int track = state.mcp()->locateClip(a).first;
    const auto clipOf = [&](const QString &id) {
        return state.project()->tracks().at(track).clips.at(state.mcp()->locateClip(id).second);
    };
    const QString otherId = library.assetIdAt(1);
    state.project()->tracks()[track].clips[state.mcp()->locateClip(a).second].name = QStringLiteral("Hero");
    const auto replace = [&](QJsonObject args) {
        args.insert(QStringLiteral("clip"), a);
        if (!args.contains(QStringLiteral("asset")))
            args.insert(QStringLiteral("asset"), 1);
        return dispatcher.applyOne(QStringLiteral("replace_clip"), args);
    };

    // A clip still named after its file keeps that name too (the UI renames it).
    state.project()->tracks()[track].clips[state.mcp()->locateClip(b).second].name = QStringLiteral("shot.mp4");
    QVERIFY(dispatcher.applyOne(QStringLiteral("replace_clip"), {{QStringLiteral("clip"), b}, {QStringLiteral("asset"), 1}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(clipOf(b).name, QStringLiteral("shot.mp4"));
    state.undo();

    // No range: same length, settings kept, nothing moves.
    const QJsonObject same = replace({});
    QVERIFY2(same.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(same).toJson()));
    QCOMPARE(clipOf(a).assetId, otherId);
    QCOMPARE(clipOf(a).name, QStringLiteral("Hero"));
    QCOMPARE(clipOf(a).timelineDuration, drift::secondsToUs(2.0));
    QVERIFY(same.value(QStringLiteral("moved")).toArray().isEmpty());
    state.undo();
    QVERIFY(clipOf(a).assetId != otherId);

    // A longer range ripples B right, in one undo step.
    const QJsonObject longer = replace({{QStringLiteral("in"), 1.0}, {QStringLiteral("out"), 4.0}});
    QVERIFY2(longer.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(longer).toJson()));
    QCOMPARE(clipOf(a).srcIn, drift::secondsToUs(1.0));
    QCOMPARE(clipOf(a).timelineDuration, drift::secondsToUs(3.0));
    QCOMPARE(clipOf(b).timelineStart, drift::secondsToUs(3.0));
    QCOMPARE(longer.value(QStringLiteral("moved")).toArray().size(), 1);
    state.undo();
    QCOMPARE(clipOf(b).timelineStart, drift::secondsToUs(2.0));
    QVERIFY(clipOf(a).assetId != otherId);

    // A shorter one closes up; without ripple it leaves the gap, and a longer one is refused.
    QVERIFY(replace({{QStringLiteral("out"), 1.0}}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(clipOf(b).timelineStart, drift::secondsToUs(1.0));
    state.undo();
    QVERIFY(replace({{QStringLiteral("out"), 1.0}, {QStringLiteral("ripple"), false}}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(clipOf(b).timelineStart, drift::secondsToUs(2.0));
    state.undo();
    QCOMPARE(replace({{QStringLiteral("out"), 4.0}, {QStringLiteral("ripple"), false}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QVERIFY(clipOf(a).assetId != otherId);

    // in alone runs to the media's end; the reply carries the final starts.
    const QJsonObject tail = replace({{QStringLiteral("in"), 3.0}});
    QVERIFY2(tail.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(tail).toJson()));
    QCOMPARE(clipOf(a).timelineDuration, drift::secondsToUs(3.0));
    QCOMPARE(tail.value(QStringLiteral("moved")).toArray().at(0).toObject().value(QStringLiteral("start")).toDouble(), 3.0);
    state.undo();

    // Errors change nothing.
    state.project()->assets()[otherId].durationUs = 0; // not probed yet
    QCOMPARE(replace({{QStringLiteral("out"), 1.0}}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    state.project()->assets()[otherId].durationUs = drift::secondsToUs(6.0);
    QCOMPARE(replace({{QStringLiteral("out"), 7.0}}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(replace({{QStringLiteral("in"), 3.0}, {QStringLiteral("out"), 2.0}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(replace({{QStringLiteral("asset"), 0}}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(replace({{QStringLiteral("asset"), 9}}).value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    state.project()->tracks()[track].locked = true;
    QCOMPARE(replace({}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    state.project()->tracks()[track].locked = false;
    QVERIFY(clipOf(a).assetId != otherId);
    QCOMPARE(clipOf(a).timelineDuration, drift::secondsToUs(2.0));

    // Linked audio: the new file is silent, so the audio keeps its media and the link turns loose;
    // a shorter replacement would close up over that audio, so ripple refuses it.
    {
        drift::Clip &video = state.project()->tracks()[track].clips[state.mcp()->locateClip(a).second];
        video.linkId = QStringLiteral("a-link");
        drift::Clip partner = video;
        partner.id = QStringLiteral("a-audio");
        partner.type = drift::ClipType::Audio;
        const QString oldAsset = partner.assetId;
        drift::Track audioTrack{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        audioTrack.clips = {partner};
        state.project()->tracks().append(audioTrack);
        QVERIFY(replace({}).value(QStringLiteral("ok")).toBool());
        QCOMPARE(clipOf(a).assetId, otherId);
        QVERIFY(clipOf(a).linkLoose);
        QCOMPARE(state.project()->tracks().last().clips.first().assetId, oldAsset);
        QVERIFY(state.project()->tracks().last().clips.first().linkLoose);
        state.undo();
        QVERIFY(!clipOf(a).linkLoose);
        QCOMPARE(replace({{QStringLiteral("out"), 1.0}}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QVERIFY(clipOf(a).assetId != otherId);
    }
}

void McpTest::setSequenceLaysOutTheTrack()
{
    AssetLibrary library;
    AppController state(&library);
    drift::MediaAsset media;
    media.name = QStringLiteral("shot.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(10.0);
    state.project()->addAsset(media);
    library.syncToProject();
    drift::mcp::McpDispatcher dispatcher(&state);
    // A [0,1), B [1,3), C [3,4).
    QStringList ids;
    for (const auto &[at, out] : {std::pair{0.0, 1.0}, std::pair{1.0, 2.0}, std::pair{3.0, 1.0}}) {
        const QJsonObject placed = dispatcher.applyOne(
            QStringLiteral("insert_clip"),
            {{QStringLiteral("asset"), 0}, {QStringLiteral("at"), at}, {QStringLiteral("out"), out}, {QStringLiteral("ripple"), false}});
        QVERIFY2(placed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(placed).toJson()));
        ids.append(placed.value(QStringLiteral("id")).toString());
    }
    const QString a = ids.at(0), b = ids.at(1), c = ids.at(2);
    const int track = state.mcp()->locateClip(a).first;
    const auto find = [&](const QString &id) -> const drift::Clip * {
        for (const drift::Track &t : state.project()->tracks())
            for (const drift::Clip &clip : t.clips)
                if (clip.id == id)
                    return &clip;
        return nullptr;
    };
    const auto sequence = [&](const QJsonArray &clips, QJsonObject extra = {}) {
        extra.insert(QStringLiteral("track"), track);
        extra.insert(QStringLiteral("clips"), clips);
        return dispatcher.applyOne(QStringLiteral("set_sequence"), extra);
    };
    const auto entry = [](const QString &id) { return QJsonObject{{QStringLiteral("clip"), id}}; };

    // C first, a new clip from the asset, then A shortened; B goes.
    const QJsonObject laid = sequence({entry(c),
                                       QJsonObject{{QStringLiteral("asset"), 0}, {QStringLiteral("in"), 5.0},
                                                   {QStringLiteral("out"), 7.0}, {QStringLiteral("name"), QStringLiteral("New")}},
                                       QJsonObject{{QStringLiteral("clip"), a}, {QStringLiteral("out"), 0.5}}});
    QVERIFY2(laid.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(laid).toJson()));
    const QJsonArray order = laid.value(QStringLiteral("clips")).toArray();
    QCOMPARE(order.size(), 3);
    QCOMPARE(order.at(0).toObject().value(QStringLiteral("id")).toString(), c);
    QCOMPARE(order.at(0).toObject().value(QStringLiteral("start")).toDouble(), 0.0);
    QCOMPARE(order.at(1).toObject().value(QStringLiteral("start")).toDouble(), 1.0);
    QCOMPARE(order.at(1).toObject().value(QStringLiteral("dur")).toDouble(), 2.0);
    QCOMPARE(order.at(2).toObject().value(QStringLiteral("id")).toString(), a);
    QCOMPARE(order.at(2).toObject().value(QStringLiteral("start")).toDouble(), 3.0);
    QCOMPARE(order.at(2).toObject().value(QStringLiteral("dur")).toDouble(), 0.5);
    const QString created = laid.value(QStringLiteral("created")).toArray().at(0).toString();
    QCOMPARE(find(created)->name, QStringLiteral("New"));
    QCOMPARE(find(created)->srcIn, drift::secondsToUs(5.0));
    QCOMPARE(laid.value(QStringLiteral("removed")).toArray(), QJsonArray{b});
    QVERIFY(!find(b));
    state.undo(); // one step
    QVERIFY(find(b));
    QVERIFY(!find(created));
    QCOMPARE(find(a)->timelineDuration, drift::secondsToUs(1.0));
    QCOMPARE(find(c)->timelineStart, drift::secondsToUs(3.0));

    // A start offset.
    QVERIFY(sequence({entry(b), entry(a)}, {{QStringLiteral("start"), 2.0}}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(find(b)->timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(find(a)->timelineStart, drift::secondsToUs(4.0));
    state.undo();

    // Refusals change nothing.
    QCOMPARE(sequence({entry(a), entry(a)}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(sequence({entry(QStringLiteral("nope"))}).value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QCOMPARE(sequence({QJsonObject{{QStringLiteral("asset"), 0}, {QStringLiteral("out"), 20.0}}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(sequence({QJsonObject{{QStringLiteral("asset"), 0}, {QStringLiteral("clip"), a}}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    state.project()->tracks()[track].locked = true;
    QCOMPARE(sequence({entry(a)}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    state.project()->tracks()[track].locked = false;
    QVERIFY(find(b));
    QVERIFY(find(c));
    QCOMPARE(find(a)->timelineStart, 0);
    QCOMPARE(sequence({}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(sequence({entry(a)}, {{QStringLiteral("start"), -1.0}}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(sequence({QJsonObject{{QStringLiteral("clip"), a}, {QStringLiteral("out"), 20.0}}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(find(a)->timelineDuration, drift::secondsToUs(1.0));

    // Inside a batch, with nothing deleted: the reply still reads the new layout, new clip included,
    // and the whole batch is one undo step.
    {
        const QJsonObject batch = dispatcher.apply(QJsonObject{
            {QStringLiteral("ops"),
             QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("set_sequence")},
                                    {QStringLiteral("args"),
                                     QJsonObject{{QStringLiteral("track"), track},
                                                 {QStringLiteral("clips"),
                                                  QJsonArray{entry(c), entry(a), entry(b),
                                                             QJsonObject{{QStringLiteral("asset"), 0}, {QStringLiteral("out"), 1.0}}}}}}}}}});
        QVERIFY2(batch.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(batch).toJson()));
        const QJsonObject inner = batch.value(QStringLiteral("done")).toArray().first().toObject().value(QStringLiteral("result")).toObject();
        const QJsonArray rows = inner.value(QStringLiteral("clips")).toArray();
        QCOMPARE(rows.size(), 4);
        QCOMPARE(rows.at(0).toObject().value(QStringLiteral("id")).toString(), c);
        QCOMPARE(rows.at(1).toObject().value(QStringLiteral("start")).toDouble(), 1.0);
        QCOMPARE(rows.at(2).toObject().value(QStringLiteral("start")).toDouble(), 2.0);
        QCOMPARE(rows.at(3).toObject().value(QStringLiteral("start")).toDouble(), 4.0);
        state.undo();
        QCOMPARE(find(c)->timelineStart, drift::secondsToUs(3.0));
        QCOMPARE(state.project()->tracks().at(track).clips.size(), 3);
    }

    // An unlisted clip linked to a listed one would take it along: refused.
    {
        state.project()->tracks()[track].clips[state.mcp()->locateClip(a).second].linkId = QStringLiteral("a-c");
        state.project()->tracks()[track].clips[state.mcp()->locateClip(c).second].linkId = QStringLiteral("a-c");
        QCOMPARE(sequence({entry(a), entry(b)}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QVERIFY(find(c));
        state.project()->tracks()[track].clips[state.mcp()->locateClip(a).second].linkId.clear();
        state.project()->tracks()[track].clips[state.mcp()->locateClip(c).second].linkId.clear();
    }

    // A's linked audio moves with it; a clip on the audio track in its way refuses the layout.
    {
        drift::Clip &video = state.project()->tracks()[track].clips[state.mcp()->locateClip(a).second];
        video.linkId = QStringLiteral("a-link");
        drift::Clip partner = video;
        partner.id = QStringLiteral("a-audio");
        partner.type = drift::ClipType::Audio;
        drift::Track audioTrack{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        audioTrack.clips = {partner};
        state.project()->tracks().append(audioTrack);
        QVERIFY(sequence({entry(b), entry(a)}).value(QStringLiteral("ok")).toBool());
        QCOMPARE(find(a)->timelineStart, drift::secondsToUs(2.0));
        QCOMPARE(find(QStringLiteral("a-audio"))->timelineStart, drift::secondsToUs(2.0));
        QVERIFY(!find(c));
        state.undo();

        drift::Clip blocker = partner;
        blocker.id = QStringLiteral("audio-blocker");
        blocker.linkId.clear();
        blocker.timelineStart = drift::secondsToUs(2.5);
        state.project()->tracks().last().clips.append(blocker);
        QCOMPARE(sequence({entry(b), entry(a)}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QCOMPARE(find(a)->timelineStart, 0);
        QCOMPARE(find(QStringLiteral("a-audio"))->timelineStart, 0);
        QVERIFY(find(c));

        // Same, with an effect on C: deleting C drops its effect lane, which renumbers the audio
        // track; the blocker is still found.
        const int tracksBefore = int(state.project()->tracks().size());
        const QJsonObject graded = dispatcher.applyOne(
            QStringLiteral("add_effect"), {{QStringLiteral("clip"), c}, {QStringLiteral("effect"), QStringLiteral("adjust.contrast")}});
        QVERIFY2(graded.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(graded).toJson()));
        QCOMPARE(int(state.project()->tracks().size()), tracksBefore + 1);
        QCOMPARE(sequence({entry(b), entry(a)}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QCOMPARE(find(QStringLiteral("a-audio"))->timelineStart, 0);
        QVERIFY(find(c));

        // Laying out the audio track itself: dropping C's audio takes C and its effect lane, which
        // moves the audio track up one; the layout still lands on it.
        state.project()->tracks()[track].clips[state.mcp()->locateClip(c).second].linkId = QStringLiteral("c-link");
        drift::Clip cAudio = partner;
        cAudio.id = QStringLiteral("c-audio");
        cAudio.linkId = QStringLiteral("c-link");
        cAudio.timelineStart = drift::secondsToUs(3.0);
        const int audioIndex = int(state.project()->tracks().size()) - 1;
        state.project()->tracks()[audioIndex].clips.append(cAudio);
        const int tracksWithLane = int(state.project()->tracks().size());
        AppController::SequenceEntry first;
        first.clipId = QStringLiteral("a-audio");
        AppController::SequenceEntry second;
        second.clipId = QStringLiteral("audio-blocker");
        const AppController::SequenceResult laidAudio = state.setTrackSequence(audioIndex, {first, second}, 0);
        QVERIFY2(laidAudio.error.isEmpty(), qPrintable(laidAudio.error));
        QCOMPARE(int(state.project()->tracks().size()), tracksWithLane - 1);
        QVERIFY(!find(c));
        QVERIFY(!find(QStringLiteral("c-audio")));
        QCOMPARE(find(QStringLiteral("audio-blocker"))->timelineStart, drift::secondsToUs(1.0));
        QCOMPARE(state.project()->tracks().at(audioIndex - 1).clips.size(), 2);
        state.undo();
        QVERIFY(find(c));
        QCOMPARE(int(state.project()->tracks().size()), tracksWithLane);
    }
}

void McpTest::setClipLoopRepeatsTheRange()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip video;
    video.id = QStringLiteral("clip-video");
    video.type = drift::ClipType::Video;
    video.timelineDuration = drift::secondsToUs(2.0);
    video.srcIn = drift::secondsToUs(1.0);
    video.srcOut = drift::secondsToUs(3.0);
    state.project()->tracks()[0].clips.append(video);
    drift::Clip text;
    text.id = QStringLiteral("clip-text");
    text.type = drift::ClipType::Text;
    text.timelineStart = drift::secondsToUs(20.0);
    text.timelineDuration = drift::secondsToUs(2.0);
    text.srcOut = text.timelineDuration;
    state.project()->tracks()[0].clips.append(text);
    state.project()->ensureTrackIds();
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto clip = [&]() -> const drift::Clip & { return state.project()->tracks().at(0).clips.at(0); };

    const QJsonObject looped = dispatcher.applyOne(
        QStringLiteral("set_clip_loop"), {{QStringLiteral("clip"), QStringLiteral("clip-video")}, {QStringLiteral("loop"), true}});
    QVERIFY2(looped.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(looped).toJson()));
    QVERIFY(clip().loop);

    // Past the end of the range: more passes, same range.
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_duration"),
                                {{QStringLiteral("clip"), QStringLiteral("clip-video")}, {QStringLiteral("duration"), 7.0}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(clip().timelineDuration, drift::secondsToUs(7.0));
    QCOMPARE(clip().srcIn, drift::secondsToUs(1.0));
    QCOMPARE(clip().srcOut, drift::secondsToUs(3.0));
    QCOMPARE(clip().timelineToSourceUs(drift::secondsToUs(5.0)), drift::secondsToUs(2.0));
    QCOMPARE(state.mcp()->compactClip(0, 0).value(QStringLiteral("loop")).toBool(), true);

    // Off cuts it back to one pass.
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_clip_loop"),
                                {{QStringLiteral("clip"), QStringLiteral("clip-video")}, {QStringLiteral("loop"), false}})
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(!clip().loop);
    QCOMPARE(clip().timelineDuration, drift::secondsToUs(2.0));
    state.undo();
    QVERIFY(clip().loop);
    QCOMPARE(clip().timelineDuration, drift::secondsToUs(7.0));

    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_clip_loop"),
                                 {{QStringLiteral("clip"), QStringLiteral("clip-text")}, {QStringLiteral("loop"), true}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
}

void McpTest::setClipPreservePitch()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip video;
    video.id = QStringLiteral("clip-video");
    video.type = drift::ClipType::Video;
    video.timelineDuration = drift::secondsToUs(2.0);
    video.srcOut = video.timelineDuration;
    state.project()->tracks()[0].clips.append(video);
    drift::Clip text;
    text.id = QStringLiteral("clip-text");
    text.type = drift::ClipType::Text;
    text.timelineStart = drift::secondsToUs(5.0);
    text.timelineDuration = drift::secondsToUs(2.0);
    text.srcOut = text.timelineDuration;
    state.project()->tracks()[0].clips.append(text);
    state.project()->ensureTrackIds();
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto clip = [&]() -> const drift::Clip & { return state.project()->tracks().at(0).clips.at(0); };

    QVERIFY(clip().preservePitch);
    QVERIFY(!state.mcp()->compactClip(0, 0).contains(QStringLiteral("preservePitch")));

    const QJsonObject off = dispatcher.applyOne(QStringLiteral("set_clip_preserve_pitch"),
                                                {{QStringLiteral("clip"), QStringLiteral("clip-video")},
                                                 {QStringLiteral("preservePitch"), false}});
    QVERIFY2(off.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(off).toJson()));
    QVERIFY(!clip().preservePitch);
    const QVariantMap compact = state.mcp()->compactClip(0, 0);
    QVERIFY(compact.contains(QStringLiteral("preservePitch")));
    QVERIFY(!compact.value(QStringLiteral("preservePitch")).toBool());

    state.undo();
    QVERIFY(clip().preservePitch);

    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_clip_preserve_pitch"),
                                 {{QStringLiteral("clip"), QStringLiteral("clip-text")},
                                  {QStringLiteral("preservePitch"), false}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_clip_preserve_pitch"),
                                 {{QStringLiteral("clip"), QStringLiteral("clip-video")}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
}

void McpTest::clipLabelsSurviveSplitsAndFind()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    for (int i = 0; i < 2; ++i) {
        drift::Clip clip;
        clip.id = QStringLiteral("clip-%1").arg(i);
        clip.type = drift::ClipType::Text;
        clip.name = i == 0 ? QStringLiteral("33-2 Opening shot") : QStringLiteral("Closing");
        clip.timelineStart = drift::secondsToUs(4.0 * i);
        clip.timelineDuration = drift::secondsToUs(4.0);
        clip.srcOut = clip.timelineDuration;
        state.project()->tracks()[0].clips.append(clip);
    }
    state.project()->ensureTrackIds();
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto find = [&](const QJsonObject &args) {
        const QJsonObject found = dispatcher.applyOne(QStringLiteral("find_clips"), args);
        QStringList ids;
        for (const QJsonValue &clip : found.value(QStringLiteral("clips")).toArray())
            ids.append(clip.toObject().value(QStringLiteral("id")).toString() + QLatin1Char('=')
                       + clip.toObject().value(QStringLiteral("label")).toString());
        return ids;
    };

    const QJsonObject labelled = dispatcher.applyOne(
        QStringLiteral("set_clip_label"), {{QStringLiteral("clip"), QStringLiteral("clip-0")}, {QStringLiteral("label"), QStringLiteral(" intro ")}});
    QVERIFY2(labelled.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(labelled).toJson()));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).label, QStringLiteral("intro"));
    state.undo();
    QVERIFY(state.project()->tracks().at(0).clips.at(0).label.isEmpty());
    state.redo();

    // A rename leaves the label; a split numbers the tail, a duplicate the next copy.
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_clip_name"), {{QStringLiteral("clip"), QStringLiteral("clip-0")}, {QStringLiteral("name"), QStringLiteral("Renamed")}})
                .value(QStringLiteral("ok")).toBool());
    const QJsonObject split = dispatcher.applyOne(QStringLiteral("split_clip"), {{QStringLiteral("clip"), QStringLiteral("clip-0")}, {QStringLiteral("at"), 2.0}});
    QVERIFY2(split.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(split).toJson()));
    const QJsonObject duplicated = dispatcher.applyOne(QStringLiteral("duplicate_clip"), {{QStringLiteral("clip"), QStringLiteral("clip-0")}});
    QVERIFY2(duplicated.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(duplicated).toJson()));
    const QStringList intro = find({{QStringLiteral("label"), QStringLiteral("intro")}});
    QCOMPARE(intro.size(), 3);
    QCOMPARE(intro.first(), QStringLiteral("clip-0=intro"));
    QStringList labels;
    for (const QString &hit : intro)
        labels.append(hit.section(QLatin1Char('='), 1));
    labels.sort();
    QCOMPARE(labels, (QStringList{QStringLiteral("intro"), QStringLiteral("intro.2"), QStringLiteral("intro.3")}));
    QCOMPARE(find({{QStringLiteral("label"), QStringLiteral("intro.2")}}).size(), 1);

    // Other filters, combined with AND.
    QCOMPARE(find({{QStringLiteral("name"), QStringLiteral("closing")}}), QStringList{QStringLiteral("clip-1=")});
    QCOMPARE(find({{QStringLiteral("label"), QStringLiteral("intro")}, {QStringLiteral("name"), QStringLiteral("closing")}}).size(), 0);
    QCOMPARE(find({{QStringLiteral("kind"), QStringLiteral("text")}, {QStringLiteral("track"), 0}}).size(), 4);
    QCOMPARE(dispatcher.applyOne(QStringLiteral("find_clips"), {{QStringLiteral("track"), 7}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));

    // Cleared with an empty label.
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_clip_label"), {{QStringLiteral("clip"), QStringLiteral("clip-1")}, {QStringLiteral("label"), QStringLiteral("x")}})
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_clip_label"), {{QStringLiteral("clip"), QStringLiteral("clip-1")}, {QStringLiteral("label"), QString()}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(find({{QStringLiteral("name"), QStringLiteral("closing")}}), QStringList{QStringLiteral("clip-1=")});
    QCOMPARE(find({{QStringLiteral("label"), QString()}}), QStringList{QStringLiteral("clip-1=")});

    // A trailing dot is dropped (it would read as a number separator).
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_clip_label"), {{QStringLiteral("clip"), QStringLiteral("clip-1")}, {QStringLiteral("label"), QStringLiteral("end.")}})
                 .value(QStringLiteral("label")).toString(),
             QStringLiteral("end"));

    // In a batch, a label set on a new copy stays as given: the batch's closing push doesn't
    // renumber what its ops already settled.
    const int clipsBefore = int(state.project()->tracks().at(0).clips.size());
    state.mcp()->beginBatch();
    state.selectClip(0, 0);
    state.duplicateSelectedClip();
    const int copyIndex = int(state.project()->tracks().at(0).clips.size()) - 1;
    QCOMPARE(copyIndex, clipsBefore);
    QVERIFY(state.project()->tracks().at(0).clips.at(copyIndex).label.startsWith(QStringLiteral("intro.")));
    state.setClipLabel(0, copyIndex, QStringLiteral("intro"));
    state.mcp()->endBatch(QStringLiteral("Copy"), true);
    QCOMPARE(state.project()->tracks().at(0).clips.at(copyIndex).label, QStringLiteral("intro"));
}

void McpTest::inspectFiltersTracksAndFields()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    for (int t = 0; t < 3; ++t) {
        state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
        drift::Clip clip;
        clip.id = QStringLiteral("clip-%1").arg(t);
        clip.type = drift::ClipType::Text;
        clip.name = clip.id;
        clip.timelineDuration = drift::secondsToUs(1.0 + t);
        clip.srcOut = clip.timelineDuration;
        state.project()->tracks()[t].clips.append(clip);
    }
    state.project()->ensureTrackIds();
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject some = dispatcher.inspect({{QStringLiteral("clips"), true},
                                                 {QStringLiteral("tracks"), QJsonArray{0, 2}},
                                                 {QStringLiteral("fields"), QJsonArray{QStringLiteral("duration")}}});
    QVERIFY2(some.value(QStringLiteral("ok")).toBool(true), qPrintable(QJsonDocument(some).toJson()));
    const QJsonArray rows = some.value(QStringLiteral("tracks")).toArray();
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows.at(0).toObject().value(QStringLiteral("i")).toInt(), 0);
    QCOMPARE(rows.at(1).toObject().value(QStringLiteral("i")).toInt(), 2);
    const QJsonObject item = rows.at(1).toObject().value(QStringLiteral("items")).toArray().first().toObject();
    QCOMPARE(item.keys(), (QStringList{QStringLiteral("duration"), QStringLiteral("id")}));
    QCOMPARE(item.value(QStringLiteral("duration")).toDouble(), 3.0);
    QCOMPARE(some.value(QStringLiteral("clips")).toInt(), 3); // the summary still counts every clip

    // Detail rows trim too; the full reply is larger.
    const QJsonObject detail = dispatcher.inspect({{QStringLiteral("clips"), true},
                                                   {QStringLiteral("detail"), true},
                                                   {QStringLiteral("fields"), QJsonArray{QStringLiteral("name")}}});
    const QJsonObject detailItem = detail.value(QStringLiteral("tracks")).toArray().first().toObject()
                                       .value(QStringLiteral("items")).toArray().first().toObject();
    QCOMPARE(detailItem.keys(), (QStringList{QStringLiteral("id"), QStringLiteral("name")}));
    const QJsonObject full = dispatcher.inspect({{QStringLiteral("clips"), true}, {QStringLiteral("detail"), true}});
    QVERIFY(QJsonDocument(full).toJson().size() > QJsonDocument(detail).toJson().size());

    QCOMPARE(dispatcher.inspect({{QStringLiteral("tracks"), QJsonArray{5}}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    // track and tracks together: the union.
    const QJsonObject both = dispatcher.inspect({{QStringLiteral("tracks"), QJsonArray{0}}, {QStringLiteral("track"), 1}});
    QCOMPARE(both.value(QStringLiteral("tracks")).toArray().size(), 2);
    // clip=<uuid> isn't filtered away by a tracks list that leaves its track out.
    const QJsonObject one = dispatcher.inspect({{QStringLiteral("clip"), QStringLiteral("clip-1")},
                                                {QStringLiteral("tracks"), QJsonArray{0}}});
    const QJsonArray oneRows = one.value(QStringLiteral("tracks")).toArray();
    QCOMPARE(oneRows.size(), 1);
    QCOMPARE(oneRows.first().toObject().value(QStringLiteral("i")).toInt(), 1);

    // Over the wire the schema accepts both keys, and checks their item types.
    QJsonObject wire{{QStringLiteral("tracks"), QJsonArray{0}}, {QStringLiteral("fields"), QJsonArray{QStringLiteral("start")}}};
    QVERIFY(checkHomepageArgs(QStringLiteral("inspect"), wire).isEmpty());
    QJsonObject badTracks{{QStringLiteral("tracks"), QJsonArray{QStringLiteral("a")}}};
    QVERIFY(!checkHomepageArgs(QStringLiteral("inspect"), badTracks).isEmpty());
    QJsonObject badFields{{QStringLiteral("fields"), QJsonArray{1}}};
    QVERIFY(!checkHomepageArgs(QStringLiteral("inspect"), badFields).isEmpty());
}

void McpTest::changeFeedListsEditsBySource()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    for (int i = 0; i < 2; ++i) {
        drift::Clip clip;
        clip.id = QStringLiteral("clip-%1").arg(i);
        clip.type = drift::ClipType::Text;
        clip.name = clip.id;
        clip.timelineStart = drift::secondsToUs(4.0 * i);
        clip.timelineDuration = drift::secondsToUs(4.0);
        clip.srcOut = clip.timelineDuration;
        state.project()->tracks()[0].clips.append(clip);
    }
    state.project()->ensureTrackIds();
    drift::mcp::McpDispatcher dispatcher(&state);

    // An edit before the feed starts is not listed.
    state.setClipName(0, 1, QStringLiteral("Before the feed"));
    state.mcp()->beginAgentCall();
    const int start = dispatcher.applyOne(QStringLiteral("changes"), {}).value(QStringLiteral("revision")).toInt();
    QVERIFY(start > 0);
    QVERIFY(dispatcher.applyOne(QStringLiteral("split_clip"), {{QStringLiteral("clip"), QStringLiteral("clip-0")}, {QStringLiteral("at"), 2.0}})
                .value(QStringLiteral("ok")).toBool());
    state.mcp()->endAgentCall();
    // The user renames a clip, then undoes it.
    state.setClipName(0, 1, QStringLiteral("By the user"));
    state.undo();

    const QJsonObject feed = dispatcher.applyOne(QStringLiteral("changes"), {{QStringLiteral("since"), start}});
    QVERIFY2(feed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(feed).toJson()));
    const QJsonArray changes = feed.value(QStringLiteral("changes")).toArray();
    QCOMPARE(changes.size(), 3);
    const QJsonObject split = changes.at(0).toObject();
    QCOMPARE(split.value(QStringLiteral("source")).toString(), QStringLiteral("mcp"));
    QCOMPARE(split.value(QStringLiteral("kind")).toString(), QStringLiteral("edit"));
    QString tail;
    for (const QJsonValue &row : split.value(QStringLiteral("clips")).toArray())
        if (row.toObject().value(QStringLiteral("change")).toString() == QLatin1String("added"))
            tail = row.toObject().value(QStringLiteral("split_from")).toString();
    QCOMPARE(tail, QStringLiteral("clip-0"));
    const QJsonObject rename = changes.at(1).toObject();
    QCOMPARE(rename.value(QStringLiteral("source")).toString(), QStringLiteral("ui"));
    QCOMPARE(rename.value(QStringLiteral("clips")).toArray().first().toObject().value(QStringLiteral("fields")).toArray(),
             QJsonArray{QStringLiteral("name")});
    QCOMPARE(changes.at(2).toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("undo"));
    QCOMPARE(feed.value(QStringLiteral("revision")).toInt(), changes.at(2).toObject().value(QStringLiteral("revision")).toInt());
    QVERIFY(!feed.contains(QStringLiteral("truncated")));
    // The latest revision lists nothing; one before the feed started is marked truncated.
    QVERIFY(dispatcher.applyOne(QStringLiteral("changes"), {{QStringLiteral("since"), feed.value(QStringLiteral("revision")).toInt()}})
                .value(QStringLiteral("changes")).toArray().isEmpty());
    QVERIFY(dispatcher.applyOne(QStringLiteral("changes"), {{QStringLiteral("since"), 0}}).value(QStringLiteral("truncated")).toBool());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("changes"), {{QStringLiteral("since"), start}, {QStringLiteral("limit"), 1}})
                 .value(QStringLiteral("changes")).toArray().size(), 1);

    // A new edit after an undo is an edit, not a redo; a batch is one entry with its own label.
    const int mark = feed.value(QStringLiteral("revision")).toInt();
    state.setClipName(0, 1, QStringLiteral("After the undo"));
    state.mcp()->beginAgentCall();
    const QJsonObject batch = dispatcher.apply(QJsonObject{
        {QStringLiteral("ops"),
         QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("set_clip_name")},
                                {QStringLiteral("args"), QJsonObject{{QStringLiteral("clip"), QStringLiteral("clip-1")},
                                                                     {QStringLiteral("name"), QStringLiteral("One")}}}},
                    QJsonObject{{QStringLiteral("tool"), QStringLiteral("set_clip_name")},
                                {QStringLiteral("args"), QJsonObject{{QStringLiteral("clip"), QStringLiteral("clip-1")},
                                                                     {QStringLiteral("name"), QStringLiteral("Two")}}}}}}});
    QVERIFY2(batch.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(batch).toJson()));
    const QJsonArray later = dispatcher.applyOne(QStringLiteral("changes"), {{QStringLiteral("since"), mark}})
                                 .value(QStringLiteral("changes")).toArray();
    state.mcp()->endAgentCall();
    QCOMPARE(later.size(), 2);
    QCOMPARE(later.at(0).toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("edit"));
    QCOMPARE(later.at(0).toObject().value(QStringLiteral("source")).toString(), QStringLiteral("ui"));
    QCOMPARE(later.at(1).toObject().value(QStringLiteral("source")).toString(), QStringLiteral("mcp"));
    QVERIFY2(later.at(1).toObject().value(QStringLiteral("label")).toString().contains(QStringLiteral("set_clip_name")),
             qPrintable(later.at(1).toObject().value(QStringLiteral("label")).toString()));

    // An async op the agent started (a replace_asset probe) lands outside its call; it is still
    // the agent's, and only that one change is.
    const int beforeAsync = dispatcher.applyOne(QStringLiteral("changes"), {}).value(QStringLiteral("revision")).toInt();
    state.mcp()->markNextChangeByAgent();
    state.setClipName(0, 1, QStringLiteral("Async"));
    state.setClipName(0, 1, QStringLiteral("User again"));
    const QJsonArray async = dispatcher.applyOne(QStringLiteral("changes"), {{QStringLiteral("since"), beforeAsync}})
                                 .value(QStringLiteral("changes")).toArray();
    QCOMPARE(async.size(), 2);
    QCOMPARE(async.at(0).toObject().value(QStringLiteral("source")).toString(), QStringLiteral("mcp"));
    QCOMPARE(async.at(1).toObject().value(QStringLiteral("source")).toString(), QStringLiteral("ui"));

    // An undoable edit that never calls finishEdit (a bin folder) gets its own entry at once: an
    // edit or an undo straight after it neither absorbs nor hides it.
    const int beforeFolder = dispatcher.applyOne(QStringLiteral("changes"), {}).value(QStringLiteral("revision")).toInt();
    QVERIFY(!state.bin()->createFolder(QStringLiteral("Shorts"), QString()).isEmpty());
    state.setClipName(0, 1, QStringLiteral("After the folder"));
    QVERIFY(!state.bin()->createFolder(QStringLiteral("Undone"), QString()).isEmpty());
    state.undo();
    const QJsonArray folder = dispatcher.applyOne(QStringLiteral("changes"), {{QStringLiteral("since"), beforeFolder}})
                                  .value(QStringLiteral("changes")).toArray();
    QVERIFY2(folder.size() == 4, QJsonDocument(folder).toJson().constData());
    QCOMPARE(folder.at(0).toObject().value(QStringLiteral("label")).toString(), QStringLiteral("Folder created"));
    QCOMPARE(folder.at(0).toObject().value(QStringLiteral("settings")).toArray(), QJsonArray{QStringLiteral("bin_folders")});
    QCOMPARE(folder.at(1).toObject().value(QStringLiteral("clips")).toArray().size(), 1);
    QVERIFY(!folder.at(1).toObject().contains(QStringLiteral("settings")));
    QCOMPARE(folder.at(2).toObject().value(QStringLiteral("label")).toString(), QStringLiteral("Folder created"));
    QCOMPARE(folder.at(3).toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("undo"));

    // Reading a later entry first leaves the earlier one's detail intact.
    const int beforeTwo = dispatcher.applyOne(QStringLiteral("changes"), {}).value(QStringLiteral("revision")).toInt();
    state.setClipName(0, 1, QStringLiteral("R1"));
    const int r1 = dispatcher.applyOne(QStringLiteral("changes"), {}).value(QStringLiteral("revision")).toInt();
    state.setClipName(0, 1, QStringLiteral("R2"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("changes"), {{QStringLiteral("since"), r1}}).value(QStringLiteral("changes")).toArray().size(), 1);
    const QJsonArray both = dispatcher.applyOne(QStringLiteral("changes"), {{QStringLiteral("since"), beforeTwo}})
                                .value(QStringLiteral("changes")).toArray();
    QCOMPARE(both.size(), 2);
    QVERIFY(!both.at(0).toObject().contains(QStringLiteral("detail")));
    QCOMPARE(both.at(0).toObject().value(QStringLiteral("clips")).toArray().size(), 1);

    // An undo inside a batch keeps its kind.
    const int beforeUndo = dispatcher.applyOne(QStringLiteral("changes"), {}).value(QStringLiteral("revision")).toInt();
    QVERIFY(dispatcher.apply(QJsonObject{{QStringLiteral("ops"), QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("undo")}}}}})
                .value(QStringLiteral("ok")).toBool());
    const QJsonArray undone = dispatcher.applyOne(QStringLiteral("changes"), {{QStringLiteral("since"), beforeUndo}})
                                  .value(QStringLiteral("changes")).toArray();
    QCOMPARE(undone.size(), 1);
    QCOMPARE(undone.first().toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("undo"));

    // diff between a history version and head.
    const QJsonArray history = dispatcher.applyOne(QStringLiteral("list_history"), {}).value(QStringLiteral("entries")).toArray();
    const QString origin = history.last().toObject().value(QStringLiteral("short")).toString();
    const QJsonObject sinceOrigin = dispatcher.applyOne(QStringLiteral("diff"), {{QStringLiteral("from"), origin}});
    QVERIFY2(sinceOrigin.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(sinceOrigin).toJson()));
    QVERIFY(!sinceOrigin.value(QStringLiteral("same")).toBool());
    QVERIFY(sinceOrigin.value(QStringLiteral("clips")).toArray().size() >= 2);
    QVERIFY(dispatcher.applyOne(QStringLiteral("diff"), {{QStringLiteral("from"), QStringLiteral("head")}}).value(QStringLiteral("same")).toBool());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("diff"), {{QStringLiteral("from"), QStringLiteral("deadbeefdeadbeef")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
}

void McpTest::dirtyDetailTellsTimelineFromView()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-0");
    clip.type = drift::ClipType::Text;
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks()[0].clips.append(clip);
    state.project()->ensureTrackIds();
    state.projectFile()->setDirty(false); // as saved
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto detail = [&] {
        return dispatcher.inspect({{QStringLiteral("dirty_detail"), true}}).value(QStringLiteral("dirty_detail")).toObject();
    };
    QVERIFY(!detail().value(QStringLiteral("timeline")).toBool());
    QVERIFY(detail().value(QStringLiteral("other")).toArray().isEmpty());
    QVERIFY(!dispatcher.inspect({}).contains(QStringLiteral("dirty_detail")));

    // A taller track row alone is saved with the project but doesn't make it dirty; the detail
    // still names it, and a since that is current doesn't hide it.
    const int revision = dispatcher.inspect({}).value(QStringLiteral("revision")).toInt();
    state.setTrackHeightScale(0, 2.0);
    const QJsonObject heightOnly = dispatcher.inspect({{QStringLiteral("dirty_detail"), true},
                                                       {QStringLiteral("since"), revision}});
    QVERIFY2(!heightOnly.value(QStringLiteral("unchanged")).toBool(), qPrintable(QJsonDocument(heightOnly).toJson()));
    const QJsonObject height = heightOnly.value(QStringLiteral("dirty_detail")).toObject();
    QVERIFY(!height.value(QStringLiteral("dirty")).toBool());
    QCOMPARE(height.value(QStringLiteral("other")).toArray(), QJsonArray{QStringLiteral("track_view")});
    QVERIFY(!height.contains(QStringLiteral("unknown")));

    // Unsaved with nothing it can name: unknown.
    state.setTrackHeightScale(0, 1.0);
    state.projectFile()->setDirty(true);
    QVERIFY(detail().value(QStringLiteral("unknown")).toBool());

    // A taller track row and a bookmark: dirty, but not the cut.
    state.setTrackHeightScale(0, 2.0);
    state.addBookmark(1.0, QStringLiteral("look here"));
    QJsonObject view = detail();
    QVERIFY(view.value(QStringLiteral("dirty")).toBool());
    QVERIFY2(!view.value(QStringLiteral("timeline")).toBool(), qPrintable(QJsonDocument(view).toJson()));
    QVERIFY(view.value(QStringLiteral("other")).toArray().contains(QStringLiteral("track_view")));
    QVERIFY(view.value(QStringLiteral("other")).toArray().contains(QStringLiteral("bookmarks")));

    // A rename is a timeline edit, listed with its clip.
    state.setClipName(0, 0, QStringLiteral("Renamed"));
    const QJsonObject edited = detail();
    QVERIFY(edited.value(QStringLiteral("timeline")).toBool());
    QCOMPARE(edited.value(QStringLiteral("clips")).toArray().first().toObject().value(QStringLiteral("fields")).toArray(),
             QJsonArray{QStringLiteral("name")});

    // Saving makes this the new baseline.
    state.projectFile()->setDirty(false);
    QVERIFY(!detail().value(QStringLiteral("timeline")).toBool());
    QVERIFY(detail().value(QStringLiteral("other")).toArray().isEmpty());

    // A real save: the baseline is what was written, even when an edit lands while it writes.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    state.setClipName(0, 0, QStringLiteral("Written"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(dir.filePath(QStringLiteral("p.drift"))));
    state.addBookmark(2.0, QStringLiteral("during the write"));
    state.projectFile()->waitForSave();
    const QJsonObject during = detail();
    QVERIFY(during.value(QStringLiteral("dirty")).toBool());
    QVERIFY2(!during.value(QStringLiteral("timeline")).toBool(), qPrintable(QJsonDocument(during).toJson()));
    QCOMPARE(during.value(QStringLiteral("other")).toArray(), QJsonArray{QStringLiteral("bookmarks")});
}

// A keyed set_transform with the playhead outside the clip used to land a key on the clip's edge
// (earlier still, outside it). It now refuses and writes nothing; `at` names the time instead.
void McpTest::setTransformKeysOnlyInsideTheClip()
{
    AssetLibrary library;
    AppController state(&library);
    // Auto-key is a persisted setting: put it back so later tests (and runs) start with it off.
    const auto restoreAutoKey = qScopeGuard([&] { state.setAutoKeyEnabled(false); });
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("shot");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = drift::secondsToUs(2.0);
    clip.timelineDuration = drift::secondsToUs(4.0);
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks()[0].clips.append(clip);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto xKeys = [&]() {
        return state.project()->tracks().at(0).clips.at(0).positionX.keyframes();
    };

    // A constant write doesn't care where the playhead is.
    state.setAutoKeyEnabled(false);
    state.setPlayheadSeconds(1.0); // before the clip (2-6 s)
    QJsonObject result = dispatcher.applyOne(QStringLiteral("set_transform"),
                                             {{QStringLiteral("clip"), QStringLiteral("shot")}, {QStringLiteral("positionX"), 10.0}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(result).toJson()));
    QVERIFY(xKeys().size() <= 1);

    // With auto-key on the write keys, so the playhead outside the clip is refused.
    state.setAutoKeyEnabled(true);
    const auto keysBefore = xKeys();
    result = dispatcher.applyOne(QStringLiteral("set_transform"),
                                 {{QStringLiteral("clip"), QStringLiteral("shot")}, {QStringLiteral("positionX"), 50.0}});
    QCOMPARE(result.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY2(result.value(QStringLiteral("detail")).toString().contains(QStringLiteral("outside the clip")),
             qPrintable(QJsonDocument(result).toJson()));
    QCOMPARE(xKeys(), keysBefore);

    // at names the time: the key lands 1 s into the clip.
    result = dispatcher.applyOne(QStringLiteral("set_transform"),
                                 {{QStringLiteral("clip"), QStringLiteral("shot")}, {QStringLiteral("positionX"), 50.0},
                                  {QStringLiteral("at"), 3.0}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(result).toJson()));
    QVERIFY(xKeys().contains(drift::secondsToUs(1.0)));
    QCOMPARE(xKeys().value(drift::secondsToUs(1.0)).value, 50.0);
    // A switched-off animation takes the value on its first key whatever the time, so it isn't
    // refused even with auto-key on and the playhead outside the clip.
    state.setClipKeyframe(0, 0, QStringLiteral("positionX"), 4.0, 70.0); // a second key: animated
    state.setClipPropertyKeyframesEnabled(0, 0, QStringLiteral("positionX"), false);
    state.setPlayheadSeconds(1.0);
    result = dispatcher.applyOne(QStringLiteral("set_transform"),
                                 {{QStringLiteral("clip"), QStringLiteral("shot")}, {QStringLiteral("positionX"), 80.0}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(result).toJson()));
    QCOMPARE(xKeys().first().value, 80.0);
    state.setClipPropertyKeyframesEnabled(0, 0, QStringLiteral("positionX"), true);

    // and at outside the clip is refused too.
    const auto keysBeforeAt = xKeys();
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_transform"),
                                 {{QStringLiteral("clip"), QStringLiteral("shot")}, {QStringLiteral("positionX"), 60.0},
                                  {QStringLiteral("at"), 7.0}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(xKeys(), keysBeforeAt);
}

// capture({time: 3}) (the key is `at`) used to capture at the playhead without a word: the
// homepage tools skipped validation. They now read their args strictly and refuse unknown keys.
void McpTest::homepageToolsRejectUnknownArgs()
{
    QJsonObject args{{QStringLiteral("time"), 3.0}};
    QJsonObject error = checkHomepageArgs(QStringLiteral("capture"), args);
    QCOMPARE(error.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    const QString detail = error.value(QStringLiteral("detail")).toString();
    QVERIFY2(detail.contains(QStringLiteral("time")) && detail.contains(QStringLiteral("at")), qPrintable(detail));

    // Wrong types are refused too, and good args pass untouched.
    args = {{QStringLiteral("at"), QStringLiteral("soon")}};
    QVERIFY(!checkHomepageArgs(QStringLiteral("capture"), args).isEmpty());
    args = {{QStringLiteral("at"), 1.5}, {QStringLiteral("full"), true}};
    QVERIFY(checkHomepageArgs(QStringLiteral("capture"), args).isEmpty());
    // Each tool with otherwise valid args: only the unknown key can be what's refused.
    const QList<QPair<QString, QJsonObject>> valid{
        {QStringLiteral("inspect"), {}},
        {QStringLiteral("frames"), {}},
        {QStringLiteral("activity"), {}},
        {QStringLiteral("catalog"), {}},
        {QStringLiteral("toolbox"), {{QStringLiteral("name"), QStringLiteral("effects")}}},
        {QStringLiteral("search"), {{QStringLiteral("q"), QStringLiteral("crop")}}},
    };
    for (const auto &[tool, base] : valid) {
        QJsonObject good = base;
        QVERIFY2(checkHomepageArgs(tool, good).isEmpty(), qPrintable(tool));
        QJsonObject bogus = base;
        bogus.insert(QStringLiteral("not_an_arg"), 1);
        const QJsonObject refused = checkHomepageArgs(tool, bogus);
        QCOMPARE(refused.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QVERIFY2(refused.value(QStringLiteral("detail")).toString().contains(QStringLiteral("not_an_arg")),
                 qPrintable(tool + QStringLiteral(": ") + QJsonDocument(refused).toJson(QJsonDocument::Compact)));
    }

    // apply: its own unknown key is refused, and so is one nested in an op item.
    QJsonObject applyArgs{{QStringLiteral("ops"), QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("undo")}}}},
                          {QStringLiteral("transactional"), true}};
    QCOMPARE(checkHomepageArgs(QStringLiteral("apply"), applyArgs).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    applyArgs = {{QStringLiteral("ops"), QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("undo")},
                                                                {QStringLiteral("note"), QStringLiteral("x")}}}}};
    QVERIFY(checkHomepageArgs(QStringLiteral("apply"), applyArgs).value(QStringLiteral("detail")).toString().contains(QStringLiteral("note")));

    // Through the real server path: the refusal is an error result, and an apply batch whose
    // toolbox op carries an unknown key is rejected and changes nothing.
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    const QString id = state.mcp()->compactClip(state.selectedTrack(), state.selectedClip()).value(QStringLiteral("id")).toString();
    drift::mcp::McpServer server(&state);
    const auto call = [&](const QString &tool, const QJsonObject &arguments) {
        const QJsonObject request{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                                  {QStringLiteral("id"), 1},
                                  {QStringLiteral("method"), QStringLiteral("tools/call")},
                                  {QStringLiteral("params"), QJsonObject{{QStringLiteral("name"), tool},
                                                                         {QStringLiteral("arguments"), arguments}}}};
        return server.handleRpc(QString(), request).toObject().value(QStringLiteral("result")).toObject();
    };
    const auto textOf = [](const QJsonObject &result) {
        return QJsonDocument::fromJson(result.value(QStringLiteral("content")).toArray().first().toObject()
                                           .value(QStringLiteral("text")).toString().toUtf8()).object();
    };
    const QJsonObject captured = call(QStringLiteral("capture"), {{QStringLiteral("time"), 3.0}});
    QVERIFY(captured.value(QStringLiteral("isError")).toBool());
    QCOMPARE(textOf(captured).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    const QString nameBefore = state.mcp()->compactClip(state.selectedTrack(), state.selectedClip())
                                   .value(QStringLiteral("name")).toString();
    const QJsonObject batch = call(QStringLiteral("apply"),
                                   {{QStringLiteral("ops"),
                                     QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("set_clip_name")},
                                                            {QStringLiteral("args"), QJsonObject{{QStringLiteral("clip"), id},
                                                                                                 {QStringLiteral("name"), QStringLiteral("Renamed")},
                                                                                                 {QStringLiteral("bogus"), 1}}}}}}});
    QVERIFY2(batch.value(QStringLiteral("isError")).toBool(), qPrintable(QJsonDocument(batch).toJson()));
    QCOMPARE(textOf(batch).value(QStringLiteral("error")).toString(), QStringLiteral("apply_failed"));
    QVERIFY(textOf(batch).value(QStringLiteral("failed")).toObject().value(QStringLiteral("detail")).toString()
                .contains(QStringLiteral("bogus")));
    QCOMPARE(state.mcp()->compactClip(state.selectedTrack(), state.selectedClip()).value(QStringLiteral("name")).toString(),
             nameBefore);
}

// set_effect_enabled bypasses exactly one effect, picked by stack position or catalog id, and the
// effect ops document `index` as the effect's position rather than the clip's.
void McpTest::setEffectEnabledTargetsOneEffect()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("graded");
    clip.type = drift::ClipType::Video;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks()[0].clips.append(clip);

    drift::mcp::McpDispatcher dispatcher(&state);
    for (const QString &effect : {QStringLiteral("adjust.contrast"), QStringLiteral("film_grain"), QStringLiteral("adjust.contrast")}) {
        const QJsonObject added = dispatcher.applyOne(QStringLiteral("add_effect"),
                                                      {{QStringLiteral("clip"), QStringLiteral("graded")}, {QStringLiteral("effect"), effect}});
        QVERIFY2(added.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(added).toJson()));
    }
    // add_effect reports where the effect landed in the stack, apart from the clip's own index.
    const QJsonObject fourth = dispatcher.applyOne(QStringLiteral("add_effect"),
                                                   {{QStringLiteral("clip"), QStringLiteral("graded")}, {QStringLiteral("effect"), QStringLiteral("adjust.hue")}});
    QCOMPARE(fourth.value(QStringLiteral("effectIndex")).toInt(), 3);
    QCOMPARE(fourth.value(QStringLiteral("index")).toInt(), 0);
    const auto enabledFlags = [&]() {
        QList<bool> flags;
        const QPair<int, int> at = state.mcp()->locateClip(QStringLiteral("graded"));
        for (const EffectView &e : state.clipAt(at.first, at.second).effects)
            flags.append(e.enabled);
        return flags;
    };
    QCOMPARE(enabledFlags(), (QList<bool>{true, true, true, true}));

    // By catalog id: only the grain goes off.
    QJsonObject result = dispatcher.applyOne(QStringLiteral("set_effect_enabled"),
                                             {{QStringLiteral("clip"), QStringLiteral("graded")},
                                              {QStringLiteral("effect"), QStringLiteral("film_grain")},
                                              {QStringLiteral("enabled"), false}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(result).toJson()));
    QCOMPARE(result.value(QStringLiteral("effectIndex")).toInt(), 1);
    QCOMPARE(enabledFlags(), (QList<bool>{true, false, true, true}));

    // An id the clip holds twice is ambiguous; a stack position settles it.
    result = dispatcher.applyOne(QStringLiteral("set_effect_enabled"),
                                 {{QStringLiteral("clip"), QStringLiteral("graded")},
                                  {QStringLiteral("effect"), QStringLiteral("adjust.contrast")},
                                  {QStringLiteral("enabled"), false}});
    QCOMPARE(result.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    result = dispatcher.applyOne(QStringLiteral("set_effect_enabled"),
                                 {{QStringLiteral("clip"), QStringLiteral("graded")},
                                  {QStringLiteral("effect"), 2},
                                  {QStringLiteral("enabled"), false}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(result).toJson()));
    QCOMPARE(enabledFlags(), (QList<bool>{true, false, false, true}));

    // The old index argument still works; unknown ids and positions are errors, not silent no-ops.
    result = dispatcher.applyOne(QStringLiteral("set_effect_enabled"),
                                 {{QStringLiteral("clip"), QStringLiteral("graded")},
                                  {QStringLiteral("index"), 1},
                                  {QStringLiteral("enabled"), true}});
    QVERIFY(result.value(QStringLiteral("ok")).toBool());
    QCOMPARE(enabledFlags(), (QList<bool>{true, true, false, true}));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_effect_enabled"),
                                 {{QStringLiteral("clip"), QStringLiteral("graded")},
                                  {QStringLiteral("effect"), QStringLiteral("blur.gaussian")},
                                  {QStringLiteral("enabled"), false}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_effect_enabled"),
                                 {{QStringLiteral("clip"), QStringLiteral("graded")},
                                  {QStringLiteral("index"), 7},
                                  {QStringLiteral("enabled"), false}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));

    // Catalog ids match like add_effect's: '.' and '_' interchangeable.
    result = dispatcher.applyOne(QStringLiteral("set_effect_enabled"),
                                 {{QStringLiteral("clip"), QStringLiteral("graded")},
                                  {QStringLiteral("effect"), QStringLiteral("film.grain")},
                                  {QStringLiteral("enabled"), false}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(result).toJson()));
    QCOMPARE(result.value(QStringLiteral("effectIndex")).toInt(), 1);
    // A numeric string or a whole double is a stack position; a fraction is rejected.
    result = dispatcher.applyOne(QStringLiteral("set_effect_enabled"),
                                 {{QStringLiteral("clip"), QStringLiteral("graded")},
                                  {QStringLiteral("effect"), QStringLiteral("3")},
                                  {QStringLiteral("enabled"), false}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(result).toJson()));
    QCOMPARE(result.value(QStringLiteral("effectIndex")).toInt(), 3);
    result = dispatcher.applyOne(QStringLiteral("set_effect_enabled"),
                                 {{QStringLiteral("clip"), QStringLiteral("graded")},
                                  {QStringLiteral("effect"), 3.0},
                                  {QStringLiteral("enabled"), true}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(result).toJson()));
    QVERIFY(!dispatcher.applyOne(QStringLiteral("set_effect_enabled"),
                                 {{QStringLiteral("clip"), QStringLiteral("graded")},
                                  {QStringLiteral("effect"), 1.5},
                                  {QStringLiteral("enabled"), true}})
                 .value(QStringLiteral("ok")).toBool());
    // Without a clip id the effect ops refuse, rather than reading index as the clip's position.
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_effect_enabled"),
                                 {{QStringLiteral("track"), 0}, {QStringLiteral("index"), 1},
                                  {QStringLiteral("enabled"), false}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    // A blank clip id is no way around it either; nothing changes.
    for (const QString &blank : {QString(), QStringLiteral("  ")}) {
        QCOMPARE(dispatcher.applyOne(QStringLiteral("remove_effect"),
                                     {{QStringLiteral("clip"), blank}, {QStringLiteral("track"), 0},
                                      {QStringLiteral("index"), 1}})
                     .value(QStringLiteral("error")).toString(),
                 QStringLiteral("bad_args"));
    }
    QCOMPARE(enabledFlags().size(), 4);

    // Every op whose index is an effect position says so, requires the clip id and offers no
    // positional track (the clip-ref props used to override the effect index's description).
    const QSet<QString> effectIndexOps{
        QStringLiteral("remove_effect"),          QStringLiteral("set_effect_param"),
        QStringLiteral("remove_audio_effect"),    QStringLiteral("set_audio_effect_param"),
        QStringLiteral("set_effect_enabled"),     QStringLiteral("set_effect_color_param"),
        QStringLiteral("set_audio_effect_enabled"), QStringLiteral("set_effect_string_param")};
    QSet<QString> seen;
    const QJsonObject payload = drift::mcp::toolboxPayload(QStringLiteral("effects"));
    for (const QJsonValue &tool : payload.value(QStringLiteral("tools")).toArray()) {
        const QJsonObject op = tool.toObject();
        const QString name = op.value(QStringLiteral("name")).toString();
        if (!effectIndexOps.contains(name))
            continue;
        seen.insert(name);
        const QJsonObject schema = op.value(QStringLiteral("inputSchema")).toObject();
        const QJsonObject props = schema.value(QStringLiteral("properties")).toObject();
        QVERIFY2(props.value(QStringLiteral("index")).toObject().value(QStringLiteral("description"))
                     .toString().contains(QStringLiteral("effect stack")),
                 qPrintable(name));
        QVERIFY2(schema.value(QStringLiteral("required")).toArray().contains(QStringLiteral("clip")), qPrintable(name));
        QVERIFY2(!props.contains(QStringLiteral("track")), qPrintable(name));
    }
    QCOMPARE(seen, effectIndexOps);
}

void McpTest::toolboxDescriptionsIncludeWhen()
{
    const QJsonObject payload = drift::mcp::toolboxPayload(QStringLiteral("timeline"));
    const QJsonArray tools = payload.value(QStringLiteral("tools")).toArray();
    bool sawAddTrack = false;
    for (const QJsonValue &v : tools) {
        const QJsonObject tool = v.toObject();
        if (tool.value(QStringLiteral("name")).toString() == QLatin1String("add_track")) {
            sawAddTrack = true;
            QVERIFY(tool.value(QStringLiteral("description")).toString().startsWith(QStringLiteral("When:")));
            const QJsonObject type =
                tool.value(QStringLiteral("inputSchema")).toObject()
                    .value(QStringLiteral("properties")).toObject()
                    .value(QStringLiteral("type")).toObject();
            QVERIFY(type.contains(QStringLiteral("enum")));
        }
    }
    QVERIFY(sawAddTrack);
}

void McpTest::toolboxAnnotationsPresent()
{
    const QJsonObject payload = drift::mcp::toolboxPayload(QStringLiteral("media"));
    const QJsonArray tools = payload.value(QStringLiteral("tools")).toArray();
    bool sawList = false;
    bool sawRename = false;
    for (const QJsonValue &v : tools) {
        const QJsonObject tool = v.toObject();
        const QString name = tool.value(QStringLiteral("name")).toString();
        if (name == QLatin1String("list_assets")) {
            sawList = true;
            const QJsonObject ann = tool.value(QStringLiteral("annotations")).toObject();
            QVERIFY(ann.value(QStringLiteral("readOnlyHint")).toBool());
            QVERIFY(ann.value(QStringLiteral("idempotentHint")).toBool());
        }
        if (name == QLatin1String("rename_asset"))
            sawRename = true;
    }
    QVERIFY(sawList);
    QVERIFY(sawRename);
    QVERIFY(drift::mcp::toolboxNames().contains(QStringLiteral("project")));
}

void McpTest::toolboxUnknownIsError()
{
    const QJsonObject payload = drift::mcp::toolboxPayload(QStringLiteral("nope"));
    QCOMPARE(payload.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(payload.value(QStringLiteral("error")).toString(), QStringLiteral("unknown_toolbox"));
}

void McpTest::toolboxReturnsSchemas()
{
    const QJsonObject payload = drift::mcp::toolboxPayload(QStringLiteral("timeline"));
    QVERIFY(payload.value(QStringLiteral("ok")).toBool());
    const QJsonArray tools = payload.value(QStringLiteral("tools")).toArray();
    QVERIFY(tools.size() >= 8);
    bool sawPlace = false;
    for (const QJsonValue &v : tools) {
        if (v.toObject().value(QStringLiteral("name")).toString() == QLatin1String("place_clip")) {
            sawPlace = true;
            QVERIFY(v.toObject().contains(QStringLiteral("inputSchema")));
        }
    }
    QVERIFY(sawPlace);
}

void McpTest::protocolInitializeAndToolsList()
{
    const QJsonValue init = drift::mcp::handleJsonRpc(rpc(QStringLiteral("initialize")), {}, {});
    QVERIFY(init.isObject());
    QCOMPARE(init.toObject().value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("serverInfo")).toObject()
                 .value(QStringLiteral("name")).toString(),
             QStringLiteral("drift"));

    const QString instructions = init.toObject().value(QStringLiteral("result")).toObject()
                                     .value(QStringLiteral("instructions")).toString();
    QVERIFY(instructions.contains(QStringLiteral("frames(")));
    QVERIFY(instructions.size() < 1600);

    const QJsonValue listed = drift::mcp::handleJsonRpc(rpc(QStringLiteral("tools/list")), {}, {});
    const QJsonArray tools =
        listed.toObject().value(QStringLiteral("result")).toObject().value(QStringLiteral("tools")).toArray();
    QCOMPARE(tools.size(), 8);
    QStringList names;
    for (const QJsonValue &v : tools)
        names.append(v.toObject().value(QStringLiteral("name")).toString());
    for (const char *expected : {"catalog", "toolbox", "apply", "inspect", "capture", "frames", "activity", "search"})
        QVERIFY2(names.contains(QLatin1String(expected)), expected);
}

void McpTest::protocolNotificationHasNoReply()
{
    const QJsonObject note{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("method"), QStringLiteral("notifications/initialized")},
    };
    const QJsonValue reply = drift::mcp::handleJsonRpc(note, {}, {});
    QVERIFY(reply.isUndefined());

    const QJsonValue batch = drift::mcp::handleJsonRpc(QJsonArray{note}, {}, {});
    QVERIFY(batch.isUndefined());
}

void McpTest::protocolUnknownOp()
{
    bool called = false;
    const QJsonValue reply = drift::mcp::handleJsonRpc(
        rpc(QStringLiteral("tools/call"),
            {{QStringLiteral("name"), QStringLiteral("not_a_tool")},
             {QStringLiteral("arguments"), QJsonObject{}}}),
        {},
        [&](const QString &, const QJsonObject &) {
            called = true;
            return QJsonObject{};
        });
    QVERIFY(!called);
    const QJsonArray content = reply.toObject()
                                   .value(QStringLiteral("result"))
                                   .toObject()
                                   .value(QStringLiteral("content"))
                                   .toArray();
    QVERIFY(!content.isEmpty());
    const auto payload = QJsonDocument::fromJson(
                             content.at(0).toObject().value(QStringLiteral("text")).toString().toUtf8())
                             .object();
    QCOMPARE(payload.value(QStringLiteral("error")).toString(), QStringLiteral("unknown_op"));
}

void McpTest::sessionFileRoundTrip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("session.json"));
    qputenv("DRIFT_MCP_SESSION_PATH", path.toUtf8());
    drift::mcp::SessionInfo info;
    info.port = 4731;
    info.token = QStringLiteral("abc123");
    QVERIFY(drift::mcp::writeSessionFile(info));
    const QList<drift::mcp::SessionInfo> sessions = drift::mcp::listSessions();
    QCOMPARE(sessions.size(), 1);
    QCOMPARE(sessions.at(0).port, quint16(4731));
    QCOMPARE(sessions.at(0).token, QStringLiteral("abc123"));
    drift::mcp::removeSessionFile();
    QVERIFY(!QFile::exists(path));
    qunsetenv("DRIFT_MCP_SESSION_PATH");
}

void McpTest::sessionFileMissing()
{
    qputenv("DRIFT_MCP_SESSION_PATH", "/tmp/drift-mcp-does-not-exist-test.json");
    drift::mcp::SessionInfo attached;
    const auto resolved = drift::mcp::resolveAttachedSession(&attached);
    QVERIFY(!resolved);
    QVERIFY(resolved.error().contains(QStringLiteral("Agent access")));
    qunsetenv("DRIFT_MCP_SESSION_PATH");
}

namespace {

void writeRegistryRecord(const QDir &dir, const QString &name, const QJsonObject &record)
{
    QFile file(dir.filePath(name));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(record).toJson(QJsonDocument::Compact));
}

} // namespace

// Two editors open at once must both stay reachable: each keeps its own record, and the
// bridge's default is the most recently started one.
void McpTest::sessionRegistryListsInstancesNewestFirst()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("DRIFT_MCP_SESSION_DIR", dir.path().toUtf8());
    const auto restore = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_DIR"); });

    drift::mcp::SessionInfo mine;
    mine.port = 4731;
    mine.token = QStringLiteral("older");
    mine.startedAt = 1000;
    mine.project = QStringLiteral("/projects/a.json");
    QVERIFY(drift::mcp::writeSessionFile(mine));
    QVERIFY(QFile::exists(dir.filePath(
        QStringLiteral("%1.json").arg(QCoreApplication::applicationPid()))));

    // Stands in for a second instance; it only has to carry a live pid.
    writeRegistryRecord(QDir(dir.path()), QStringLiteral("other.json"),
                        {{QStringLiteral("port"), 4732},
                         {QStringLiteral("token"), QStringLiteral("newer")},
                         {QStringLiteral("pid"), QCoreApplication::applicationPid()},
                         {QStringLiteral("startedAt"), 2000},
                         {QStringLiteral("headless"), true}});

    const QList<drift::mcp::SessionInfo> sessions = drift::mcp::listSessions();
    QCOMPARE(sessions.size(), 2);
    QCOMPARE(sessions.at(0).token, QStringLiteral("newer"));
    QVERIFY(sessions.at(0).headless);
    QCOMPARE(sessions.at(1).token, QStringLiteral("older"));
    QCOMPARE(sessions.at(1).project, QStringLiteral("/projects/a.json"));

    // Stopping one instance leaves the other registered.
    drift::mcp::removeSessionFile();
    const QList<drift::mcp::SessionInfo> remaining = drift::mcp::listSessions();
    QCOMPARE(remaining.size(), 1);
    QCOMPARE(remaining.at(0).token, QStringLiteral("newer"));
}

// A bridge stays on the instance it first attached to: a newer editor opening must not
// take over its next call, while the attached instance's token rotation still reaches it.
void McpTest::stdioBridgeStaysOnAttachedInstance()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("DRIFT_MCP_SESSION_DIR", dir.path().toUtf8());
    const auto restore = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_DIR"); });

    drift::mcp::SessionInfo mine;
    mine.port = 4731;
    mine.token = QStringLiteral("first");
    mine.startedAt = 1000;
    mine.projectName = QStringLiteral("Project A");
    QVERIFY(drift::mcp::writeSessionFile(mine));

    drift::mcp::SessionInfo attached;
    QVERIFY(drift::mcp::resolveAttachedSession(&attached));
    QCOMPARE(attached.port, quint16(4731));

    // A newer instance appears under another live pid...
    QProcess sleeper;
    sleeper.start(QStringLiteral("sleep"), {QStringLiteral("30")});
    if (!sleeper.waitForStarted())
        QSKIP("needs a `sleep` process to stand in for a second instance");
    const auto stopSleeper = qScopeGuard([&] {
        sleeper.kill();
        sleeper.waitForFinished();
    });
    writeRegistryRecord(QDir(dir.path()), QStringLiteral("other.json"),
                        {{QStringLiteral("port"), 4732},
                         {QStringLiteral("token"), QStringLiteral("other")},
                         {QStringLiteral("pid"), sleeper.processId()},
                         {QStringLiteral("startedAt"), 2000}});

    // ...and the attached one rotates its token.
    mine.token = QStringLiteral("rotated");
    QVERIFY(drift::mcp::writeSessionFile(mine));

    QVERIFY(drift::mcp::resolveAttachedSession(&attached));
    QCOMPARE(attached.port, quint16(4731));
    QCOMPARE(attached.token, QStringLiteral("rotated"));

    // Once the attached instance turns access off, the bridge reports it instead of
    // moving to the other one.
    drift::mcp::removeSessionFile();
    const auto resolved = drift::mcp::resolveAttachedSession(&attached);
    QVERIFY(!resolved);
    QVERIFY2(resolved.error().contains(QStringLiteral("Project A")), qPrintable(resolved.error()));
    QVERIFY2(resolved.error().contains(QStringLiteral("Agent access is off")), qPrintable(resolved.error()));
}

// An instance that crashed never removes its record; it must not shadow a live one.
void McpTest::sessionRegistryPrunesDeadInstances()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("DRIFT_MCP_SESSION_DIR", dir.path().toUtf8());
    const auto restore = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_DIR"); });

    // Above every platform's pid range.
    const QString stale = dir.filePath(QStringLiteral("stale.json"));
    writeRegistryRecord(QDir(dir.path()), QStringLiteral("stale.json"),
                        {{QStringLiteral("port"), 4733},
                         {QStringLiteral("token"), QStringLiteral("dead")},
                         {QStringLiteral("pid"), qint64(1) << 40},
                         {QStringLiteral("startedAt"), 9999}});
    // Unreadable records may be mid-write by their owner and are left alone.
    const QString junk = dir.filePath(QStringLiteral("junk.json"));
    {
        QFile file(junk);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{");
    }

    QVERIFY(drift::mcp::listSessions().isEmpty());
    QVERIFY(!QFile::exists(stale));
    QVERIFY(QFile::exists(junk));
}

void McpTest::sessionRecordTracksProject()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("DRIFT_MCP_SESSION_DIR", dir.path().toUtf8());
    const auto restore = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_DIR"); });

    AssetLibrary library;
    AppController state(&library);
    state.mcp()->setEnabled(true);
    QVERIFY2(state.mcp()->running(), qPrintable(state.mcp()->error()));

    state.projectFile()->setProjectName(QStringLiteral("Registry Test"));
    QList<drift::mcp::SessionInfo> sessions = drift::mcp::listSessions();
    QCOMPARE(sessions.size(), 1);
    QCOMPARE(sessions.at(0).port, quint16(state.mcp()->port()));
    QCOMPARE(sessions.at(0).token, state.mcp()->token());
    QCOMPARE(sessions.at(0).projectName, QStringLiteral("Registry Test"));
    QVERIFY(!sessions.at(0).headless);
    QVERIFY(sessions.at(0).startedAt > 0);

    state.mcp()->setEnabled(false);
    QVERIFY(drift::mcp::listSessions().isEmpty());
}

namespace {

QJsonObject bridgeCall(drift::mcp::StdioBridge &bridge, const QString &method,
                       const QJsonObject &params = {})
{
    QJsonObject request{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                        {QStringLiteral("id"), 1},
                        {QStringLiteral("method"), method}};
    if (!params.isEmpty())
        request.insert(QStringLiteral("params"), params);
    return QJsonDocument::fromJson(
               bridge.handle(QJsonDocument(request).toJson(QJsonDocument::Compact)))
        .object();
}

// The text payload of a tools/call reply through the bridge.
QJsonObject bridgeTool(drift::mcp::StdioBridge &bridge, const QString &name,
                       const QJsonObject &args = {})
{
    const QJsonObject reply = bridgeCall(
        bridge, QStringLiteral("tools/call"),
        {{QStringLiteral("name"), name}, {QStringLiteral("arguments"), args}});
    const QJsonArray content = reply.value(QStringLiteral("result")).toObject()
                                   .value(QStringLiteral("content")).toArray();
    return QJsonDocument::fromJson(
               content.at(0).toObject().value(QStringLiteral("text")).toString().toUtf8())
        .object();
}

// Forwarding blocks on a socket while the in-process server answers on this thread, so
// the bridge runs on its own thread and this one keeps the event loop turning.
QJsonObject bridgeToolOffThread(drift::mcp::StdioBridge &bridge, const QString &name,
                                const QJsonObject &args = {})
{
    QJsonObject result;
    std::atomic<bool> done{false};
    std::thread worker([&] {
        result = bridgeTool(bridge, name, args);
        done = true;
    });
    QElapsedTimer timer;
    timer.start();
    while (!done && timer.elapsed() < 20000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    worker.join();
    return result;
}

} // namespace

// With no editor running an agent must still see the whole tool list — launch_instance
// above all — rather than a dead server.
void McpTest::bridgeServesToolsWithoutInstance()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("DRIFT_MCP_SESSION_DIR", dir.path().toUtf8());
    const auto restore = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_DIR"); });

    drift::mcp::StdioBridge bridge;
    const QJsonObject init = bridgeCall(bridge, QStringLiteral("initialize"));
    QVERIFY(init.value(QStringLiteral("result")).toObject()
                .value(QStringLiteral("instructions")).toString()
                .contains(QStringLiteral("use_instance")));

    const QJsonArray tools = bridgeCall(bridge, QStringLiteral("tools/list"))
                                 .value(QStringLiteral("result")).toObject()
                                 .value(QStringLiteral("tools")).toArray();
    QStringList names;
    for (const QJsonValue &tool : tools)
        names.append(tool.toObject().value(QStringLiteral("name")).toString());
    for (const QString &name : {QStringLiteral("catalog"), QStringLiteral("inspect"),
                                QStringLiteral("instances"), QStringLiteral("use_instance"),
                                QStringLiteral("launch_instance")})
        QVERIFY2(names.contains(name), qPrintable(name));

    const QJsonObject inspect = bridgeTool(bridge, QStringLiteral("inspect"));
    QCOMPARE(inspect.value(QStringLiteral("error")).toString(), QStringLiteral("no_instance"));
    QVERIFY(inspect.value(QStringLiteral("detail")).toString().contains(QStringLiteral("launch_instance")));

    const QJsonObject listed = bridgeTool(bridge, QStringLiteral("instances"));
    QVERIFY(listed.value(QStringLiteral("ok")).toBool());
    QVERIFY(listed.value(QStringLiteral("instances")).toArray().isEmpty());
}

// With two instances open, a bridge that guessed could put edits into the wrong project:
// it lists them and waits for use_instance, then forwards to the chosen one.
void McpTest::bridgeRefusesToGuessBetweenInstances()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("DRIFT_MCP_SESSION_DIR", dir.path().toUtf8());
    const auto restore = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_DIR"); });

    AssetLibrary library;
    AppController state(&library);
    state.projectFile()->setProjectName(QStringLiteral("Mine"));
    state.mcp()->setEnabled(true);
    QVERIFY2(state.mcp()->running(), qPrintable(state.mcp()->error()));
    const auto stopServer = qScopeGuard([&] { state.mcp()->setEnabled(false); });

    QProcess sleeper;
    sleeper.start(QStringLiteral("sleep"), {QStringLiteral("30")});
    if (!sleeper.waitForStarted())
        QSKIP("needs a `sleep` process to stand in for a second instance");
    const auto stopSleeper = qScopeGuard([&] {
        sleeper.kill();
        sleeper.waitForFinished();
    });
    writeRegistryRecord(QDir(dir.path()), QStringLiteral("other.json"),
                        {{QStringLiteral("port"), 1},
                         {QStringLiteral("token"), QStringLiteral("other")},
                         {QStringLiteral("pid"), sleeper.processId()},
                         {QStringLiteral("projectName"), QStringLiteral("Theirs")},
                         {QStringLiteral("startedAt"), QDateTime::currentMSecsSinceEpoch() + 1000}});

    drift::mcp::StdioBridge bridge;
    const QJsonObject refused = bridgeTool(bridge, QStringLiteral("inspect"));
    QCOMPARE(refused.value(QStringLiteral("error")).toString(), QStringLiteral("no_instance"));
    const QString detail = refused.value(QStringLiteral("detail")).toString();
    QVERIFY2(detail.contains(QStringLiteral("Mine")) && detail.contains(QStringLiteral("Theirs")),
             qPrintable(detail));

    const QJsonArray rows = bridgeTool(bridge, QStringLiteral("instances"))
                                .value(QStringLiteral("instances")).toArray();
    QCOMPARE(rows.size(), 2);
    for (const QJsonValue &row : rows) {
        QVERIFY(!row.toObject().contains(QStringLiteral("token")));
        QVERIFY(!row.toObject().value(QStringLiteral("attached")).toBool());
    }

    QCOMPARE(bridgeTool(bridge, QStringLiteral("use_instance"), {{QStringLiteral("id"), 999999999}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));

    const qint64 self = QCoreApplication::applicationPid();
    const QJsonObject chosen =
        bridgeTool(bridge, QStringLiteral("use_instance"), {{QStringLiteral("id"), self}});
    QVERIFY2(chosen.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(chosen).toJson()));
    QCOMPARE(chosen.value(QStringLiteral("instance")).toObject().value(QStringLiteral("name")).toString(),
             QStringLiteral("Mine"));
    QCOMPARE(bridge.attached().pid, self);

    const QJsonObject inspected = bridgeToolOffThread(bridge, QStringLiteral("inspect"));
    QVERIFY2(inspected.contains(QStringLiteral("revision")),
             qPrintable(QJsonDocument(inspected).toJson()));
}

void McpTest::bridgeLaunchRejectsMissingProject()
{
    drift::mcp::StdioBridge bridge;
    const QJsonObject result =
        bridgeTool(bridge, QStringLiteral("launch_instance"),
                   {{QStringLiteral("project"), QStringLiteral("/nonexistent/drift-project.json")}});
    QCOMPARE(result.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
}

void McpTest::bridgeNotificationBatchSendsNothing()
{
    drift::mcp::StdioBridge bridge;
    const QByteArray batch =
        R"([{"jsonrpc":"2.0","method":"notifications/initialized"},)"
        R"({"jsonrpc":"2.0","method":"notifications/initialized"}])";
    QVERIFY(bridge.handle(batch).isEmpty());
}

// An agent's instance runs next to the user's editor under the same settings profile: it
// must not reopen the user's last project, offer their crash recovery, or rewrite the
// recovery file or lastSessionPath the user's own next launch depends on.
void McpTest::isolatedSessionLeavesUserStateAlone()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpTest"));
    const QString recoveryPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/recovery/autosave.json");
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("lastSessionPath"));
        QFile::remove(recoveryPath);
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });

    const QString userProject = QStringLiteral("/user/project.drift");
    QSettings().setValue(QStringLiteral("lastSessionPath"), userProject);
    QVERIFY(QDir().mkpath(QFileInfo(recoveryPath).absolutePath()));
    const QByteArray userRecovery =
        R"({"__recovery":{"originalPath":"/user/project.drift","projectName":"Users work"}})";
    {
        QFile file(recoveryPath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(userRecovery);
    }

    AssetLibrary library;
    AppController state(&library);
    state.preferences()->setReopenLastProject(true);
    QVERIFY(state.projectFile()->recoveryAvailable());
    state.projectFile()->setIsolatedSession(true);
    QVERIFY(!state.projectFile()->recoveryAvailable());
    QVERIFY(!state.projectFile()->restoreLastSessionIfEnabled());

    state.projectFile()->setCurrentProjectPath(QStringLiteral("/agent/other.drift"));
    state.projectFile()->setDirty(true);
    state.projectFile()->flushRecoverySnapshot();
    state.projectFile()->newProject(); // deletes the recovery file in a normal session

    QCOMPARE(QSettings().value(QStringLiteral("lastSessionPath")).toString(), userProject);
    QFile file(recoveryPath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), userRecovery);
}

// launch_instance waits on these fields: registering is not the same as the startup
// project having opened, and a failed open has to be reported rather than look like success.
void McpTest::sessionRecordReportsProjectLoad()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("DRIFT_MCP_SESSION_DIR", dir.path().toUtf8());
    const auto restore = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_DIR"); });

    AssetLibrary library;
    AppController state(&library);
    state.mcp()->setEnabled(true);
    QVERIFY2(state.mcp()->running(), qPrintable(state.mcp()->error()));
    const auto stopServer = qScopeGuard([&] { state.mcp()->setEnabled(false); });

    drift::mcp::SessionInfo record = drift::mcp::listSessions().value(0);
    QVERIFY(!record.loading);
    QVERIFY(!record.hasLoaded);

    const QString broken = dir.filePath(QStringLiteral("broken.json"));
    {
        QFile file(broken);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{ not json");
    }
    QSignalSpy finished(state.projectFile(), &ProjectFileController::projectLoadFinished);
    state.projectFile()->loadProjectJson(QUrl::fromLocalFile(broken));
    QVERIFY(drift::mcp::listSessions().value(0).loading);
    QVERIFY(finished.wait(10000));

    record = drift::mcp::listSessions().value(0);
    QVERIFY(!record.loading);
    QVERIFY(record.hasLoaded);
    QVERIFY(!record.loadOk);
    QVERIFY(!record.loadMessage.isEmpty());
}

// Startup reclaims projects/<id> dirs that no recent or recovery snapshot names. Those say
// nothing about another Drift running beside this one — an isolated agent session writes
// neither — so with one alive the sweep must leave everything that might be its media.
void McpTest::extractionSweepSparesOtherInstances()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftSweepTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftSweepTest"));
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const auto restore = qScopeGuard([&] {
        QDir(base).removeRecursively();
        QSettings().remove(QStringLiteral("recentProjects"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    QSettings().remove(QStringLiteral("recentProjects"));
    QFile::remove(base + QStringLiteral("/recovery/autosave.json"));

    const QString orphan = base + QStringLiteral("/projects/other-instance-project");
    QVERIFY(QDir().mkpath(orphan));

    QProcess sleeper;
    sleeper.start(QStringLiteral("sleep"), {QStringLiteral("30")});
    if (!sleeper.waitForStarted())
        QSKIP("needs a `sleep` process to stand in for another instance");
    const QString marker =
        base + QStringLiteral("/instances/") + QString::number(sleeper.processId());
    QVERIFY(QDir().mkpath(QFileInfo(marker).absolutePath()));
    {
        QFile file(marker);
        QVERIFY(file.open(QIODevice::WriteOnly));
    }

    {
        AssetLibrary library;
        AppController state(&library);
    }
    QVERIFY(QDir(orphan).exists());

    // Once that instance is gone, its marker is pruned and the sweep runs as before.
    sleeper.kill();
    sleeper.waitForFinished();
    {
        AssetLibrary library;
        AppController state(&library);
    }
    QVERIFY(!QFile::exists(marker));
    QVERIFY(!QDir(orphan).exists());
}

// The sweep holds this from registering until its last deletion, so an instance starting
// meanwhile cannot register or extract anything until the sweep is over.
void McpTest::startupLockExcludesConcurrentStartup()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftSweepTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftSweepTest"));
    const auto restore = qScopeGuard([&] {
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).removeRecursively();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });

    auto first = drift::instances::lockStartup(1000);
    QVERIFY(first);
    QVERIFY(!drift::instances::lockStartup(200));
    first.reset();
    QVERIFY(drift::instances::lockStartup(1000));
}

// quit_instance is reachable over plain HTTP too, so the instance itself refuses to end the
// user's editor; an agent's own instance still keeps unsaved work unless told to discard it.
// (The accepting path quits the process, so it is exercised end to end, not here.)
void McpTest::quitInstanceOnlyEndsIsolatedSessions()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    QCOMPARE(dispatcher.applyOne(QStringLiteral("quit_instance"), {{QStringLiteral("discard"), true}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_isolated"));

    state.projectFile()->setIsolatedSession(true);
    state.projectFile()->setDirty(true);
    QCOMPARE(dispatcher.applyOne(QStringLiteral("quit_instance"), {})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("unsaved_changes"));
}

void McpTest::bridgeCloseRefusesUsersEditor()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("DRIFT_MCP_SESSION_DIR", dir.path().toUtf8());
    const auto restore = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_DIR"); });

    AssetLibrary library;
    AppController state(&library);
    state.mcp()->setEnabled(true);
    QVERIFY2(state.mcp()->running(), qPrintable(state.mcp()->error()));
    const auto stopServer = qScopeGuard([&] { state.mcp()->setEnabled(false); });

    drift::mcp::StdioBridge bridge;
    const QJsonObject refused = bridgeTool(bridge, QStringLiteral("close_instance"),
                                           {{QStringLiteral("id"), QCoreApplication::applicationPid()}});
    QCOMPARE(refused.value(QStringLiteral("error")).toString(), QStringLiteral("not_isolated"));
    QCOMPARE(bridgeTool(bridge, QStringLiteral("close_instance"), {{QStringLiteral("id"), 999999999}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QVERIFY(!drift::mcp::listSessions().value(0).isolated);
}

void McpTest::serverRequiresBearerToken()
{
    QTemporaryDir dir;
    qputenv("DRIFT_MCP_SESSION_PATH", dir.filePath(QStringLiteral("s.json")).toUtf8());
    AssetLibrary library;
    AppController state(&library);
    state.mcp()->setEnabled(true);
    QVERIFY2(state.mcp()->running(), qPrintable(state.mcp()->error()));
    int status = 0;
    httpPost(quint16(state.mcp()->port()), {},
             QJsonDocument(rpc(QStringLiteral("ping"))).toJson(QJsonDocument::Compact), &status);
    QCOMPARE(status, 401);
    state.mcp()->setEnabled(false);
    QVERIFY(!state.mcp()->running());
    qunsetenv("DRIFT_MCP_SESSION_PATH");
}

void McpTest::serverInitializeWithToken()
{
    QTemporaryDir dir;
    qputenv("DRIFT_MCP_SESSION_PATH", dir.filePath(QStringLiteral("s.json")).toUtf8());
    AssetLibrary library;
    AppController state(&library);
    state.mcp()->setEnabled(true);
    QVERIFY(state.mcp()->running());
    int status = 0;
    const QByteArray auth = "Bearer " + state.mcp()->token().toUtf8();
    const QByteArray body = httpPost(
        quint16(state.mcp()->port()), auth,
        QJsonDocument(rpc(QStringLiteral("initialize"))).toJson(QJsonDocument::Compact), &status);
    QCOMPARE(status, 200);
    const auto doc = QJsonDocument::fromJson(body);
    QCOMPARE(doc.object().value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("serverInfo")).toObject()
                 .value(QStringLiteral("name")).toString(),
             QStringLiteral("drift"));
    QVERIFY(QFile::exists(dir.filePath(QStringLiteral("s.json"))));
    state.mcp()->setEnabled(false);
    QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("s.json"))));
    qunsetenv("DRIFT_MCP_SESSION_PATH");
}

void McpTest::serverNotificationReturns202()
{
    QTemporaryDir dir;
    qputenv("DRIFT_MCP_SESSION_PATH", dir.filePath(QStringLiteral("s.json")).toUtf8());
    AssetLibrary library;
    AppController state(&library);
    state.mcp()->setEnabled(true);
    QVERIFY2(state.mcp()->running(), qPrintable(state.mcp()->error()));
    int status = 0;
    const QByteArray auth = "Bearer " + state.mcp()->token().toUtf8();
    const QJsonObject note{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("method"), QStringLiteral("notifications/initialized")},
    };
    httpPost(quint16(state.mcp()->port()), auth, QJsonDocument(note).toJson(QJsonDocument::Compact),
             &status);
    QCOMPARE(status, 202);
    state.mcp()->setEnabled(false);
    qunsetenv("DRIFT_MCP_SESSION_PATH");
}

// Sends one raw request and reads until the server closes (send Connection: close). Blocking is
// fine here: what these tests ask for is answered on the HTTP thread, not this one.
static QByteArray httpRaw(quint16 port, const QByteArray &request, int *statusOut)
{
    QTcpSocket socket;
    socket.connectToHost(QStringLiteral("127.0.0.1"), port);
    if (!socket.waitForConnected(2000))
        return {};
    socket.write(request);
    socket.waitForBytesWritten(2000);
    QByteArray response;
    QElapsedTimer timer;
    timer.start();
    while (socket.state() == QAbstractSocket::ConnectedState && timer.elapsed() < 5000) {
        if (socket.waitForReadyRead(100))
            response += socket.readAll();
    }
    response += socket.readAll();
    const QByteArray line = response.left(response.indexOf('\n'));
    const auto parts = line.split(' ');
    *statusOut = parts.size() >= 2 ? parts.at(1).toInt() : 0;
    const qsizetype sep = response.indexOf("\r\n\r\n");
    return sep < 0 ? QByteArray() : response.mid(sep + 4);
}

// --mcp-host: the server listens where it was told and says so in its URL; the default
// (the editor's) stays loopback.
void McpTest::serverBindsChosenHost()
{
    QTemporaryDir dir;
    qputenv("DRIFT_MCP_SESSION_PATH", dir.filePath(QStringLiteral("s.json")).toUtf8());
    const auto unset = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_PATH"); });
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpServer server(&state);
    QVERIFY(server.host().isLoopback());
    server.setToken(QStringLiteral("t"));
    server.setPort(0);
    server.setHost(QHostAddress(QHostAddress::AnyIPv4));
    QVERIFY2(server.start(), qPrintable(server.error()));
    QVERIFY(server.port() != 0);
    QVERIFY(!server.host().isLoopback());
    QCOMPARE(server.url(), QStringLiteral("http://0.0.0.0:%1/mcp").arg(server.port()));
    // The wildcard includes loopback.
    int status = 0;
    httpPost(server.port(), "Bearer t", QJsonDocument(rpc(QStringLiteral("ping"))).toJson(QJsonDocument::Compact),
             &status);
    QCOMPARE(status, 200);
}

// A port asked for by name (headless --mcp-port) is that port or a failed start, never a
// different one the caller cannot know about.
void McpTest::serverRefusesTakenExactPort()
{
    QTemporaryDir dir;
    qputenv("DRIFT_MCP_SESSION_PATH", dir.filePath(QStringLiteral("s.json")).toUtf8());
    const auto unset = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_PATH"); });
    QTcpServer squatter;
    QVERIFY(squatter.listen(QHostAddress::LocalHost, 0));
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpServer server(&state);
    server.setToken(QStringLiteral("t"));
    server.setPort(squatter.serverPort());
    QVERIFY(!server.start());
    QVERIFY(!server.running());
    QVERIFY2(server.error().contains(QString::number(squatter.serverPort())), qPrintable(server.error()));
}

// The size is refused from the header alone, before any of the body is buffered, and the
// connection closes since the rest of that request cannot be skipped.
void McpTest::serverRefusesOversizedRequests()
{
    QTemporaryDir dir;
    qputenv("DRIFT_MCP_SESSION_PATH", dir.filePath(QStringLiteral("s.json")).toUtf8());
    const auto unset = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_PATH"); });
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpServer server(&state);
    server.setToken(QStringLiteral("t"));
    server.setPort(0);
    QVERIFY2(server.start(), qPrintable(server.error()));

    int status = 0;
    // One byte over 256 MiB, then a length that no longer fits in an int.
    for (const QByteArray &length : {QByteArray("268435457"), QByteArray("99999999999")}) {
        const QByteArray body = httpRaw(server.port(),
                                        "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer t\r\n"
                                        "Content-Length: " + length + "\r\n\r\n",
                                        &status);
        QCOMPARE(status, 413);
        QVERIFY2(body.contains("body_too_large"), body.constData());
    }
    httpRaw(server.port(), "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: ten\r\n\r\n", &status);
    QCOMPARE(status, 400);
    httpRaw(server.port(), "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: -5\r\n\r\n", &status);
    QCOMPARE(status, 400);
    // A POST with no Content-Length has no body, which is not JSON.
    httpRaw(server.port(), "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer t\r\nConnection: close\r\n\r\n",
            &status);
    QCOMPARE(status, 400);

    // Still serving afterwards.
    httpPost(server.port(), "Bearer t", QJsonDocument(rpc(QStringLiteral("ping"))).toJson(QJsonDocument::Compact),
             &status);
    QCOMPARE(status, 200);
}

// GET /health needs no token and fails (503) when a headless instance has no usable GL.
void McpTest::serverHealthReportsOpenGl()
{
    QTemporaryDir dir;
    qputenv("DRIFT_MCP_SESSION_PATH", dir.filePath(QStringLiteral("s.json")).toUtf8());
    const auto unset = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_PATH"); });
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpServer server(&state);
    server.setToken(QStringLiteral("t"));
    server.setPort(0);
    const QByteArray get = "GET /health HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
    int status = 0;

    // The editor: no GL line, always ok.
    QVERIFY2(server.start(), qPrintable(server.error()));
    QJsonObject health = QJsonDocument::fromJson(httpRaw(server.port(), get, &status)).object();
    QCOMPARE(status, 200);
    QCOMPARE(health, (QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("headless"), false}}));
    server.stop();

    server.setHeadless(true);
    server.setOpenGl(true, QStringLiteral("4.6 (test renderer)"));
    QVERIFY2(server.start(), qPrintable(server.error()));
    health = QJsonDocument::fromJson(httpRaw(server.port(), get, &status)).object();
    QCOMPARE(status, 200);
    QCOMPARE(health, (QJsonObject{{QStringLiteral("ok"), true},
                                  {QStringLiteral("opengl"), QStringLiteral("4.6 (test renderer)")},
                                  {QStringLiteral("headless"), true}}));
    server.stop();

    server.setOpenGl(false, QStringLiteral("unavailable"));
    QVERIFY2(server.start(), qPrintable(server.error()));
    health = QJsonDocument::fromJson(httpRaw(server.port(), get, &status)).object();
    QCOMPARE(status, 503);
    QCOMPARE(health, (QJsonObject{{QStringLiteral("ok"), false},
                                  {QStringLiteral("opengl"), QStringLiteral("unavailable")},
                                  {QStringLiteral("headless"), true}}));
}

// Regression for the constructor starting the server itself: that raced headless mode's
// own --mcp-port/--mcp-token setup (the later start() was a same-instance no-op against
// the wrong port/token) and started HTTP even for a stdio-only headless run. Construction
// must only load the preference; only applyStartOnLaunch() (the GUI's own call) may
// act on it.
void McpTest::mcpStartOnLaunchAppliesOnlyWhenInvoked()
{
    // Without an organization name QSettings can't write on Windows.
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("mcp/startOnLaunch"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });
    QTemporaryDir dir;
    qputenv("DRIFT_MCP_SESSION_PATH", dir.filePath(QStringLiteral("s.json")).toUtf8());
    QSettings().setValue(QStringLiteral("mcp/startOnLaunch"), true);

    AssetLibrary library;
    AppController state(&library);
    QVERIFY(state.mcp()->startOnLaunch());
    QVERIFY(!state.mcp()->running());

    state.mcp()->applyStartOnLaunch();
    QVERIFY2(state.mcp()->running(), qPrintable(state.mcp()->error()));

    state.mcp()->setEnabled(false);
    qunsetenv("DRIFT_MCP_SESSION_PATH");
}

// The preference is a standing intent to reopen access unattended, so an explicit
// "turn access off" has to clear it — otherwise the very next launch would reopen access
// nobody currently wants, silently.
void McpTest::mcpDisablingResetsStartOnLaunch()
{
    // Without an organization name QSettings can't write on Windows.
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("mcp/startOnLaunch"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    });
    QTemporaryDir dir;
    qputenv("DRIFT_MCP_SESSION_PATH", dir.filePath(QStringLiteral("s.json")).toUtf8());
    QSettings().remove(QStringLiteral("mcp/startOnLaunch"));

    AssetLibrary library;
    AppController state(&library);
    state.mcp()->setEnabled(true);
    state.mcp()->setStartOnLaunch(true);
    QVERIFY(state.mcp()->startOnLaunch());
    QVERIFY(QSettings().value(QStringLiteral("mcp/startOnLaunch")).toBool());

    state.mcp()->setEnabled(false);
    QVERIFY(!state.mcp()->startOnLaunch());
    QVERIFY(!QSettings().value(QStringLiteral("mcp/startOnLaunch")).toBool());

    qunsetenv("DRIFT_MCP_SESSION_PATH");
}

void McpTest::applyUnknownOp()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject result =
        dispatcher.applyOne(QStringLiteral("not_real"), {});
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(result.value(QStringLiteral("error")).toString(), QStringLiteral("unknown_op"));
}

void McpTest::depthToolsSampleAndClear()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    state.addTextClip(QStringLiteral("Deep"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString id = state.mcp()->compactClip(track, clip).value(QStringLiteral("id")).toString();
    const QJsonObject at{{QStringLiteral("clip"), id}, {QStringLiteral("x"), 0.25},
                         {QStringLiteral("y"), 0.5}};

    QJsonObject result = dispatcher.applyOne(QStringLiteral("sample_depth"), at);
    QVERIFY(!result.value(QStringLiteral("ok")).toBool());
    QCOMPARE(result.value(QStringLiteral("error")).toString(), QStringLiteral("no_depth"));

    // Left half near, right half far.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString depthPath = dir.filePath(QStringLiteral("text.driftdepth"));
    {
        drift::DepthSidecarWriter writer;
        QVERIFY(writer.open(depthPath, QSize(16, 8), QStringLiteral("test")));
        std::vector<float> disparity(16 * 8);
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 16; ++x)
                disparity[size_t(y * 16 + x)] = x < 8 ? 1.0f : 0.0f;
        QVERIFY(writer.writeFrame(0, disparity.data()));
        const auto finished = writer.finish();
        QVERIFY2(finished, finished ? "" : qPrintable(finished.error()));
    }
    state.project()->tracks()[track].clips[clip].depthPath = depthPath;

    result = dispatcher.applyOne(QStringLiteral("sample_depth"), at);
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(result).toJson()));
    QVERIFY(result.value(QStringLiteral("depth")).toDouble() > 0.99);
    QJsonObject far = at;
    far.insert(QStringLiteral("x"), 0.9);
    far.insert(QStringLiteral("time"), 0.5);
    QVERIFY(dispatcher.applyOne(QStringLiteral("sample_depth"), far)
                .value(QStringLiteral("depth")).toDouble() < 0.01);

    QVERIFY(dispatcher.applyOne(QStringLiteral("clear_depth"), {{QStringLiteral("clip"), id}})
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(state.project()->tracks().at(track).clips.at(clip).depthPath.isEmpty());

    // Behind Subject's clip is chosen by id through set_effect_param.
    QVERIFY(dispatcher.applyOne(QStringLiteral("add_effect"),
                                {{QStringLiteral("clip"), id}, {QStringLiteral("effect"), QStringLiteral("depth.occlude")}})
                .value(QStringLiteral("ok")).toBool());
    const QJsonObject pick = dispatcher.applyOne(
        QStringLiteral("set_effect_param"),
        {{QStringLiteral("clip"), id}, {QStringLiteral("index"), 0},
         {QStringLiteral("key"), QStringLiteral("target")}, {QStringLiteral("value"), id}});
    QVERIFY2(pick.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(pick).toJson()));
    QCOMPARE(state.effectClipTarget(track, clip, 0, QStringLiteral("target")).id, id);

    // A text clip has no pixels to estimate, and the test environment has no model either way.
    QVERIFY(!dispatcher.applyOne(QStringLiteral("estimate_depth"), {{QStringLiteral("clip"), id}})
                 .value(QStringLiteral("ok")).toBool());
}

// undo_to jumps the undo stack directly; it has to carry the selection across like undo/redo do,
// or a selected clip that the jump removes leaves its index selecting the neighbour.
void McpTest::undoToCarriesTheSelectionById()
{
    AssetLibrary library;
    AppController state(&library);
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    for (int i = 0; i < 2; ++i) {
        drift::Clip clip;
        clip.id = QStringLiteral("clip-%1").arg(i);
        clip.type = drift::ClipType::Video;
        clip.timelineStart = drift::secondsToUs(2.0 * i);
        clip.timelineDuration = drift::secondsToUs(2.0);
        clip.srcOut = clip.timelineDuration;
        state.project()->tracks()[0].clips.append(clip);
    }
    state.project()->ensureTrackIds();

    state.selectClip(0, 0);
    state.deleteSelectedClip(); // history: [delete]
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).id, QStringLiteral("clip-1"));
    state.undo();
    state.selectClip(0, 0);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).id, QStringLiteral("clip-0"));

    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject jumped = dispatcher.applyOne(QStringLiteral("undo_to"), {{QStringLiteral("index"), 1}});
    QVERIFY2(jumped.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(jumped).toJson()));
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.selectionCount(), 0);
    QCOMPARE(state.selectedTrack(), -1);
}

// A batch whose ops all succeed without changing anything used to push an undo step anyway.
void McpTest::applyBatchOfNoOpsAddsNoUndoStep()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    QVERIFY(track >= 0);
    const QString id = state.mcp()->compactClip(track, clip).value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());
    const QString name = state.project()->tracks().at(track).clips.at(clip).name;
    QVERIFY(!name.isEmpty());
    const int steps = state.undoHistory().size();

    drift::mcp::McpDispatcher dispatcher(&state);
    const auto rename = [&](const QString &to) {
        return dispatcher.apply(QJsonObject{
            {QStringLiteral("ops"),
             QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("set_clip_name")},
                                    {QStringLiteral("args"),
                                     QJsonObject{{QStringLiteral("clip"), id}, {QStringLiteral("name"), to}}}}}}});
    };
    QJsonObject batch = rename(name);
    QVERIFY2(batch.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(batch).toJson()));
    QCOMPARE(state.undoHistory().size(), steps);

    batch = rename(QStringLiteral("Renamed"));
    QVERIFY2(batch.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(batch).toJson()));
    QCOMPARE(state.undoHistory().size(), steps + 1);

    // A real change the saved form leaves out still gets its step: an In-only work-area marker is
    // not written to the project file, so clearing it looks like nothing by content alone. The
    // edit revision (bumped by finishEdit) is what catches it.
    state.setPlayheadSeconds(1.0);
    state.markWorkAreaIn();
    QVERIFY(!state.project()->hasWorkArea());
    QVERIFY(state.project()->workAreaInUs() >= 0);
    const int beforeClear = state.undoHistory().size();
    batch = dispatcher.apply(QJsonObject{
        {QStringLiteral("ops"),
         QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("clear_work_area")},
                                {QStringLiteral("args"), QJsonObject{}}}}}});
    QVERIFY2(batch.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(batch).toJson()));
    QVERIFY(state.project()->workAreaInUs() < 0);
    QCOMPARE(state.undoHistory().size(), beforeClear + 1);

    // Setters that used to write unconditionally: repeating the current value is a no-op now.
    const auto applyOp = [&](const QString &tool, const QJsonObject &opArgs) {
        return dispatcher.apply(QJsonObject{
            {QStringLiteral("ops"),
             QJsonArray{QJsonObject{{QStringLiteral("tool"), tool}, {QStringLiteral("args"), opArgs}}}}});
    };
    const QJsonObject area{{QStringLiteral("in"), 0.0}, {QStringLiteral("out"), 1.0}};
    QVERIFY(applyOp(QStringLiteral("set_work_area"), area).value(QStringLiteral("ok")).toBool());
    const int afterArea = state.undoHistory().size();
    QVERIFY(applyOp(QStringLiteral("set_work_area"), area).value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.undoHistory().size(), afterArea);

    QVERIFY(applyOp(QStringLiteral("add_effect"),
                    {{QStringLiteral("clip"), id}, {QStringLiteral("effect"), QStringLiteral("adjust.contrast")}})
                .value(QStringLiteral("ok")).toBool());
    const QJsonObject param{{QStringLiteral("clip"), id}, {QStringLiteral("index"), 0},
                            {QStringLiteral("key"), QStringLiteral("contrast")}, {QStringLiteral("value"), 1.5}};
    QJsonObject set = applyOp(QStringLiteral("set_effect_param"), param);
    QVERIFY2(set.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(set).toJson()));
    const int afterParam = state.undoHistory().size();
    set = applyOp(QStringLiteral("set_effect_param"), param);
    QVERIFY2(set.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(set).toJson()));
    QCOMPARE(state.undoHistory().size(), afterParam);

    // The same for the other setters an agent repeats most: blend mode and text content.
    const QJsonObject blend{{QStringLiteral("clip"), id}, {QStringLiteral("mode"), QStringLiteral("multiply")}};
    QVERIFY(applyOp(QStringLiteral("set_blend_mode"), blend).value(QStringLiteral("ok")).toBool());
    const int afterBlend = state.undoHistory().size();
    QCOMPARE(afterBlend, afterParam + 1);
    QVERIFY(applyOp(QStringLiteral("set_blend_mode"), blend).value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.undoHistory().size(), afterBlend);

    const QJsonObject text{{QStringLiteral("clip"), id}, {QStringLiteral("text"), QStringLiteral("Goodbye")}};
    QVERIFY(applyOp(QStringLiteral("set_text"), text).value(QStringLiteral("ok")).toBool());
    const int afterText = state.undoHistory().size();
    QCOMPARE(afterText, afterBlend + 1);
    QVERIFY(applyOp(QStringLiteral("set_text"), text).value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.undoHistory().size(), afterText);
}

void McpTest::applyBatchStopsAndUndoRevertsPrefix()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    QVERIFY(track >= 0);
    const QString id = state.mcp()->compactClip(track, clip).value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());

    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject batch = dispatcher.apply(QJsonObject{
        {QStringLiteral("ops"),
         QJsonArray{
             QJsonObject{{QStringLiteral("tool"), QStringLiteral("set_duration")},
                         {QStringLiteral("args"),
                          QJsonObject{{QStringLiteral("clip"), id},
                                      {QStringLiteral("duration"), 2.0}}}},
             QJsonObject{{QStringLiteral("tool"), QStringLiteral("not_real")},
                         {QStringLiteral("args"), QJsonObject{}}},
         }},
    });
    QCOMPARE(batch.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(batch.value(QStringLiteral("error")).toString(), QStringLiteral("apply_failed"));
    QCOMPARE(batch.value(QStringLiteral("stopped")).toInt(), 1);
    QCOMPARE(state.mcp()->compactClip(track, clip).value(QStringLiteral("duration")).toDouble(), 2.0);

    QVERIFY(state.undoAvailable());
    state.undo();
    QVERIFY(state.mcp()->compactClip(track, clip).value(QStringLiteral("duration")).toDouble() > 2.0);
}

void McpTest::inspectIsCompact()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject summary = dispatcher.inspect({});
    QVERIFY(summary.value(QStringLiteral("ok")).toBool());
    QVERIFY(summary.contains(QStringLiteral("tracks")));
    QVERIFY(summary.contains(QStringLiteral("overlap")));
    QCOMPARE(summary.value(QStringLiteral("overlap")).toBool(), false);
    QVERIFY(!summary.contains(QStringLiteral("work_in")));
    QVERIFY(!summary.toVariantMap().contains(QStringLiteral("effects")));
    QCOMPARE(summary.value(QStringLiteral("path")).toString(), QString());
    QCOMPARE(summary.value(QStringLiteral("dirty")).toBool(), true);
    QVERIFY(summary.contains(QStringLiteral("background")));
    QVERIFY(summary.contains(QStringLiteral("export")));
    QVERIFY(!summary.contains(QStringLiteral("package")));
    const QJsonObject withClips = dispatcher.inspect({{QStringLiteral("clips"), true}});
    const QJsonArray tracks = withClips.value(QStringLiteral("tracks")).toArray();
    QVERIFY(!tracks.isEmpty());
    QVERIFY(tracks.at(0).toObject().contains(QStringLiteral("items")));
}

// #48: each track row carries the label the timeline shows, which stays put when tracks are added.
void McpTest::inspectLabelsTracksStably()
{
    AssetLibrary library;
    AppController state(&library);
    const auto labels = [&] {
        QStringList out;
        drift::mcp::McpDispatcher dispatcher(&state);
        for (const QJsonValue &row : dispatcher.inspect({}).value(QStringLiteral("tracks")).toArray())
            out.append(row.toObject().value(QStringLiteral("label")).toString());
        return out;
    };
    QCOMPARE(labels(), (QStringList{QStringLiteral("Video 1")}));
    state.addTrack(QStringLiteral("video"));
    state.addTrack(QStringLiteral("audio"));
    // New tracks go on top; the first video track is still "Video 1".
    QCOMPARE(labels(), (QStringList{QStringLiteral("Audio 1"), QStringLiteral("Video 2"), QStringLiteral("Video 1")}));
    QCOMPARE(state.tracks().at(2).number, 1);
    QCOMPARE(state.tracks().at(1).number, 2);
    // Undo and redo bring the numbers back with the tracks.
    state.undo();
    QCOMPARE(labels(), (QStringList{QStringLiteral("Video 2"), QStringLiteral("Video 1")}));
    state.redo();
    QCOMPARE(labels(), (QStringList{QStringLiteral("Audio 1"), QStringLiteral("Video 2"), QStringLiteral("Video 1")}));
}

// #53: wait_idle blocks (serving the event loop) until background work settles or the timeout
// passes, and says what was still running.
void McpTest::waitIdleWaitsForBackgroundWork()
{
    // Before state: if a check fails early, ~JobRegistry waits for the jobs below, which read the flag.
    std::atomic<bool> release{false};
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto waitIdle = [&](const QJsonObject &args) { return dispatcher.applyOne(QStringLiteral("wait_idle"), args); };

    // Nothing running: idle at once.
    QJsonObject reply = waitIdle({});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    QCOMPARE(reply.value(QStringLiteral("idle")).toBool(), true);
    QVERIFY(!reply.contains(QStringLiteral("busy")));

    // A job that ends on its own: the wait returns once it has.
    state.jobRegistry()->start(QStringLiteral("test"), QString(), JobRegistry::Lane::Network,
                               [](JobContext &job) {
                                   QThread::msleep(300);
                                   job.succeed({});
                               });
    reply = waitIdle({{QStringLiteral("timeout"), 10}});
    QCOMPARE(reply.value(QStringLiteral("idle")).toBool(), true);
    QVERIFY(reply.value(QStringLiteral("waited")).toDouble() > 0.0);
    QVERIFY(reply.value(QStringLiteral("waited")).toDouble() < 10.0);

    // One that doesn't: the timeout ends the wait, and the reply says what is still running.
    const QString id = state.jobRegistry()->start(QStringLiteral("test"), QString(), JobRegistry::Lane::Network,
                                                  [&](JobContext &job) {
                                                      while (!release.load() && !job.cancelled())
                                                          QThread::msleep(10);
                                                      job.succeed({});
                                                  });
    reply = waitIdle({{QStringLiteral("timeout"), 0.3}});
    QCOMPARE(reply.value(QStringLiteral("idle")).toBool(), false);
    QVERIFY2(reply.value(QStringLiteral("busy")).toObject().contains(QStringLiteral("jobs")),
             qPrintable(QJsonDocument(reply).toJson()));

    // kinds narrows the wait: the job isn't an export.
    reply = waitIdle({{QStringLiteral("timeout"), 5}, {QStringLiteral("kinds"), QJsonArray{QStringLiteral("export")}}});
    QCOMPARE(reply.value(QStringLiteral("idle")).toBool(), true);
    QVERIFY(reply.value(QStringLiteral("waited")).toDouble() < 1.0);

    // An unknown kind is refused, naming the known ones.
    reply = waitIdle({{QStringLiteral("kinds"), QJsonArray{QStringLiteral("nope")}}});
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    // A job an agent started can be waited on by its kind; a cloud voice job counts as tts.
    const QString transcribing = state.jobRegistry()->start(QStringLiteral("transcribe"), QString(), JobRegistry::Lane::Network,
                                                            [&](JobContext &job) {
                                                                while (!release.load() && !job.cancelled())
                                                                    QThread::msleep(10);
                                                                job.succeed({});
                                                            });
    const QString voicing = state.jobRegistry()->start(QStringLiteral("tts"), QString(), JobRegistry::Lane::Network,
                                                       [&](JobContext &job) {
                                                           while (!release.load() && !job.cancelled())
                                                               QThread::msleep(10);
                                                           job.succeed({});
                                                       });
    reply = waitIdle({{QStringLiteral("timeout"), 0.2},
                      {QStringLiteral("kinds"), QJsonArray{QStringLiteral("transcribe"), QStringLiteral("tts")}}});
    QCOMPARE(reply.value(QStringLiteral("idle")).toBool(), false);
    QCOMPARE(reply.value(QStringLiteral("busy")).toObject().value(QStringLiteral("transcribe")).toInt(), 1);
    QCOMPARE(reply.value(QStringLiteral("busy")).toObject().value(QStringLiteral("tts")).toInt(), 1);

    // Not inside a batch, which holds undo suspended for as long as it runs.
    const QJsonObject batched = dispatcher.apply(
        {{QStringLiteral("ops"), QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("wait_idle")},
                                                        {QStringLiteral("args"), QJsonObject{}}}}}});
    QCOMPARE(batched.value(QStringLiteral("failed")).toObject().value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    // Access being turned off ends the wait at once (the transport waits for this call).
    QTimer::singleShot(0, state.mcp(), [&] { emit state.mcp()->transportStopping(); });
    reply = waitIdle({{QStringLiteral("timeout"), 30}});
    QCOMPARE(reply.value(QStringLiteral("idle")).toBool(), false);
    QVERIFY(reply.value(QStringLiteral("waited")).toDouble() < 5.0);

    release = true;
    QCOMPARE(waitIdle({{QStringLiteral("timeout"), 10}}).value(QStringLiteral("idle")).toBool(), true);
    QCOMPARE(state.jobRegistry()->job(id).value(QStringLiteral("active")).toBool(), false);
}

// The real transport: turning access off while an HTTP call waits (with another request
// pipelined behind it on the same connection) must not deadlock, and a token rotation asked for
// during a call lands once it ends.
void McpTest::transportStopAndRotateDuringAWait()
{
    QTemporaryDir dir;
    qputenv("DRIFT_MCP_SESSION_PATH", dir.filePath(QStringLiteral("s.json")).toUtf8());
    const auto unset = qScopeGuard([] { qunsetenv("DRIFT_MCP_SESSION_PATH"); });
    // Before state: ~JobRegistry waits for the job below, which reads the flag until it returns.
    std::atomic<bool> release{false};
    AssetLibrary library;
    AppController state(&library);
    const auto restart = qScopeGuard([&] { release = true; });
    state.jobRegistry()->start(QStringLiteral("test"), QString(), JobRegistry::Lane::Network, [&](JobContext &job) {
        while (!release.load() && !job.cancelled())
            QThread::msleep(10);
        job.succeed({});
    });

    const auto request = [](const QByteArray &auth, const QJsonObject &body, bool last = false) {
        const QByteArray json = QJsonDocument(body).toJson(QJsonDocument::Compact);
        return "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nAuthorization: " + auth
            + "\r\nContent-Length: " + QByteArray::number(json.size()) + (last ? "\r\nConnection: close" : "")
            + "\r\n\r\n" + json;
    };
    const QJsonObject waitCall = rpc(QStringLiteral("tools/call"),
                                     {{QStringLiteral("name"), QStringLiteral("wait_idle")},
                                      {QStringLiteral("arguments"), QJsonObject{{QStringLiteral("timeout"), 30}}}});
    // Sends `payload` on one connection from its own thread and reads until it closes.
    const auto client = [](quint16 port, QByteArray payload, QByteArray *out, std::atomic<bool> *finished) {
        return QThread::create([=]() {
            QTcpSocket socket;
            socket.connectToHost(QStringLiteral("127.0.0.1"), port);
            if (socket.waitForConnected(2000)) {
                socket.write(payload);
                socket.waitForBytesWritten(2000);
                QElapsedTimer timer;
                timer.start();
                while (socket.state() == QAbstractSocket::ConnectedState && timer.elapsed() < 20000) {
                    if (socket.waitForReadyRead(100))
                        *out += socket.readAll();
                }
                *out += socket.readAll();
            }
            *finished = true;
        });
    };

    // Stop during the wait, with a ping pipelined behind it.
    state.mcp()->setEnabled(true);
    QVERIFY2(state.mcp()->running(), qPrintable(state.mcp()->error()));
    const QByteArray auth = "Bearer " + state.mcp()->token().toUtf8();
    QByteArray replies;
    std::atomic<bool> finished{false};
    QThread *first = client(quint16(state.mcp()->port()),
                            request(auth, waitCall) + request(auth, rpc(QStringLiteral("ping"), {}, 2)), &replies, &finished);
    // Once the call is under way: from inside its wait, the stop has to be deferred.
    QMetaObject::Connection started = connect(state.mcp(), &McpController::toolCallStarted, state.mcp(), [&] {
        QObject::disconnect(started);
        QTimer::singleShot(0, state.mcp(), [&] { state.mcp()->setEnabled(false); });
    });
    first->start();
    // Joined however the test ends: the thread writes to locals.
    const auto joinFirst = qScopeGuard([&] {
        first->wait(25000);
        delete first;
    });
    QElapsedTimer stopTimer;
    stopTimer.start();
    QTRY_VERIFY_WITH_TIMEOUT(finished.load(), 15000);
    QVERIFY2(stopTimer.elapsed() < 10000, "the wait should end as soon as access is turned off");
    QTRY_VERIFY_WITH_TIMEOUT(!state.mcp()->running(), 5000);
    QObject::disconnect(started);
    QVERIFY2(replies.contains("idle"), qPrintable(QString::number(replies.size()) + QLatin1Char(' ') + QString::fromUtf8(replies.left(600))));

    // Rotate during a call: it lands once the call has ended, and only the new token works.
    state.mcp()->setEnabled(true);
    QVERIFY2(state.mcp()->running(), qPrintable(state.mcp()->error()));
    const QString oldToken = state.mcp()->token();
    replies.clear();
    finished = false;
    QThread *second = client(quint16(state.mcp()->port()),
                             request("Bearer " + oldToken.toUtf8(), waitCall, true), &replies, &finished);
    started = connect(state.mcp(), &McpController::toolCallStarted, state.mcp(), [&] {
        QObject::disconnect(started);
        QTimer::singleShot(0, state.mcp(), [&] { state.mcp()->rotateToken(); });
    });
    second->start();
    const auto joinSecond = qScopeGuard([&] {
        second->wait(25000);
        delete second;
    });
    QTRY_VERIFY_WITH_TIMEOUT(finished.load(), 15000);
    QVERIFY2(replies.contains("idle"), replies.constData());
    QTRY_VERIFY_WITH_TIMEOUT(state.mcp()->token() != oldToken, 5000);
    QVERIFY(state.mcp()->running());
    int status = 0;
    httpPost(quint16(state.mcp()->port()), "Bearer " + oldToken.toUtf8(),
             QJsonDocument(rpc(QStringLiteral("ping"))).toJson(QJsonDocument::Compact), &status);
    QCOMPARE(status, 401);
    httpPost(quint16(state.mcp()->port()), "Bearer " + state.mcp()->token().toUtf8(),
             QJsonDocument(rpc(QStringLiteral("ping"))).toJson(QJsonDocument::Compact), &status);
    QCOMPARE(status, 200);
    state.mcp()->setEnabled(false);
}

// A text video fill is set by bin asset id: the id is checked, the bin counts the use (so the asset is
// neither "unused" nor removable) and list_missing_media reports it when its file is gone.
void McpTest::textVideoFillReferencesABinAsset()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    drift::Project &project = *state.project();
    const auto addAsset = [&](const QString &id, drift::MediaKind kind) {
        drift::MediaAsset media;
        media.id = id;
        media.name = id + QStringLiteral(".mp4");
        media.kind = kind;
        media.path = QStringLiteral("/gone/") + media.name;
        media.durationUs = drift::secondsToUs(4.0);
        project.assets().insert(id, media);
        project.assetOrder().append(id);
    };
    addAsset(QStringLiteral("loop"), drift::MediaKind::Video);
    addAsset(QStringLiteral("song"), drift::MediaKind::Audio);
    library.syncToProject();

    const QString clip = dispatcher.applyOne(QStringLiteral("add_text"),
                                             {{QStringLiteral("text"), QStringLiteral("Hi")}, {QStringLiteral("at"), 0.0}})
                             .value(QStringLiteral("id")).toString();
    const auto setFill = [&](const QString &asset) {
        return dispatcher.applyOne(
            QStringLiteral("set_text_layer"),
            {{QStringLiteral("clip"), clip}, {QStringLiteral("id"), QStringLiteral("fill")},
             {QStringLiteral("layer"),
              QJsonObject{{QStringLiteral("paint"),
                           QJsonObject{{QStringLiteral("kind"), QStringLiteral("texture")},
                                       {QStringLiteral("texture"), QJsonObject{{QStringLiteral("source"), QStringLiteral("video")},
                                                                               {QStringLiteral("asset"), asset}}}}}}}});
    };
    QCOMPARE(setFill(QStringLiteral("nope")).value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QCOMPARE(setFill(QStringLiteral("song")).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    const QJsonObject set = setFill(QStringLiteral("loop"));
    QVERIFY2(set.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(set).toJson(QJsonDocument::Compact)));

    const drift::Clip *text = nullptr;
    for (const drift::Track &track : project.tracks())
        for (const drift::Clip &c : track.clips)
            if (c.id == clip)
                text = &c;
    QVERIFY(text);
    const drift::TextShadingLayer *fill = drift::findTextLayer(text->textStyle.layers, QStringLiteral("fill"));
    QVERIFY(fill && drift::videoFillOf(*fill));
    QCOMPARE(fill->paint.texture.assetId, QStringLiteral("loop"));
    QVERIFY(fill->paint.texture.path.isEmpty());
    QCOMPARE(project.textureSourcePath(fill->paint.texture), QStringLiteral("/gone/loop.mp4"));

    const QJsonObject missing = dispatcher.applyOne(QStringLiteral("list_missing_media"), {});
    bool listed = false;
    for (const QJsonValue &v : missing.value(QStringLiteral("missing")).toArray()) {
        if (v.toObject().value(QStringLiteral("asset")).toString() == QLatin1String("loop")) {
            listed = true;
            QCOMPARE(v.toObject().value(QStringLiteral("clips")).toInt(), 1);
        }
    }
    QVERIFY(listed);
    QCOMPARE(state.clipCountsByAsset().value(QStringLiteral("loop")), 1);
    QCOMPARE(state.clipCountForAsset(library.indexOfId(QStringLiteral("loop"))), 1);
    QVERIFY(!state.removeAsset(library.indexOfId(QStringLiteral("loop"))));
}

// #55: list_missing_media names what's gone; relink_media points a moved folder (or files found by
// name) at their new place, assets and clips and masks alike, in one undo step.
void McpTest::relinkMediaMovesAFolder()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString oldRoot = dir.filePath(QStringLiteral("old"));
    const QString newRoot = dir.filePath(QStringLiteral("new"));
    QVERIFY(QDir().mkpath(newRoot + QStringLiteral("/shots")));
    QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("search/deep"))));
    const auto touch = [](const QString &path, int bytes) {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(bytes, 'x'));
    };
    touch(newRoot + QStringLiteral("/shots/a.mp4"), 10);
    touch(newRoot + QStringLiteral("/shots/b.mp4"), 10);
    touch(newRoot + QStringLiteral("/mask.png"), 10);
    touch(dir.filePath(QStringLiteral("search/deep/d.mp4")), 7);
    // A folder where c.mp4 would be is not its file: c stays missing.
    QVERIFY(QDir().mkpath(newRoot + QStringLiteral("/shots/c.mp4")));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    drift::Project &project = *state.project();
    drift::Track video{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    video.id = QStringLiteral("v");
    const auto addAsset = [&](const QString &id, const QString &path, bool used) {
        drift::MediaAsset media;
        media.id = id;
        media.name = QFileInfo(path).fileName();
        media.kind = drift::MediaKind::Video;
        media.path = path;
        media.durationUs = drift::secondsToUs(4.0);
        project.assets().insert(id, media);
        project.assetOrder().append(id);
        if (!used)
            return;
        drift::Clip clip;
        clip.id = QStringLiteral("clip-") + id;
        clip.type = drift::ClipType::Video;
        clip.assetId = id;
        clip.path = path;
        clip.timelineStart = drift::secondsToUs(4.0 * video.clips.size());
        clip.timelineDuration = drift::secondsToUs(4.0);
        clip.srcOut = clip.timelineDuration;
        if (id == QLatin1String("a"))
            clip.mask.mediaPath = oldRoot + QStringLiteral("/mask.png");
        video.clips.append(clip);
    };
    addAsset(QStringLiteral("a"), oldRoot + QStringLiteral("/shots/a.mp4"), true);
    addAsset(QStringLiteral("b"), oldRoot + QStringLiteral("/shots/b.mp4"), true);
    addAsset(QStringLiteral("c"), oldRoot + QStringLiteral("/shots/c.mp4"), false); // not under new/
    addAsset(QStringLiteral("d"), dir.filePath(QStringLiteral("gone/d.mp4")), false);
    project.tracks() = {video};
    library.syncToProject();

    QJsonObject reply = dispatcher.applyOne(QStringLiteral("list_missing_media"), {});
    QCOMPARE(reply.value(QStringLiteral("n")).toInt(), 4);
    QCOMPARE(reply.value(QStringLiteral("missing")).toArray().at(0).toObject().value(QStringLiteral("clips")).toInt(), 1);

    // A dry run changes nothing.
    const QJsonObject move{{QStringLiteral("from"), oldRoot}, {QStringLiteral("to"), newRoot}};
    QJsonObject dry = move;
    dry.insert(QStringLiteral("dry_run"), true);
    reply = dispatcher.applyOne(QStringLiteral("relink_media"), dry);
    QCOMPARE(reply.value(QStringLiteral("n")).toInt(), 3); // a.mp4 and b.mp4 (assets and clips share them), the mask
    QCOMPARE(project.asset(QStringLiteral("a"))->path, oldRoot + QStringLiteral("/shots/a.mp4"));

    const int steps = int(state.undoHistory().size());
    reply = dispatcher.applyOne(QStringLiteral("relink_media"), move);
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    QCOMPARE(project.asset(QStringLiteral("a"))->path, newRoot + QStringLiteral("/shots/a.mp4"));
    QCOMPARE(project.asset(QStringLiteral("b"))->path, newRoot + QStringLiteral("/shots/b.mp4"));
    QCOMPARE(project.tracks().at(0).clips.at(0).path, newRoot + QStringLiteral("/shots/a.mp4"));
    QCOMPARE(project.tracks().at(0).clips.at(0).mask.mediaPath, newRoot + QStringLiteral("/mask.png"));
    QCOMPARE(project.asset(QStringLiteral("c"))->path, oldRoot + QStringLiteral("/shots/c.mp4"));
    QCOMPARE(reply.value(QStringLiteral("still_missing")).toArray().size(), 1);
    QCOMPARE(int(state.undoHistory().size()), steps + 1);
    QCOMPARE(dispatcher.applyOne(QStringLiteral("list_missing_media"), {}).value(QStringLiteral("n")).toInt(), 2);

    // Found by name under a folder.
    reply = dispatcher.applyOne(QStringLiteral("relink_media"), {{QStringLiteral("search_dir"), dir.filePath(QStringLiteral("search"))}});
    QCOMPARE(project.asset(QStringLiteral("d"))->path, dir.filePath(QStringLiteral("search/deep/d.mp4")));
    QCOMPARE(reply.value(QStringLiteral("still_missing")).toArray().size(), 1); // c: no file of that name

    // One step each: undo puts the folder move back.
    state.undo();
    state.undo();
    QCOMPARE(project.asset(QStringLiteral("a"))->path, oldRoot + QStringLiteral("/shots/a.mp4"));

    // Not onto a file another asset already uses, nor one of another size than the file was.
    project.assets()[QStringLiteral("b")].sourceSize = 99;
    {
        drift::MediaAsset dup = *project.asset(QStringLiteral("a"));
        dup.id = QStringLiteral("dup");
        dup.path = newRoot + QStringLiteral("/shots/a.mp4");
        project.assets().insert(dup.id, dup);
        project.assetOrder().append(dup.id);
    }
    reply = dispatcher.applyOne(QStringLiteral("relink_media"), dry);
    QCOMPARE(reply.value(QStringLiteral("n")).toInt(), 1); // the mask only
    QStringList reasons;
    for (const QJsonValue &row : reply.value(QStringLiteral("still_missing")).toArray())
        reasons.append(row.toObject().value(QStringLiteral("reason")).toString());
    QVERIFY2(reasons.join(QLatin1Char('|')).contains(QStringLiteral("another asset")), qPrintable(reasons.join(QLatin1Char('|'))));
    QVERIFY2(reasons.join(QLatin1Char('|')).contains(QStringLiteral("same size")), qPrintable(reasons.join(QLatin1Char('|'))));

    // A root as from ("/", or the drive on Windows): the whole tree, mirrored under to.
    const QString fsRoot = oldRoot.left(oldRoot.indexOf(QLatin1Char('/')) + 1);
    const QString mirror = dir.filePath(QStringLiteral("mirror"));
    const QString mirroredOld = mirror + QLatin1Char('/') + oldRoot.mid(fsRoot.size());
    QVERIFY(QDir().mkpath(mirroredOld + QStringLiteral("/shots")));
    touch(mirroredOld + QStringLiteral("/shots/c.mp4"), 10);
    reply = dispatcher.applyOne(QStringLiteral("relink_media"), {{QStringLiteral("from"), fsRoot},
                                                                 {QStringLiteral("to"), mirror},
                                                                 {QStringLiteral("dry_run"), true}});
    QVERIFY(reply.value(QStringLiteral("matched")).toInt() > 0);
    bool mirrored = false;
    for (const QJsonValue &row : reply.value(QStringLiteral("relinked")).toArray())
        mirrored = mirrored || row.toObject().value(QStringLiteral("to")).toString() == mirroredOld + QStringLiteral("/shots/c.mp4");
    QVERIFY2(mirrored, qPrintable(QJsonDocument(reply).toJson()));

    // A from that names nothing in the project says so.
    reply = dispatcher.applyOne(QStringLiteral("relink_media"), {{QStringLiteral("from"), dir.filePath(QStringLiteral("elsewhere"))},
                                                                 {QStringLiteral("to"), newRoot}});
    QCOMPARE(reply.value(QStringLiteral("matched")).toInt(), 0);

    // A locked track holding one of the clips refuses the whole relink.
    for (int t = 0; t < project.tracks().size(); ++t)
        project.tracks()[t].locked = true;
    reply = dispatcher.applyOne(QStringLiteral("relink_media"), move);
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("locked"));
    QCOMPARE(project.tracks().at(0).clips.at(0).mask.mediaPath, oldRoot + QStringLiteral("/mask.png"));
    for (int t = 0; t < project.tracks().size(); ++t)
        project.tracks()[t].locked = false;

    // Relative paths, or the same place twice, are refused.
    QCOMPARE(dispatcher.applyOne(QStringLiteral("relink_media"), {{QStringLiteral("from"), QStringLiteral("old")}, {QStringLiteral("to"), newRoot}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("relink_media"), {{QStringLiteral("from"), newRoot}, {QStringLiteral("to"), newRoot + QLatin1Char('/')}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    // Two missing files of one name and the same size, and one such file found: it can't be told
    // to be either's, so neither takes it. Once the sizes differ, the one that fits does.
    QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("twins"))));
    touch(dir.filePath(QStringLiteral("twins/twin.mov")), 5);
    for (const auto &[id, path] : {std::pair{QStringLiteral("twin1"), dir.filePath(QStringLiteral("old1/twin.mov"))},
                                   std::pair{QStringLiteral("twin2"), dir.filePath(QStringLiteral("old2/twin.mov"))}}) {
        drift::MediaAsset twin;
        twin.id = id;
        twin.name = QStringLiteral("twin.mov");
        twin.kind = drift::MediaKind::Video;
        twin.path = path;
        twin.sourceSize = 5;
        project.assets().insert(id, twin);
        project.assetOrder().append(id);
    }
    const QJsonObject twins{{QStringLiteral("search_dir"), dir.filePath(QStringLiteral("twins"))}, {QStringLiteral("dry_run"), true}};
    reply = dispatcher.applyOne(QStringLiteral("relink_media"), twins);
    QCOMPARE(reply.value(QStringLiteral("n")).toInt(), 0);
    int sameSize = 0;
    for (const QJsonValue &row : reply.value(QStringLiteral("still_missing")).toArray())
        if (row.toObject().value(QStringLiteral("reason")).toString().contains(QStringLiteral("same name and size")))
            ++sameSize;
    QCOMPARE(sameSize, 2);
    project.assets()[QStringLiteral("twin2")].sourceSize = 6;
    reply = dispatcher.applyOne(QStringLiteral("relink_media"), twins);
    QCOMPARE(reply.value(QStringLiteral("n")).toInt(), 1);
    QCOMPARE(reply.value(QStringLiteral("relinked")).toArray().at(0).toObject().value(QStringLiteral("from")).toString(),
             dir.filePath(QStringLiteral("old1/twin.mov")));

    // Both ways at once, or neither, is refused.
    QCOMPARE(dispatcher.applyOne(QStringLiteral("relink_media"), {}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QJsonObject both = move;
    both.insert(QStringLiteral("search_dir"), dir.path());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("relink_media"), both).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
}

namespace {

// Four 2 s clips of one 10 s asset, back to back on track 0; returns their ids.
QStringList fourClips(AssetLibrary &library, AppController &state, drift::mcp::McpDispatcher &dispatcher)
{
    drift::MediaAsset media;
    media.name = QStringLiteral("shot.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(10.0);
    state.project()->addAsset(media);
    library.syncToProject();
    QStringList ids;
    for (int i = 0; i < 4; ++i) {
        QJsonObject args{{QStringLiteral("asset"), 0}, {QStringLiteral("in"), i * 2.0}, {QStringLiteral("out"), i * 2.0 + 2.0}};
        if (ids.isEmpty())
            args.insert(QStringLiteral("at"), 0.0);
        else
            args.insert(QStringLiteral("after"), ids.last());
        ids.append(dispatcher.applyOne(QStringLiteral("insert_clip"), args).value(QStringLiteral("id")).toString());
    }
    return ids;
}

QJsonObject op(const QString &tool, const QJsonObject &args)
{
    return {{QStringLiteral("tool"), tool}, {QStringLiteral("args"), args}};
}

} // namespace

// #56: atomic:true puts the project back as it was when any op fails, with no undo step.
void McpTest::applyAtomicRollsBack()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QStringList ids = fourClips(library, state, dispatcher);
    const QString before = state.project()->contentHash();
    const int steps = int(state.undoHistory().size());
    const bool dirty = state.projectFile()->hasUnsavedChanges();

    // The second op fails: the split the first one made is undone too.
    QJsonObject reply = dispatcher.apply(
        {{QStringLiteral("atomic"), true},
         {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("split_clip"), {{QStringLiteral("clip"), ids.at(0)}, {QStringLiteral("at"), 1.0}}),
                                            op(QStringLiteral("move_clip"), {{QStringLiteral("clip"), QStringLiteral("no-such-clip")}, {QStringLiteral("at"), 3.0}})}}});
    QCOMPARE(reply.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("apply_failed"));
    QCOMPARE(reply.value(QStringLiteral("stopped")).toInt(), 1);
    QCOMPARE(reply.value(QStringLiteral("rolled_back")).toBool(), true);
    QCOMPARE(state.project()->contentHash(), before);
    QCOMPARE(int(state.undoHistory().size()), steps);
    QCOMPARE(state.projectFile()->hasUnsavedChanges(), dirty);
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 4);

    // All ops succeed: applied, as one undo step.
    reply = dispatcher.apply(
        {{QStringLiteral("atomic"), true},
         {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("split_clip"), {{QStringLiteral("clip"), ids.at(0)}, {QStringLiteral("at"), 1.0}}),
                                            op(QStringLiteral("split_clip"), {{QStringLiteral("clip"), ids.at(1)}, {QStringLiteral("at"), 3.0}})}}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    QVERIFY(!reply.contains(QStringLiteral("rolled_back")));
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 6);
    QCOMPARE(int(state.undoHistory().size()), steps + 1);

    // An op whose effects reach outside the project can't be part of one; nothing runs.
    const QString split = state.project()->contentHash();
    reply = dispatcher.apply(
        {{QStringLiteral("atomic"), true},
         {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("split_clip"), {{QStringLiteral("clip"), ids.at(2)}, {QStringLiteral("at"), 5.0}}),
                                            op(QStringLiteral("save_project"), {{QStringLiteral("path"), QStringLiteral("/tmp/x.drift")}})}}});
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(reply.value(QStringLiteral("detail")).toString().contains(QStringLiteral("save_project")));
    QCOMPARE(state.project()->contentHash(), split);
    // Nor a clipboard, a file written later or another export.
    for (const QString &tool : {QStringLiteral("copy_selection"), QStringLiteral("freeze_frame"),
                                QStringLiteral("export_with_preset"), QStringLiteral("save_text_preset"),
                                QStringLiteral("set_asset_rotation")}) {
        reply = dispatcher.apply({{QStringLiteral("atomic"), true}, {QStringLiteral("ops"), QJsonArray{op(tool, {})}}});
        QVERIFY2(reply.value(QStringLiteral("detail")).toString().contains(tool), qPrintable(tool));
    }

    // A clean project stays clean; a move that worked before the failure leaves no undo step;
    // the selection comes back.
    state.projectFile()->setDirty(false);
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    state.selectClip(0, 2);
    const QString selected = state.project()->tracks().at(0).clips.at(2).id;
    // With overlap on, move_clip takes the timeline's own move, which wraps its edit in a macro.
    state.setAllowClipOverlap(true);
    const int stepsNow = int(state.undoHistory().size());
    reply = dispatcher.apply(
        {{QStringLiteral("atomic"), true},
         {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("select_clip"), {{QStringLiteral("clip"), ids.at(3)}}),
                                            op(QStringLiteral("move_clip"), {{QStringLiteral("clip"), ids.at(3)}, {QStringLiteral("at"), 20.0}}),
                                            op(QStringLiteral("move_clip"), {{QStringLiteral("clip"), QStringLiteral("gone")}, {QStringLiteral("at"), 1.0}})}}});
    QCOMPARE(reply.value(QStringLiteral("rolled_back")).toBool(), true);
    QCOMPARE(state.project()->contentHash(), split);
    QCOMPARE(int(state.undoHistory().size()), stepsNow);
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QCOMPARE(state.selection().size(), 1);
    QCOMPARE(state.selection().constFirst().clip, 2);
    QCOMPARE(state.project()->tracks().at(0).clips.at(2).id, selected);
    state.setAllowClipOverlap(false);

    // Not inside another open batch, which a rollback would also undo.
    state.mcp()->beginBatch();
    reply = dispatcher.apply({{QStringLiteral("atomic"), true},
                              {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("split_clip"), {{QStringLiteral("clip"), ids.at(2)}, {QStringLiteral("at"), 5.0}})}}});
    const QJsonObject dry = dispatcher.apply({{QStringLiteral("atomic"), true}, {QStringLiteral("dry_run"), true},
                                              {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("split_clip"), {{QStringLiteral("clip"), ids.at(2)}, {QStringLiteral("at"), 5.0}})}}});
    state.mcp()->endBatch(QStringLiteral("outer"), false);
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("conflict"));
    QCOMPARE(dry.value(QStringLiteral("error")).toString(), QStringLiteral("conflict"));
    // Once the outer batch ended, nothing is open (a multicam session would count too).
    QVERIFY(!state.mcp()->editOpen());
    QCOMPARE(state.project()->contentHash(), split);
}

// #56: dry_run:true checks every op's args and the clips, assets and tracks it names, changing
// nothing.
void McpTest::applyDryRunChecksWithoutChanging()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QStringList ids = fourClips(library, state, dispatcher);
    const QString before = state.project()->contentHash();
    const int steps = int(state.undoHistory().size());

    QJsonObject reply = dispatcher.apply(
        {{QStringLiteral("dry_run"), true},
         {QStringLiteral("ops"),
          QJsonArray{op(QStringLiteral("split_clip"), {{QStringLiteral("clip"), ids.at(0)}, {QStringLiteral("at"), 1.0}}),
                     op(QStringLiteral("move_clip"), {{QStringLiteral("clip"), QStringLiteral("no-such-clip")}, {QStringLiteral("at"), 3.0}}),
                     op(QStringLiteral("no_such_op"), {}),
                     op(QStringLiteral("delete_clips"), {{QStringLiteral("clips"), QJsonArray{ids.at(1), QStringLiteral("gone")}}}),
                     op(QStringLiteral("place_clip"), {{QStringLiteral("asset"), 7}, {QStringLiteral("at"), 0.0}}),
                     op(QStringLiteral("set_track"), {{QStringLiteral("track"), 9}, {QStringLiteral("muted"), true}}),
                     op(QStringLiteral("split_clip"), {{QStringLiteral("clip"), ids.at(0)}, {QStringLiteral("at"), QStringLiteral("soon")}})}}});
    QCOMPARE(reply.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("dry_run_failed"));
    QCOMPARE(reply.value(QStringLiteral("n")).toInt(), 7);
    QList<int> failing;
    QHash<int, QString> errors;
    for (const QJsonValue &row : reply.value(QStringLiteral("problems")).toArray()) {
        failing.append(row.toObject().value(QStringLiteral("i")).toInt());
        errors.insert(failing.last(), row.toObject().value(QStringLiteral("error")).toString());
    }
    QCOMPARE(failing, (QList<int>{1, 2, 3, 4, 5, 6}));
    QCOMPARE(errors.value(1), QStringLiteral("not_found"));
    QCOMPARE(errors.value(2), QStringLiteral("unknown_op"));
    QCOMPARE(errors.value(3), QStringLiteral("not_found"));
    QCOMPARE(errors.value(4), QStringLiteral("not_found"));
    QCOMPARE(errors.value(5), QStringLiteral("not_found"));
    QCOMPARE(errors.value(6), QStringLiteral("bad_args"));
    QCOMPARE(state.project()->contentHash(), before);
    QCOMPARE(int(state.undoHistory().size()), steps);

    // A track to add a new one at, not one that has to exist; a batch-only refusal; an atomic
    // refusal; an ignored key.
    reply = dispatcher.apply(
        {{QStringLiteral("dry_run"), true},
         {QStringLiteral("atomic"), true},
         {QStringLiteral("ops"),
          QJsonArray{op(QStringLiteral("place_clip"), {{QStringLiteral("asset"), 0}, {QStringLiteral("new_track"), true},
                                                       {QStringLiteral("track"), int(state.project()->tracks().size())}}),
                     op(QStringLiteral("get_waveform"), {{QStringLiteral("clip"), ids.at(0)}, {QStringLiteral("image"), true}}),
                     op(QStringLiteral("save_project"), {}),
                     op(QStringLiteral("split_clip"), {{QStringLiteral("clip"), ids.at(0)}, {QStringLiteral("at"), 1.0},
                                                       {QStringLiteral("bogus"), 1}})}}});
    failing.clear();
    for (const QJsonValue &row : reply.value(QStringLiteral("problems")).toArray())
        failing.append(row.toObject().value(QStringLiteral("i")).toInt());
    QCOMPARE(failing, (QList<int>{1, 2, 3}));
    QVERIFY(!reply.contains(QStringLiteral("ignored")));
    // new_track only exempts the ops that take it; elsewhere a track past the end is still one.
    reply = dispatcher.apply({{QStringLiteral("dry_run"), true},
                              {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("split_clip"),
                                                                    {{QStringLiteral("track"), 99}, {QStringLiteral("index"), 0},
                                                                     {QStringLiteral("at"), 1.0}})}}});
    QCOMPARE(reply.value(QStringLiteral("problems")).toArray().at(0).toObject().value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    // Numeric strings and unknown keys are both rejected.
    reply = dispatcher.apply({{QStringLiteral("dry_run"), true},
                              {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("split_clip"),
                                                                    {{QStringLiteral("track"), QStringLiteral("99")},
                                                                     {QStringLiteral("index"), QStringLiteral("0")}, {QStringLiteral("at"), 1.0}}),
                                                                 op(QStringLiteral("add_track"), {{QStringLiteral("type"), QStringLiteral("video")},
                                                                                                  {QStringLiteral("clip"), QStringLiteral("gone")}})}}});
    QCOMPARE(reply.value(QStringLiteral("problems")).toArray().size(), 2);
    QCOMPARE(reply.value(QStringLiteral("problems")).toArray().at(0).toObject().value(QStringLiteral("i")).toInt(), 0);
    QCOMPARE(state.project()->contentHash(), before);
    // As the ops read them: a padded id resolves, a negative destination track doesn't.
    reply = dispatcher.apply({{QStringLiteral("dry_run"), true},
                              {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("split_clip"),
                                                                    {{QStringLiteral("clip"), QStringLiteral(" ") + ids.at(0) + QStringLiteral(" ")},
                                                                     {QStringLiteral("at"), 1.0}}),
                                                                 op(QStringLiteral("move_to_track"),
                                                                    {{QStringLiteral("clip"), ids.at(0)}, {QStringLiteral("to_track"), -1}}),
                                                                 op(QStringLiteral("remove_track"), {{QStringLiteral("track"), -1}}),
                                                                 op(QStringLiteral("delete_clips"),
                                                                    {{QStringLiteral("clips"), QJsonArray{QStringLiteral(" ") + ids.at(1)}}})}}});
    QCOMPARE(reply.value(QStringLiteral("problems")).toArray().size(), 2);
    QCOMPARE(reply.value(QStringLiteral("problems")).toArray().at(0).toObject().value(QStringLiteral("i")).toInt(), 1);
    QCOMPARE(reply.value(QStringLiteral("problems")).toArray().at(1).toObject().value(QStringLiteral("i")).toInt(), 2);
    QCOMPARE(dispatcher.applyOne(QStringLiteral("remove_track"), {{QStringLiteral("track"), -1}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("move_to_track"), {{QStringLiteral("clip"), ids.at(0)}, {QStringLiteral("to_track"), -1}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QCOMPARE(state.project()->contentHash(), before);

    // A clean batch passes, still changing nothing.
    reply = dispatcher.apply(
        {{QStringLiteral("dry_run"), true},
         {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("split_clip"), {{QStringLiteral("clip"), ids.at(0)}, {QStringLiteral("at"), 1.0}})}}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    QCOMPARE(reply.value(QStringLiteral("dry_run")).toBool(), true);
    QCOMPARE(state.project()->contentHash(), before);
}

namespace {

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QJsonObject firstItemOfKind(const QJsonObject &inspect, const QString &kind)
{
    const QJsonArray tracks = inspect.value(QStringLiteral("tracks")).toArray();
    for (const QJsonValue &t : tracks) {
        const QJsonArray items = t.toObject().value(QStringLiteral("items")).toArray();
        for (const QJsonValue &item : items) {
            if (item.toObject().value(QStringLiteral("kind")).toString() == kind)
                return item.toObject();
        }
    }
    return {};
}

int serialisedSize(const QJsonObject &o)
{
    return QJsonDocument(o).toJson(QJsonDocument::Compact).size();
}

} // namespace

void McpTest::inspectDetailRowIsCompact()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    QVERIFY(dispatcher.applyOne(QStringLiteral("add_text"),
                                {{QStringLiteral("text"), QStringLiteral("Hello")},
                                 {QStringLiteral("at"), 0.0}})
                .value(QStringLiteral("ok"))
                .toBool());
    const QJsonArray shapes = dispatcher.applyOne(QStringLiteral("list_shapes"), {})
                                  .value(QStringLiteral("shapes"))
                                  .toArray();
    if (!shapes.isEmpty()) {
        QVERIFY(dispatcher.applyOne(QStringLiteral("add_shape"),
                                    {{QStringLiteral("shape"),
                                      shapes.at(0).toObject().value(QStringLiteral("id")).toString()},
                                     {QStringLiteral("at"), 10.0}})
                    .value(QStringLiteral("ok"))
                    .toBool());
    }
    drift::Track videoTrack{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Clip video;
    video.id = QStringLiteral("plain-video");
    video.type = drift::ClipType::Video;
    video.name = QStringLiteral("clip.mp4");
    video.path = QStringLiteral("/nonexistent/clip.mp4");
    video.timelineStart = drift::secondsToUs(20.0);
    video.timelineDuration = drift::secondsToUs(5.0);
    video.srcOut = drift::secondsToUs(5.0);
    videoTrack.clips.append(video);
    state.project()->tracks().append(videoTrack);

    const QJsonObject inspect = dispatcher.inspect(
        {{QStringLiteral("clips"), true}, {QStringLiteral("detail"), true}});
    QVERIFY(inspect.value(QStringLiteral("ok")).toBool());

    const QJsonObject text = firstItemOfKind(inspect, QStringLiteral("text"));
    QVERIFY(!text.isEmpty());
    QVERIFY(text.contains(QStringLiteral("textStyle")));
    QVERIFY(text.contains(QStringLiteral("textContent")));
    QVERIFY(!text.contains(QStringLiteral("shapeStyle")));
    QVERIFY(!text.contains(QStringLiteral("mask")));
    QVERIFY(!text.contains(QStringLiteral("stabilizeMode")));
    QVERIFY(!text.contains(QStringLiteral("stabilized")));
    QVERIFY(!text.contains(QStringLiteral("filmstripPath")));
    QVERIFY(!text.contains(QStringLiteral("thumbnailPath")));
    QVERIFY(!text.contains(QStringLiteral("canFaceTrack")));
    QVERIFY(!text.contains(QStringLiteral("keyframes")));
    QVERIFY(!text.contains(QStringLiteral("animated")));
    QVERIFY(!text.contains(QStringLiteral("reverse")));
    QVERIFY(!text.contains(QStringLiteral("fadeInShape")));
    QVERIFY(!text.contains(QStringLiteral("fadeOutShape")));
    const QJsonObject transform = text.value(QStringLiteral("transform")).toObject();
    for (const char *key : {"positionX", "positionY", "scaleX", "scaleY", "frameW", "frameH", "rotation", "opacity"})
        QVERIFY2(transform.contains(QLatin1String(key)), key);

    const QJsonObject plain = firstItemOfKind(inspect, QStringLiteral("video"));
    QVERIFY(!plain.isEmpty());
    QVERIFY(!plain.contains(QStringLiteral("textStyle")));
    QVERIFY(!plain.contains(QStringLiteral("textContent")));
    QVERIFY(plain.contains(QStringLiteral("transform")));
    QVERIFY2(serialisedSize(plain) < 1000, qPrintable(QString::number(serialisedSize(plain))));
    QVERIFY2(serialisedSize(text) < 1600, qPrintable(QString::number(serialisedSize(text))));

    if (!shapes.isEmpty()) {
        const QJsonObject shape = firstItemOfKind(inspect, QStringLiteral("shape"));
        QVERIFY(!shape.isEmpty());
        QVERIFY(shape.contains(QStringLiteral("shapeStyle")));
        QVERIFY(!shape.contains(QStringLiteral("textStyle")));
    }

    const QJsonObject verbose = dispatcher.inspect({{QStringLiteral("clips"), true},
                                                    {QStringLiteral("detail"), true},
                                                    {QStringLiteral("verbose"), true}});
    const QJsonObject full = firstItemOfKind(verbose, QStringLiteral("text"));
    QVERIFY(full.contains(QStringLiteral("keyframes")));
    QVERIFY(full.contains(QStringLiteral("shapeStyle")));
    QVERIFY(full.contains(QStringLiteral("stabilizeMode")));
    QVERIFY(full.contains(QStringLiteral("filmstripPath")));
    QVERIFY(!full.contains(QStringLiteral("transform")));
}

void McpTest::inspectClipAndTrackFilters()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject a = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 0.0}});
    QVERIFY(a.value(QStringLiteral("ok")).toBool());
    const QJsonObject b = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("B")}, {QStringLiteral("at"), 10.0}});
    QVERIFY(b.value(QStringLiteral("ok")).toBool());
    const QString idB = b.value(QStringLiteral("id")).toString();
    QVERIFY(!idB.isEmpty());

    const QJsonObject one = dispatcher.inspect({{QStringLiteral("clip"), idB}});
    QVERIFY(one.value(QStringLiteral("ok")).toBool());
    const QJsonArray tracks = one.value(QStringLiteral("tracks")).toArray();
    QCOMPARE(tracks.size(), 1);
    const QJsonArray items = tracks.at(0).toObject().value(QStringLiteral("items")).toArray();
    QCOMPARE(items.size(), 1);
    const QJsonObject row = items.at(0).toObject();
    QCOMPARE(row.value(QStringLiteral("id")).toString(), idB);
    QVERIFY(row.contains(QStringLiteral("textStyle")));
    QVERIFY(row.contains(QStringLiteral("transform")));
    QCOMPARE(one.value(QStringLiteral("clips")).toInt(), 2);

    const QJsonObject missing = dispatcher.inspect({{QStringLiteral("clip"), QStringLiteral("no-such-clip")}});
    QCOMPARE(missing.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(missing.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(missing.value(QStringLiteral("detail")).toString().contains(QStringLiteral("no-such-clip")));

    const int trackIndex = tracks.at(0).toObject().value(QStringLiteral("i")).toInt();
    const QJsonObject track = dispatcher.inspect({{QStringLiteral("track"), trackIndex},
                                                  {QStringLiteral("clips"), true}});
    QVERIFY(track.value(QStringLiteral("ok")).toBool());
    QCOMPARE(track.value(QStringLiteral("tracks")).toArray().size(), 1);
    QCOMPARE(track.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                 .value(QStringLiteral("items")).toArray().size(),
             2);

    const QJsonObject badTrack = dispatcher.inspect({{QStringLiteral("track"), 99}});
    QCOMPARE(badTrack.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(badTrack.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
}

void McpTest::mergeClipsMergesSubtitleTrack()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    drift::Project &project = *state.project();
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    for (int i = 0; i < 3; ++i) {
        drift::Clip clip;
        clip.id = QStringLiteral("sub-%1").arg(i);
        clip.type = drift::ClipType::Subtitle;
        clip.timelineStart = drift::secondsToUs(4.0 * i);
        clip.timelineDuration = drift::secondsToUs(2.0);
        clip.srcOut = clip.timelineDuration;
        clip.subtitleCues = {drift::SubtitleCue{0, drift::secondsToUs(1.0), QStringLiteral("c%1").arg(i), {}, {}, {}, {}}};
        project.tracks()[0].clips.append(clip);
    }

    const QJsonObject badTrack =
        dispatcher.applyOne(QStringLiteral("merge_clips"), {{QStringLiteral("track"), 5}});
    QCOMPARE(badTrack.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    const QJsonObject merged =
        dispatcher.applyOne(QStringLiteral("merge_clips"), {{QStringLiteral("track"), 0}});
    QVERIFY2(merged.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(merged).toJson()));
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).subtitleCues.size(), 3);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).subtitleCues.at(2).startUs, drift::secondsToUs(8.0));
}

void McpTest::generateSubtitlesRejectsOverlappingSources()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    drift::Project &project = *state.project();
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    for (int i = 0; i < 2; ++i) {
        drift::Clip clip;
        clip.id = QStringLiteral("audio-%1").arg(i);
        clip.type = drift::ClipType::Audio;
        clip.path = QStringLiteral("/tmp/does-not-matter.wav");
        clip.timelineStart = drift::secondsToUs(1.0 * i);
        clip.timelineDuration = drift::secondsToUs(3.0);
        clip.srcOut = clip.timelineDuration;
        project.tracks()[i].clips.append(clip);
    }

    const QJsonObject overlap = dispatcher.applyOne(
        QStringLiteral("generate_subtitles"),
        {{QStringLiteral("clips"), QJsonArray{QStringLiteral("audio-0"), QStringLiteral("audio-1")}}});
    QCOMPARE(overlap.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(overlap.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(!state.subtitleGenerating());

    const QJsonObject missingEnd = dispatcher.applyOne(
        QStringLiteral("generate_subtitles"), {{QStringLiteral("track"), 0}, {QStringLiteral("start"), 0.0}});
    QCOMPARE(missingEnd.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    const QJsonObject emptyRange = dispatcher.applyOne(
        QStringLiteral("generate_subtitles"),
        {{QStringLiteral("track"), 0}, {QStringLiteral("start"), 10.0}, {QStringLiteral("end"), 20.0}});
    QCOMPARE(emptyRange.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
}

void McpTest::inspectJobsCollapsed()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject inspect = dispatcher.inspect({{QStringLiteral("detail"), true}});
    QVERIFY(inspect.value(QStringLiteral("ok")).toBool());
    for (const char *key : {"package", "subtitleGen", "reverseRender", "sceneDetect", "jobs", "beats"})
        QVERIFY2(!inspect.contains(QLatin1String(key)), key);
    QVERIFY(inspect.contains(QStringLiteral("export")));
    QVERIFY(inspect.contains(QStringLiteral("bookmarks")));
    QCOMPARE(inspect.value(QStringLiteral("undo")).toObject().value(QStringLiteral("hash")).toString().size(), 12);
}

void McpTest::inspectIncludesProjectFields()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject inspect = dispatcher.inspect({});
    QVERIFY(inspect.contains(QStringLiteral("path")));
    QVERIFY(inspect.contains(QStringLiteral("dirty")));
    QVERIFY(inspect.contains(QStringLiteral("background")));
    const QJsonObject exportState = inspect.value(QStringLiteral("export")).toObject();
    QVERIFY(exportState.contains(QStringLiteral("active")));
    QVERIFY(exportState.contains(QStringLiteral("progress")));
}

// move_to_track with new_track:true reads to_track as an insert position, appends one past the
// end, and lands the clip and its track in a single undo step.
void McpTest::moveToTrackCanOpenANewTrack()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject added = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(added).toJson()));
    // clipFeedback reports the id as "id"; "clip" is the request key, not the reply key.
    const QString clip = added.value(QStringLiteral("id")).toString();
    QVERIFY(!clip.isEmpty());
    const int tracksBefore = state.project()->tracks().size();
    const auto trackOf = [&](const QString &id) {
        for (int t = 0; t < state.project()->tracks().size(); ++t) {
            for (const drift::Clip &c : state.project()->tracks().at(t).clips) {
                if (c.id == id)
                    return t;
            }
        }
        return -1;
    };
    const int sourceTrack = trackOf(clip);
    QVERIFY(sourceTrack >= 0);

    // One past the last track appends, which a plain move_to_track still refuses.
    QCOMPARE(dispatcher.applyOne(QStringLiteral("move_to_track"),
                                 {{QStringLiteral("clip"), clip}, {QStringLiteral("to_track"), tracksBefore}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));

    const QJsonObject moved = dispatcher.applyOne(QStringLiteral("move_to_track"),
                                                  {{QStringLiteral("clip"), clip},
                                                   {QStringLiteral("to_track"), tracksBefore},
                                                   {QStringLiteral("new_track"), true},
                                                   {QStringLiteral("at"), 2.0}});
    QVERIFY2(moved.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(moved).toJson()));
    QCOMPARE(state.project()->tracks().size(), tracksBefore + 1);
    QCOMPARE(state.project()->tracks().at(tracksBefore).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(tracksBefore).clips.at(0).id, clip);
    QCOMPARE(state.project()->tracks().at(tracksBefore).clips.at(0).timelineStart, drift::secondsToUs(2.0));

    // The track and the move undo together.
    state.undo();
    QCOMPARE(state.project()->tracks().size(), tracksBefore);
    QCOMPARE(trackOf(clip), sourceTrack);

    QCOMPARE(dispatcher.applyOne(QStringLiteral("move_to_track"),
                                 {{QStringLiteral("clip"), clip}, {QStringLiteral("to_track"), -1},
                                  {QStringLiteral("new_track"), true}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
}

void McpTest::placeHonorsOverlapToggle()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject first = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 0.0}});
    QVERIFY(first.value(QStringLiteral("ok")).toBool());

    const QJsonObject gapped = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("B")}, {QStringLiteral("at"), 1.0}});
    QVERIFY(gapped.value(QStringLiteral("ok")).toBool());
    QVERIFY(gapped.value(QStringLiteral("start")).toDouble() > 4.0);

    QVERIFY(state.undoAvailable());
    state.undo();

    const QJsonObject overlapOn = dispatcher.applyOne(
        QStringLiteral("set_overlap"), {{QStringLiteral("enabled"), true}});
    QVERIFY(overlapOn.value(QStringLiteral("ok")).toBool());
    QCOMPARE(overlapOn.value(QStringLiteral("overlap")).toBool(), true);

    const QJsonObject overlapping = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("B")}, {QStringLiteral("at"), 1.0}});
    QVERIFY(overlapping.value(QStringLiteral("ok")).toBool());
    QCOMPARE(overlapping.value(QStringLiteral("start")).toDouble(), 1.0);
    QVERIFY(!overlapping.contains(QStringLiteral("reason")));
    QCOMPARE(dispatcher.inspect({}).value(QStringLiteral("overlap")).toBool(), true);
}

void McpTest::workAreaRoundTrip()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject bad = dispatcher.applyOne(
        QStringLiteral("set_work_area"),
        {{QStringLiteral("in"), 5.0}, {QStringLiteral("out"), 1.0}});
    QCOMPARE(bad.value(QStringLiteral("ok")).toBool(), false);

    const QJsonObject set = dispatcher.applyOne(
        QStringLiteral("set_work_area"),
        {{QStringLiteral("in"), 1.5}, {QStringLiteral("out"), 4.0}});
    QVERIFY(set.value(QStringLiteral("ok")).toBool());
    QCOMPARE(set.value(QStringLiteral("work_in")).toDouble(), 1.5);
    QCOMPARE(set.value(QStringLiteral("work_out")).toDouble(), 4.0);

    const QJsonObject inspect = dispatcher.inspect({});
    QCOMPARE(inspect.value(QStringLiteral("work_in")).toDouble(), 1.5);
    QCOMPARE(inspect.value(QStringLiteral("work_out")).toDouble(), 4.0);

    const QJsonObject cleared = dispatcher.applyOne(QStringLiteral("clear_work_area"), {});
    QVERIFY(cleared.value(QStringLiteral("ok")).toBool());
    QVERIFY(!dispatcher.inspect({}).contains(QStringLiteral("work_in")));
}

// Omitted export settings carry over from the last render, which is handy for a bitrate and a trap
// for a mode: a build did an audio-only mix check, then asked for the video export without
// restating audio_only, and got an audio file back with nothing to say so.
void McpTest::exportDoesNotInheritAudioOnlyFromAnEarlierRender()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("export"));
        QSettings().remove(QStringLiteral("export-agent"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    QSettings().remove(QStringLiteral("export"));
    QSettings().remove(QStringLiteral("export-agent"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hi"), 0.0);
    drift::mcp::McpDispatcher dispatcher(&state);

    // Stand in for an earlier audio-only mix check.
    drift::ExportOptions earlier;
    earlier.audioOnly = true;
    earlier.audioBitrateKbps = 256;
    state.mcp()->rememberExportSettings(earlier);
    QCOMPARE(state.mcp()->lastExportSettings().audioBitrateKbps, 256);

    // A later export that says nothing about audio_only must still be a video.
    const QString out = dir.filePath(QStringLiteral("out.mp4"));
    const QJsonObject exported = dispatcher.applyOne(
        QStringLiteral("export_video"),
        {{QStringLiteral("path"), out},
         {QStringLiteral("video"), QStringLiteral("h264")}, {QStringLiteral("crf"), 30},
         {QStringLiteral("scale"), QStringLiteral("480p")}});
    QVERIFY2(exported.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(exported).toJson(QJsonDocument::Compact)));

    // export_video is async; spin until the encoder is done with it.
    const QString written = exported.value(QStringLiteral("path")).toString();
    QTRY_VERIFY_WITH_TIMEOUT(!state.exportInProgress(), 180000);
    QVERIFY2(QFileInfo::exists(written), qPrintable(state.lastMessage()));
    const QString ffprobe = QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
    if (ffprobe.isEmpty())
        QSKIP("ffprobe not available to inspect the export");
    QProcess probe;
    probe.start(ffprobe,
                {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-select_streams"),
                 QStringLiteral("v:0"), QStringLiteral("-show_entries"),
                 QStringLiteral("stream=codec_type"), QStringLiteral("-of"),
                 QStringLiteral("csv=p=0"), written});
    QVERIFY(probe.waitForFinished(60000));
    const QString streams = QString::fromUtf8(probe.readAllStandardOutput());
    QVERIFY2(streams.contains(QStringLiteral("video")),
             "the export came back with no video stream — audio_only was inherited");

    // The useful half of the inheritance is untouched.
    QCOMPARE(state.mcp()->lastExportSettings().audioBitrateKbps, 256);
    // And the export dialog's own memory was not written by an agent export.
    QSettings gui;
    gui.beginGroup(QStringLiteral("export"));
    QVERIFY2(gui.childKeys().isEmpty(),
             qPrintable(QStringLiteral("an agent export wrote the GUI store: %1")
                            .arg(gui.childKeys().join(QStringLiteral(", ")))));
}

void McpTest::exportOptionsAndSettings()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("export"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    QSettings().remove(QStringLiteral("export"));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject options = dispatcher.applyOne(QStringLiteral("list_export_options"), {});
    QVERIFY(options.value(QStringLiteral("ok")).toBool());
    QVERIFY(!options.value(QStringLiteral("video")).toArray().isEmpty());
    QVERIFY(!options.value(QStringLiteral("fps")).toArray().isEmpty());
    QVERIFY(options.contains(QStringLiteral("gif")));
}

void McpTest::exportVideoRequiresPath()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("export"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    QSettings().remove(QStringLiteral("export"));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject missing = dispatcher.applyOne(QStringLiteral("export_video"), {});
    QCOMPARE(missing.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(missing.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString outPath = dir.filePath(QStringLiteral("out.mp4"));
    const QJsonObject started = dispatcher.applyOne(
        QStringLiteral("export_video"), {{QStringLiteral("path"), outPath}});
    if (started.value(QStringLiteral("ok")).toBool()) {
        QVERIFY(started.value(QStringLiteral("started")).toBool());
        const QJsonObject status = dispatcher.applyOne(QStringLiteral("export_status"), {});
        QVERIFY(status.contains(QStringLiteral("busy")));
        QVERIFY(status.contains(QStringLiteral("progress")));
    }
}

void McpTest::videoExportRejectsPendingFrameSave()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    state.projectFile()->setProjectSetup(320, 180, 30);

    QSignalSpy saved(&state, &AppController::imageExportFinished);
    state.exportCurrentFrame(QUrl::fromLocalFile(dir.filePath(QStringLiteral("frame.png"))));
    QVERIFY(state.imageExportInProgress());

    const QString videoPath = dir.filePath(QStringLiteral("out.mp4"));
    const QJsonObject video = dispatcher.applyOne(QStringLiteral("export_video"),
                                                   {{QStringLiteral("path"), videoPath}});
    QCOMPARE(video.value(QStringLiteral("error")).toString(), QStringLiteral("export_busy"));
    const QJsonObject preset = dispatcher.applyOne(QStringLiteral("export_with_preset"),
        {{QStringLiteral("path"), videoPath}, {QStringLiteral("preset"), QStringLiteral("1080p")}});
    QCOMPARE(preset.value(QStringLiteral("error")).toString(), QStringLiteral("export_busy"));
    QVERIFY(!state.exportInProgress());
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 15000);
    QVERIFY(saved.at(0).at(0).toBool());
}

void McpTest::projectSetupRoundTrip()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject setup = dispatcher.applyOne(
        QStringLiteral("set_project_setup"),
        {{QStringLiteral("width"), 1280}, {QStringLiteral("height"), 720}, {QStringLiteral("fps"), 30}});
    QVERIFY(setup.value(QStringLiteral("ok")).toBool());
    QCOMPARE(setup.value(QStringLiteral("w")).toInt(), 1280);
    QCOMPARE(setup.value(QStringLiteral("h")).toInt(), 720);
    QCOMPARE(setup.value(QStringLiteral("fps")).toInt(), 30);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("test.drift"));
    const QJsonObject saved = dispatcher.applyOne(
        QStringLiteral("save_project"), {{QStringLiteral("path"), path}});
    QVERIFY(saved.value(QStringLiteral("ok")).toBool());
    QVERIFY(QFile::exists(path));
}

void McpTest::projectSetupAnswersLayoutChooser()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    state.projectFile()->newProject();
    QVERIFY(!state.projectLayoutChosen());
    const QJsonObject setup = dispatcher.applyOne(
        QStringLiteral("set_project_setup"),
        {{QStringLiteral("width"), 1080}, {QStringLiteral("height"), 1920}, {QStringLiteral("fps"), 30}});
    QVERIFY(setup.value(QStringLiteral("ok")).toBool());
    QVERIFY(state.projectLayoutChosen());
}

void McpTest::newProjectWithCanvas()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    state.addTextClip(QStringLiteral("Keep"), 0.0);
    auto clipCount = [](AppController &s) {
        int n = 0;
        for (const TrackView &t : s.tracks())
            n += t.clips.size();
        return n;
    };

    // Bad args are rejected before the open timeline is discarded.
    const QJsonObject bad = dispatcher.applyOne(QStringLiteral("new_project"), {{QStringLiteral("width"), 1080}});
    QVERIFY(!bad.value(QStringLiteral("ok")).toBool());
    QCOMPARE(clipCount(state), 1);

    const QJsonObject created = dispatcher.applyOne(
        QStringLiteral("new_project"),
        {{QStringLiteral("width"), 1080}, {QStringLiteral("height"), 1920}, {QStringLiteral("fps"), 25}});
    QVERIFY(created.value(QStringLiteral("ok")).toBool());
    QCOMPARE(clipCount(state), 0);
    QCOMPARE(state.projectFile()->projectWidth(), 1080);
    QCOMPARE(state.projectFile()->projectHeight(), 1920);
    QCOMPARE(state.projectFile()->projectFps(), 25);
    QVERIFY(state.projectLayoutChosen());
    QVERIFY(!state.projectFile()->hasUnsavedChanges());

    // Without a canvas the defaults are used and the user is still not prompted.
    state.projectFile()->newProject();
    QVERIFY(!state.projectLayoutChosen());
    QVERIFY(dispatcher.applyOne(QStringLiteral("new_project"), {}).value(QStringLiteral("ok")).toBool());
    QVERIFY(state.projectLayoutChosen());
}

void McpTest::closeProjectShowsStartScreen()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    state.addTextClip(QStringLiteral("Gone"), 0.0);
    QSignalSpy startScreen(state.projectFile(), &ProjectFileController::startScreenRequested);

    QVERIFY(dispatcher.applyOne(QStringLiteral("close_project"), {}).value(QStringLiteral("ok")).toBool());
    int clips = 0;
    for (const TrackView &t : state.tracks())
        clips += t.clips.size();
    QCOMPARE(clips, 0);
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QCOMPARE(startScreen.count(), 1);
    QCOMPARE(startScreen.at(0).at(0).toBool(), true);

    // new_project and load_project are the agent's ways back off the start screen.
    QVERIFY(dispatcher.applyOne(QStringLiteral("new_project"), {}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(startScreen.count(), 2);
    QCOMPARE(startScreen.at(1).at(0).toBool(), false);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("closed.drift"));
    QVERIFY(dispatcher.applyOne(QStringLiteral("save_project"), {{QStringLiteral("path"), path}})
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("close_project"), {}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(startScreen.count(), 3);
    QVERIFY(dispatcher.applyOne(QStringLiteral("load_project"), {{QStringLiteral("path"), path}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(startScreen.count(), 4);
    QCOMPARE(startScreen.at(3).at(0).toBool(), false);
}

void McpTest::captureDoesNotInsertClip()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    auto clipCount = [](AppController &s) {
        int n = 0;
        for (const TrackView &t : s.tracks())
            n += t.clips.size();
        return n;
    };
    const int before = clipCount(state);
    const QJsonObject result = state.mcp()->captureFrame(-1.0, false);
    QCOMPARE(clipCount(state), before);
    if (result.value(QStringLiteral("isError")).toBool())
        QSKIP("Compositor could not produce a frame in this environment");
    QVERIFY(result.value(QStringLiteral("content")).toArray().size() >= 1);
}

void McpTest::inspectRevisionUnchanged()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject first = dispatcher.inspect({});
    QVERIFY(first.value(QStringLiteral("ok")).toBool());
    QVERIFY(first.contains(QStringLiteral("revision")));
    const int revision = first.value(QStringLiteral("revision")).toInt();
    const QJsonObject unchanged = dispatcher.inspect({{QStringLiteral("since"), revision}});
    QVERIFY(unchanged.value(QStringLiteral("ok")).toBool());
    QCOMPARE(unchanged.value(QStringLiteral("unchanged")).toBool(), true);
    QCOMPARE(unchanged.value(QStringLiteral("revision")).toInt(), revision);
}

void McpTest::listEffectsIncludesParams()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject compact = dispatcher.applyOne(QStringLiteral("list_effects"), {});
    QVERIFY(compact.value(QStringLiteral("ok")).toBool());
    const QJsonObject cats = compact.value(QStringLiteral("cats")).toObject();
    QVERIFY(!cats.isEmpty());
    bool sawParams = false;
    for (auto it = cats.begin(); it != cats.end() && !sawParams; ++it) {
        for (const QJsonValue &row : it.value().toArray()) {
            const QString id = row.toObject().value(QStringLiteral("id")).toString();
            const QJsonObject one = dispatcher.applyOne(QStringLiteral("list_effects"), {{QStringLiteral("id"), id}});
            QVERIFY(one.value(QStringLiteral("ok")).toBool());
            const QJsonArray effects = one.value(QStringLiteral("effects")).toArray();
            QCOMPARE(effects.size(), 1);
            const QJsonArray params = effects.at(0).toObject().value(QStringLiteral("params")).toArray();
            if (!params.isEmpty()) {
                sawParams = true;
                QVERIFY(params.at(0).toObject().contains(QStringLiteral("key")));
                break;
            }
        }
    }
    QVERIFY(sawParams);
}

// --- audio -------------------------------------------------------------------------------
//
// The audio ops need real PCM, so these generate fixtures with the ffmpeg CLI the same way
// tst_editorstate does, and skip when it is not installed.

namespace {

QString ffmpegPath()
{
    return QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
}

bool runFfmpeg(const QStringList &args)
{
    QProcess proc;
    proc.start(ffmpegPath(), QStringList{QStringLiteral("-y")} + args);
    return proc.waitForFinished(60000) && proc.exitCode() == 0;
}

// Broadband noise bursts every 0.5 s — 120 BPM, and broadband so every FFT bin jumps at once,
// which is what the spectral-flux detector keys on.
bool writeClickTrack(const QString &path, int seconds)
{
    return runFfmpeg({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("aevalsrc=0.9*random(0)*exp(-mod(t\\,0.5)*80):s=48000:d=%1")
                          .arg(seconds),
                      QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"), path});
}

// Two seconds of tone then two of digital silence, concatenated rather than gated so the tail
// is genuinely zero. The gain is there because ffmpeg's sine filter emits at -18 dBFS (0.125
// linear); these peaks are linear, so without it "loud" and "quiet" would be a factor of 8
// apart instead of the full scale the assertions read as.
bool writeHalfSilentTone(const QString &path)
{
    return runFfmpeg({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("sine=frequency=440:sample_rate=48000:duration=2"),
                      QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("anullsrc=r=48000:cl=mono:d=2"),
                      QStringLiteral("-filter_complex"),
                      QStringLiteral("[0:a]volume=8[loud];[loud][1:a]concat=n=2:v=0:a=1[out]"),
                      QStringLiteral("-map"), QStringLiteral("[out]"), QStringLiteral("-c:a"),
                      QStringLiteral("pcm_s16le"), path});
}

// Tone, 1.5 s of silence, tone: a gap in the middle that remove_silence has to cut out.
bool writeToneGapTone(const QString &path)
{
    return runFfmpeg({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("sine=frequency=440:sample_rate=48000:duration=1"),
                      QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("anullsrc=r=48000:cl=mono:d=1.5"),
                      QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("sine=frequency=440:sample_rate=48000:duration=1"),
                      QStringLiteral("-filter_complex"),
                      QStringLiteral("[0:a]volume=8[a];[2:a]volume=8[b];[a][1:a][b]concat=n=3:v=0:a=1[out]"),
                      QStringLiteral("-map"), QStringLiteral("[out]"), QStringLiteral("-c:a"),
                      QStringLiteral("pcm_s16le"), path});
}

// Same soundtrack under a test pattern.
bool writeVideoToneGapTone(const QString &path)
{
    return runFfmpeg({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("testsrc=size=160x120:rate=25:duration=3.5"),
                      QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("sine=frequency=440:sample_rate=48000:duration=1"),
                      QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("anullsrc=r=48000:cl=mono:d=1.5"),
                      QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("sine=frequency=440:sample_rate=48000:duration=1"),
                      QStringLiteral("-filter_complex"),
                      QStringLiteral("[1:a]volume=8[a];[3:a]volume=8[b];[a][2:a][b]concat=n=3:v=0:a=1[out]"),
                      QStringLiteral("-map"), QStringLiteral("0:v"), QStringLiteral("-map"), QStringLiteral("[out]"),
                      QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-preset"),
                      QStringLiteral("ultrafast"), QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                      QStringLiteral("-c:a"), QStringLiteral("aac"), path});
}

// Imports `path` and drops it on the timeline at `at`, returning the new clip's UUID.
QString importAndPlace(drift::mcp::McpDispatcher &dispatcher, const QString &path, double at)
{
    const QJsonObject imported = dispatcher.applyOne(
        QStringLiteral("import_media"),
        {{QStringLiteral("paths"), QJsonArray{path}}});
    if (!imported.value(QStringLiteral("ok")).toBool())
        return {};

    const QJsonArray assets = imported.value(QStringLiteral("assets")).toArray();
    if (assets.isEmpty())
        return {};
    const QString assetId = assets.at(0).toObject().value(QStringLiteral("id")).toString();

    const QJsonObject placed = dispatcher.applyOne(
        QStringLiteral("place_clip"),
        {{QStringLiteral("asset"), assetId}, {QStringLiteral("at"), at}});
    if (!placed.value(QStringLiteral("ok")).toBool())
        return {};
    return placed.value(QStringLiteral("id")).toString();
}

} // namespace

// A file rewritten at the same path (as a TTS pipeline does: render to a temp name, rename over
// the old one) used to come back from import_media as the old asset — old duration, old audio —
// and the same again after reopening the project.
void McpTest::reimportOfFileChangedInPlaceReprobes()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate audio fixtures");

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("vo.wav"));
    const auto rewrite = [&](int seconds) {
        const QString staged = dir.filePath(QStringLiteral("staged.wav"));
        return writeClickTrack(staged, seconds) && QFile::remove(path) && QFile::rename(staged, path);
    };
    const auto clipSeconds = [&](const QString &clipId) {
        for (const drift::Track &track : state.project()->tracks())
            for (const drift::Clip &clip : track.clips)
                if (clip.id == clipId)
                    return drift::usToSeconds(clip.timelineDuration);
        return -1.0;
    };

    QVERIFY(writeClickTrack(path, 4));
    const QString first = importAndPlace(dispatcher, path, 0.0);
    QVERIFY(!first.isEmpty());
    QCOMPARE(qRound(clipSeconds(first)), 4);
    const QString assetId = state.project()->assetOrder().first();

    // Same path, shorter content. Re-importing re-probes the row in place.
    QVERIFY(rewrite(2));
    const QJsonObject again = dispatcher.applyOne(QStringLiteral("import_media"),
                                                  {{QStringLiteral("paths"), QJsonArray{path}}});
    QVERIFY2(again.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(again).toJson()));
    QCOMPARE(again.value(QStringLiteral("reprobed")).toArray(), QJsonArray{assetId});
    QVERIFY(!again.contains(QStringLiteral("stale")));
    const QJsonObject row = again.value(QStringLiteral("assets")).toArray().first().toObject();
    QCOMPARE(row.value(QStringLiteral("id")).toString(), assetId);
    QCOMPARE(qRound(row.value(QStringLiteral("dur")).toDouble()), 2);
    // The clip already placed no longer reaches past the end of its media.
    QCOMPARE(qRound(clipSeconds(first)), 2);

    // New clips get the new length.
    const QString second = importAndPlace(dispatcher, path, 10.0);
    QVERIFY(!second.isEmpty());
    QCOMPARE(qRound(clipSeconds(second)), 2);

    // Unchanged since: a plain re-import leaves the row alone.
    const QJsonObject unchanged = dispatcher.applyOne(QStringLiteral("import_media"),
                                                      {{QStringLiteral("paths"), QJsonArray{path}}});
    QVERIFY(!unchanged.contains(QStringLiteral("reprobed")));

    // refresh_asset re-reads it on request, changed or not.
    const QJsonObject refreshed = dispatcher.applyOne(QStringLiteral("refresh_asset"),
                                                      {{QStringLiteral("asset"), assetId}});
    QVERIFY2(refreshed.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(refreshed).toJson()));
    QCOMPARE(refreshed.value(QStringLiteral("stale")).toBool(), false);

    // Changed while the project was closed: opening it re-probes the row.
    const QString projectPath = dir.filePath(QStringLiteral("p.drift"));
    QVERIFY(dispatcher.applyOne(QStringLiteral("save_project"), {{QStringLiteral("path"), projectPath}})
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(rewrite(3));
    const QJsonObject loaded = dispatcher.applyOne(QStringLiteral("load_project"),
                                                   {{QStringLiteral("path"), projectPath}});
    QVERIFY2(loaded.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(loaded).toJson()));
    // Settled by the time load_project answers, so the next place_clip sees the new length.
    const QString loadedId = state.project()->assetOrder().first();
    QCOMPARE(loaded.value(QStringLiteral("reprobed")).toArray(), QJsonArray{loadedId});
    QVERIFY(!library.isImportPending(loadedId));
    QCOMPARE(qRound(drift::usToSeconds(state.project()->asset(loadedId)->durationUs)), 3);

    // A refresh that fails is reported as stale, fingerprint or not: here the asset has none
    // (as in a project saved before it existed) and the file is no longer media at all.
    drift::MediaAsset *asset = state.project()->asset(loadedId);
    asset->sourceSize = 0;
    asset->sourceModifiedMs = 0;
    {
        QFile garbage(path);
        QVERIFY(garbage.open(QIODevice::WriteOnly | QIODevice::Truncate));
        garbage.write("not audio");
    }
    QElapsedTimer waited;
    waited.start();
    const QJsonObject failed = dispatcher.applyOne(QStringLiteral("refresh_asset"),
                                                   {{QStringLiteral("asset"), loadedId}});
    QVERIFY2(failed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(failed).toJson()));
    QCOMPARE(failed.value(QStringLiteral("stale")).toBool(), true);
    // A refused probe changes no metadata; the wait must still wake on it, not sit out its cap.
    QVERIFY2(waited.elapsed() < 5000, qPrintable(QString::number(waited.elapsed())));
    const QJsonObject reimported = dispatcher.applyOne(QStringLiteral("import_media"),
                                                       {{QStringLiteral("paths"), QJsonArray{path}}});
    QCOMPARE(reimported.value(QStringLiteral("stale")).toArray(), QJsonArray{loadedId});
    QVERIFY(!reimported.contains(QStringLiteral("reprobed")));
}

// Asset ids survive a reload, so a refresh probe started before the asset set was replaced can
// land on the reloaded asset of the same id. It must be dropped, not take the refresh mark of the
// probe the reloaded asset started — that left the second probe to land as a plain replace and
// reset the name, trim and rotation the user gave the asset.
void McpTest::refreshInFlightAcrossProjectReplaceIsDropped()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate audio fixtures");

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("vo.wav"));
    QVERIFY(writeClickTrack(path, 2));
    QVERIFY(!importAndPlace(dispatcher, path, 0.0).isEmpty());
    const QString assetId = state.project()->assetOrder().first();
    QVERIFY(dispatcher.applyOne(QStringLiteral("rename_asset"),
                                {{QStringLiteral("asset"), assetId}, {QStringLiteral("name"), QStringLiteral("Custom")}})
                .value(QStringLiteral("ok")).toBool());

    QVERIFY(library.startRefreshProbe(0));
    // What a load does to the bin, minus the worker-thread open that would let the first probe
    // land before it.
    library.setProject(state.project(), true);
    QVERIFY(library.startRefreshProbe(0));

    QTRY_VERIFY_WITH_TIMEOUT(!library.isImportPending(assetId), 15000);
    // Run the first probe to completion and deliver its result, had it not been dropped.
    QTRY_VERIFY_WITH_TIMEOUT(library.backgroundJobsIdle(), 30000);
    QCoreApplication::processEvents();
    QCOMPARE(state.project()->asset(assetId)->name, QStringLiteral("Custom"));
    QVERIFY(!library.isRefreshPending(assetId));
}

// A reload may not need to start a new probe for this id. The old replace result must still be
// invalidated rather than changing the freshly loaded asset to a file it never referenced.
void McpTest::replaceInFlightAcrossProjectReplaceIsDropped()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate audio fixtures");

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("vo.wav"));
    const QString other = dir.filePath(QStringLiteral("other.wav"));
    QVERIFY(writeClickTrack(path, 2));
    QVERIFY(writeClickTrack(other, 3));
    QVERIFY(!importAndPlace(dispatcher, path, 0.0).isEmpty());
    const QString assetId = state.project()->assetOrder().first();

    QSignalSpy probed(&library, &AssetLibrary::assetSourceProbed);
    QVERIFY(library.startReplaceProbe(0, other));
    library.setProject(state.project(), true);
    QVERIFY(!library.isImportPending(assetId));
    QTRY_VERIFY_WITH_TIMEOUT(library.backgroundJobsIdle(), 30000);
    QCoreApplication::processEvents();
    QCOMPARE(probed.count(), 0);
    QCOMPARE(state.project()->asset(assetId)->path, QFileInfo(path).absoluteFilePath());
}

// setProject() also runs as a plain model refresh on the same document (template import, collect
// media), with the asset still there. A replace probe in flight then is still the one that ends
// the replace: dropping it left the row busy for good, and an edit waiting on it never finished.
void McpTest::replaceInFlightSurvivesBinModelRefresh()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate audio fixtures");

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("vo.wav"));
    const QString other = dir.filePath(QStringLiteral("other.wav"));
    QVERIFY(writeClickTrack(path, 2));
    QVERIFY(writeClickTrack(other, 3));
    QVERIFY(!importAndPlace(dispatcher, path, 0.0).isEmpty());
    const QString assetId = state.project()->assetOrder().first();

    QSignalSpy finished(state.bin(), &MediaBinController::replaceFinished);
    QVERIFY(state.bin()->replaceSource(0, QUrl::fromLocalFile(other)));
    QCOMPARE(state.bin()->replacingAssetId(), assetId);
    library.setProject(state.project());

    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 15000);
    QVERIFY(finished.at(0).at(0).toBool());
    QVERIFY(state.bin()->replacingAssetId().isEmpty());
    QCOMPARE(state.project()->asset(assetId)->path, QFileInfo(other).absoluteFilePath());
}

void McpTest::audioToolboxReturnsSchemas()
{
    const QJsonObject payload = drift::mcp::toolboxPayload(QStringLiteral("audio"));
    QVERIFY(payload.value(QStringLiteral("ok")).toBool());
    const QJsonArray tools = payload.value(QStringLiteral("tools")).toArray();
    QCOMPARE(tools.size(), 25);

    QStringList names;
    for (const QJsonValue &v : tools) {
        const QJsonObject tool = v.toObject();
        names.append(tool.value(QStringLiteral("name")).toString());
        QVERIFY(tool.contains(QStringLiteral("inputSchema")));
    }
    QVERIFY(names.contains(QStringLiteral("get_waveform")));
    QVERIFY(names.contains(QStringLiteral("detect_beats")));
    QVERIFY(names.contains(QStringLiteral("split_on_beats")));
    QVERIFY(names.contains(QStringLiteral("snap_clips_to_beats")));
    QVERIFY(names.contains(QStringLiteral("set_volume")));
    QVERIFY(names.contains(QStringLiteral("detect_silence")));
    QVERIFY(names.contains(QStringLiteral("remove_silence")));
    QVERIFY(names.contains(QStringLiteral("analyze_loudness")));
    QVERIFY(names.contains(QStringLiteral("normalize_volume")));
    QVERIFY(names.contains(QStringLiteral("duck_under")));
    QVERIFY(names.contains(QStringLiteral("clear_beat_analysis")));
    QVERIFY(names.contains(QStringLiteral("audio_measure")));
    QVERIFY(names.contains(QStringLiteral("audio_events")));
    QVERIFY(names.contains(QStringLiteral("audio_sync")));
    QVERIFY(names.contains(QStringLiteral("audio_sheet")));
    QVERIFY(names.contains(QStringLiteral("audio_tag")));
    QVERIFY(names.contains(QStringLiteral("audio_find")));
    QVERIFY(names.contains(QStringLiteral("audio_rank")));
    QVERIFY(names.contains(QStringLiteral("audio_presence")));

    // detect_beats is on /mcp/audio, not the homepage.
    QCOMPARE(drift::mcp::toolboxForOp(QStringLiteral("detect_beats")), QStringLiteral("audio"));
}

// The whole reason these ops call the engine directly instead of the QML getters: those come
// back empty the first time and repaint on a signal, which an agent never sees.
void McpTest::waveformReturnsPeaksOnFirstCall()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("tone.wav"));
    QVERIFY(writeHalfSilentTone(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QString clip = importAndPlace(dispatcher, source, 0.0);
    QVERIFY(!clip.isEmpty());

    const QJsonObject result = dispatcher.applyOne(
        QStringLiteral("get_waveform"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("buckets"), 64}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(result).toJson(QJsonDocument::Compact)));
    QCOMPARE(result.value(QStringLiteral("source")).toString(), QStringLiteral("clip"));

    const QJsonArray peaks = result.value(QStringLiteral("peaks")).toArray();
    QCOMPARE(peaks.size(), 64);
    for (const QJsonValue &v : peaks)
        QVERIFY(v.toDouble() >= 0.0 && v.toDouble() <= 1.0);
    QVERIFY2(result.value(QStringLiteral("max")).toDouble() > 0.2,
             qPrintable(QString::number(result.value(QStringLiteral("max")).toDouble())));
}

// Per-clip analysis reads the clip alone, so another track's solo must not silence it.
void McpTest::clipAnalysisIgnoresOtherTracksSolo()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("tone.wav"));
    QVERIFY(writeHalfSilentTone(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QString first = importAndPlace(dispatcher, source, 0.0);
    const QString second = importAndPlace(dispatcher, source, 10.0);
    QVERIFY(!first.isEmpty() && !second.isEmpty());

    // Move the second clip onto a track of its own, then solo that track.
    drift::Project &project = *state.project();
    drift::Track other{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    for (drift::Track &track : project.tracks()) {
        for (int i = 0; i < track.clips.size(); ++i) {
            if (track.clips.at(i).id == second) {
                other.clips.append(track.clips.at(i));
                track.clips.removeAt(i);
                break;
            }
        }
    }
    QCOMPARE(other.clips.size(), 1);
    project.tracks().append(other);
    project.ensureTrackIds();
    const int otherIndex = int(project.tracks().size()) - 1;
    state.setTrackSolo(otherIndex, true);

    const QJsonObject loudness = dispatcher.applyOne(QStringLiteral("analyze_loudness"),
                                                     {{QStringLiteral("clip"), first}});
    QVERIFY2(loudness.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(loudness).toJson(QJsonDocument::Compact)));
    QVERIFY(std::isfinite(loudness.value(QStringLiteral("lufs")).toDouble()));

    const QJsonObject waveform = dispatcher.applyOne(QStringLiteral("get_waveform"),
                                                     {{QStringLiteral("clip"), first}, {QStringLiteral("buckets"), 16}});
    QVERIFY2(waveform.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(waveform).toJson(QJsonDocument::Compact)));
    QVERIFY(waveform.value(QStringLiteral("max")).toDouble() > 0.0);

    QVERIFY(state.project()->tracks().at(otherIndex).solo);
}

// reduceDensePeaks floors silence at 0.05 so a quiet lane still draws; these peaks must not,
// or "is this stretch empty" becomes unanswerable.
void McpTest::waveformReportsSilenceAsZero()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("half-tone.wav"));
    QVERIFY(writeHalfSilentTone(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(!importAndPlace(dispatcher, source, 0.0).isEmpty());

    const QString assetId = state.mcp()->inspect(false)
                                .value(QStringLiteral("assets")).toArray().at(0).toObject()
                                .value(QStringLiteral("id")).toString();
    QVERIFY(!assetId.isEmpty());

    const QJsonObject loud = dispatcher.applyOne(
        QStringLiteral("get_waveform"),
        {{QStringLiteral("asset"), assetId}, {QStringLiteral("start"), 0.0},
         {QStringLiteral("duration"), 1.5}, {QStringLiteral("buckets"), 16}});
    QVERIFY2(loud.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(loud).toJson(QJsonDocument::Compact)));
    QVERIFY2(loud.value(QStringLiteral("max")).toDouble() > 0.2,
             qPrintable(QJsonDocument(loud).toJson(QJsonDocument::Compact)));

    const QJsonObject quiet = dispatcher.applyOne(
        QStringLiteral("get_waveform"),
        {{QStringLiteral("asset"), assetId}, {QStringLiteral("start"), 2.5},
         {QStringLiteral("duration"), 1.0}, {QStringLiteral("buckets"), 16}});
    QVERIFY(quiet.value(QStringLiteral("ok")).toBool());
    QCOMPARE(quiet.value(QStringLiteral("max")).toDouble(), 0.0);
}

void McpTest::detectBeatsRejectsShortRange()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject tooShort = dispatcher.applyOne(
        QStringLiteral("detect_beats"), {{QStringLiteral("duration"), 1.0}});
    QCOMPARE(tooShort.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(tooShort.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    const QJsonObject tooLong = dispatcher.applyOne(
        QStringLiteral("detect_beats"), {{QStringLiteral("duration"), 5000.0}});
    QCOMPARE(tooLong.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    const QJsonObject missing = dispatcher.applyOne(QStringLiteral("detect_beats"), {});
    QCOMPARE(missing.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
}

void McpTest::detectBeatsFindsClickTempoAndPublishes()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("clicks.wav"));
    QVERIFY(writeClickTrack(source, 12));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(!importAndPlace(dispatcher, source, 0.0).isEmpty());

    const QJsonObject beats = dispatcher.applyOne(
        QStringLiteral("detect_beats"),
        {{QStringLiteral("start"), 0.0}, {QStringLiteral("duration"), 10.0}});
    QVERIFY2(beats.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(beats).toJson(QJsonDocument::Compact)));

    const double bpm = beats.value(QStringLiteral("bpm")).toDouble();
    QVERIFY2(std::abs(bpm - 120.0) < 3.0, qPrintable(QStringLiteral("bpm %1").arg(bpm)));
    QVERIFY(!beats.value(QStringLiteral("beats")).toArray().isEmpty());
    QVERIFY(!beats.value(QStringLiteral("onsets")).toArray().isEmpty());
    QCOMPARE(beats.value(QStringLiteral("cached")).toBool(), false);

    // The same range comes back from cache rather than re-mixing.
    const QJsonObject again = dispatcher.applyOne(
        QStringLiteral("detect_beats"),
        {{QStringLiteral("start"), 0.0}, {QStringLiteral("duration"), 10.0}});
    QCOMPARE(again.value(QStringLiteral("cached")).toBool(), true);

    // And the editor sees the same analysis the agent got.
    const QJsonObject detail = dispatcher.inspect({{QStringLiteral("detail"), true}});
    const QJsonObject state_ = detail.value(QStringLiteral("beats")).toObject();
    QCOMPARE(state_.value(QStringLiteral("analysed")).toBool(), true);
    QCOMPARE(state_.value(QStringLiteral("stale")).toBool(), false);
    QVERIFY(std::abs(state_.value(QStringLiteral("bpm")).toDouble() - bpm) < 0.5);

    // Arming the layers is what turns beats into snap targets.
    const QJsonObject layers = dispatcher.applyOne(
        QStringLiteral("set_beat_layers"), {{QStringLiteral("grid"), true}});
    QVERIFY(layers.value(QStringLiteral("ok")).toBool());
    QCOMPARE(layers.value(QStringLiteral("gridVisible")).toBool(), true);
    QVERIFY(layers.value(QStringLiteral("snapTargets")).toInt() > 0);
}

void McpTest::splitOnBeatsCutsAndUndoesAsOneStep()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("clicks.wav"));
    QVERIFY(writeClickTrack(source, 12));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 0.0);
    QVERIFY(!clip.isEmpty());

    const QJsonObject beats = dispatcher.applyOne(
        QStringLiteral("detect_beats"),
        {{QStringLiteral("start"), 0.0}, {QStringLiteral("duration"), 10.0}});
    QVERIFY(beats.value(QStringLiteral("ok")).toBool());
    if (beats.value(QStringLiteral("beats")).toArray().isEmpty())
        QSKIP("no tempo found in the generated click track");

    // Graded: each cut also splits the pinned adjustment, minting ids on another track that the
    // next cut must not follow.
    {
        const QPair<int, int> loc = state.mcp()->locateClip(clip);
        state.addAudioEffect(loc.first, loc.second, QStringLiteral("space.autopan"));
    }
    const int clipsBefore = dispatcher.inspect({}).value(QStringLiteral("clips")).toInt();

    const QJsonObject split = dispatcher.applyOne(
        QStringLiteral("split_on_beats"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("unit"), QStringLiteral("bar")}});
    QVERIFY2(split.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(split).toJson(QJsonDocument::Compact)));

    const QJsonArray produced = split.value(QStringLiteral("clips")).toArray();
    QVERIFY(produced.size() > 1);
    QCOMPARE(produced.at(0).toString(), clip); // the original id names the first piece
    const int clipTrack = state.mcp()->locateClip(clip).first;
    for (const QJsonValue &v : produced)
        QCOMPARE(state.mcp()->locateClip(v.toString()).first, clipTrack); // pieces, not adjustments
    // The pieces are numbered left to right: "x", "x (2)", "x (3)", ...
    {
        const QPair<int, int> first = state.mcp()->locateClip(produced.at(0).toString());
        const QString base = state.project()->tracks().at(first.first).clips.at(first.second).name;
        for (int i = 1; i < produced.size(); ++i) {
            const QPair<int, int> loc = state.mcp()->locateClip(produced.at(i).toString());
            QCOMPARE(state.project()->tracks().at(loc.first).clips.at(loc.second).name,
                     QStringLiteral("%1 (%2)").arg(base).arg(i + 1));
        }
    }

    // However many cuts it made, it is one step.
    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(dispatcher.inspect({}).value(QStringLiteral("clips")).toInt(), clipsBefore);
}

void McpTest::snapClipsToBeatsRespectsMaxDistance()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("clicks.wav"));
    QVERIFY(writeClickTrack(source, 12));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(!importAndPlace(dispatcher, source, 0.0).isEmpty());

    const QJsonObject beats = dispatcher.applyOne(
        QStringLiteral("detect_beats"),
        {{QStringLiteral("start"), 0.0}, {QStringLiteral("duration"), 10.0}});
    QVERIFY(beats.value(QStringLiteral("ok")).toBool());
    if (beats.value(QStringLiteral("beats")).toArray().isEmpty())
        QSKIP("no tempo found in the generated click track");

    // A title on its own lane, deliberately nowhere near a beat.
    const QJsonObject text = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 20.0}});
    QVERIFY(text.value(QStringLiteral("ok")).toBool());
    const QString title = text.value(QStringLiteral("id")).toString();

    const QJsonObject snapped = dispatcher.applyOne(
        QStringLiteral("snap_clips_to_beats"),
        {{QStringLiteral("clips"), QJsonArray{title}}, {QStringLiteral("max_distance"), 0.25}});
    QVERIFY(snapped.value(QStringLiteral("ok")).toBool());
    QCOMPARE(snapped.value(QStringLiteral("moved")).toArray().size(), 0);

    const QJsonArray skipped = snapped.value(QStringLiteral("skipped")).toArray();
    QCOMPARE(skipped.size(), 1);
    QCOMPARE(skipped.at(0).toObject().value(QStringLiteral("reason")).toString(),
             QStringLiteral("too_far"));

    // With a wide enough window it does move, and reports where it actually landed.
    const QJsonObject wide = dispatcher.applyOne(
        QStringLiteral("snap_clips_to_beats"),
        {{QStringLiteral("clips"), QJsonArray{title}}, {QStringLiteral("max_distance"), 60.0}});
    QVERIFY(wide.value(QStringLiteral("ok")).toBool());
    const QJsonArray moved = wide.value(QStringLiteral("moved")).toArray();
    QCOMPARE(moved.size(), 1);
    QVERIFY(moved.at(0).toObject().contains(QStringLiteral("to")));
}

// normalize_volume measures the clip *through* its current volume, so the correction has to be
// relative to it. Writing the gain absolutely threw the existing level away and made a second call
// with the same target land somewhere else.
// duck_under used to sample one rest level at the playhead and write it flat at every span, and
// to append keys on every run rather than replacing the ones it wrote. Run twice with the same
// arguments it therefore pumped, because each pass read its rest level off the curve the previous
// pass had already pulled down.
void McpTest::duckUnderIsIdempotentAndKeepsTheEnvelope()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString voice = dir.filePath(QStringLiteral("voice.wav"));
    QVERIFY(writeHalfSilentTone(voice)); // 2 s of tone then 2 s of silence
    const QString bed = dir.filePath(QStringLiteral("bed.wav"));
    QVERIFY(runFfmpeg({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                       QStringLiteral("sine=frequency=220:sample_rate=48000:duration=12"),
                       QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"), bed}));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QString music = importAndPlace(dispatcher, bed, 0.0);
    QVERIFY(!music.isEmpty());

    // The voice needs its own lane, and it must not start at zero: with `start - attack` clamped to
    // the head of the clip, the key times would stop depending on the attack at all.
    const QJsonObject importedVoice = dispatcher.applyOne(
        QStringLiteral("import_media"), {{QStringLiteral("paths"), QJsonArray{voice}}});
    QVERIFY2(importedVoice.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(importedVoice).toJson(QJsonDocument::Compact)));
    const QJsonObject placedVoice = dispatcher.applyOne(
        QStringLiteral("place_clip"),
        {{QStringLiteral("asset"), QStringLiteral("voice.wav")}, {QStringLiteral("at"), 2.0},
         {QStringLiteral("new_track"), true}});
    QVERIFY2(placedVoice.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(placedVoice).toJson(QJsonDocument::Compact)));
    const QString speech = placedVoice.value(QStringLiteral("id")).toString();
    QCOMPARE(placedVoice.value(QStringLiteral("start")).toDouble(), 2.0);

    const auto duck = [&](double attack) {
        return dispatcher.applyOne(
            QStringLiteral("duck_under"),
            {{QStringLiteral("clip"), music}, {QStringLiteral("over_clips"), QJsonArray{speech}},
             {QStringLiteral("amount"), 0.3}, {QStringLiteral("attack"), attack}});
    };
    const auto volumeKeys = [&] {
        const QJsonObject keys = dispatcher.applyOne(
            QStringLiteral("list_keyframes"),
            {{QStringLiteral("clip"), music}, {QStringLiteral("prop"), QStringLiteral("volume")}});
        return keys.value(QStringLiteral("keys")).toArray();
    };

    const QJsonObject first = duck(0.12);
    QVERIFY2(first.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(first).toJson(QJsonDocument::Compact)));
    const QJsonArray afterFirst = volumeKeys();
    QVERIFY2(afterFirst.size() >= 4,
             qPrintable(QStringLiteral("expected a dip, got %1 keys").arg(afterFirst.size())));

    // Re-running with a different attack moves the key times. The op owns those windows, so the
    // second pass must replace its own work rather than interleaving a second set of keys.
    const QJsonObject moved = duck(0.4);
    QVERIFY2(moved.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(moved).toJson(QJsonDocument::Compact)));
    const QJsonArray afterMoved = volumeKeys();
    QVERIFY2(afterMoved.size() == afterFirst.size(),
             qPrintable(QStringLiteral("keys grew from %1 to %2 when the attack changed")
                            .arg(afterFirst.size()).arg(afterMoved.size())));

    // And the rest level must not have crept toward the ducked level on the way.
    QCOMPARE(moved.value(QStringLiteral("rest")).toDouble(),
             first.value(QStringLiteral("rest")).toDouble());

    // Running it again unchanged must leave the curve exactly as it was.
    const QJsonObject second = duck(0.4);
    QVERIFY2(second.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(second).toJson(QJsonDocument::Compact)));
    const QJsonArray afterSecond = volumeKeys();
    QCOMPARE(afterSecond.size(), afterMoved.size());
    for (int i = 0; i < afterMoved.size(); ++i) {
        const QJsonObject a = afterMoved.at(i).toObject();
        const QJsonObject b = afterSecond.at(i).toObject();
        QVERIFY2(qAbs(a.value(QStringLiteral("value")).toDouble()
                      - b.value(QStringLiteral("value")).toDouble()) < 1e-6,
                 qPrintable(QStringLiteral("key %1 moved from %2 to %3 on a repeat run")
                                .arg(i)
                                .arg(a.value(QStringLiteral("value")).toDouble())
                                .arg(b.value(QStringLiteral("value")).toDouble())));
    }
}

void McpTest::adjustVolumeShiftsWholeCurve()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject text = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 0.0}});
    QVERIFY(text.value(QStringLiteral("ok")).toBool());
    const QString clip = text.value(QStringLiteral("id")).toString();

    QVERIFY(dispatcher.applyOne(QStringLiteral("set_volume"),
                                {{QStringLiteral("clip"), clip}, {QStringLiteral("value"), 0.5}})
                .value(QStringLiteral("ok")).toBool());
    const QJsonObject up = dispatcher.applyOne(
        QStringLiteral("adjust_volume"), {{QStringLiteral("clip"), clip}, {QStringLiteral("gain_db"), 6.0}});
    QVERIFY2(up.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(up).toJson(QJsonDocument::Compact)));
    QVERIFY(qAbs(up.value(QStringLiteral("volume")).toDouble() - 0.5 * std::pow(10.0, 6.0 / 20.0)) < 0.002);

    const QJsonObject loud = dispatcher.applyOne(
        QStringLiteral("adjust_volume"), {{QStringLiteral("clip"), clip}, {QStringLiteral("gain_db"), 60.0}});
    QCOMPARE(loud.value(QStringLiteral("volume")).toDouble(), 2.0);

    const QJsonObject bad = dispatcher.applyOne(
        QStringLiteral("adjust_volume"), {{QStringLiteral("clip"), clip}, {QStringLiteral("gain_db"), 500.0}});
    QCOMPARE(bad.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
}

void McpTest::normalizeVolumeIsRelativeAndIdempotent()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("tone.wav"));
    QVERIFY(writeHalfSilentTone(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 0.0);
    QVERIFY(!clip.isEmpty());

    const QJsonObject first = dispatcher.applyOne(
        QStringLiteral("normalize_volume"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("target_lufs"), -20.0}});
    QVERIFY2(first.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(first).toJson(QJsonDocument::Compact)));
    const double firstVolume = first.value(QStringLiteral("value")).toDouble();
    QVERIFY(firstVolume > 0.0);

    // Already at the target: the second pass must barely move it.
    const QJsonObject second = dispatcher.applyOne(
        QStringLiteral("normalize_volume"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("target_lufs"), -20.0}});
    QVERIFY2(second.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(second).toJson(QJsonDocument::Compact)));
    const double secondVolume = second.value(QStringLiteral("value")).toDouble();
    QVERIFY2(qAbs(secondVolume - firstVolume) < 0.05 * firstVolume,
             qPrintable(QStringLiteral("first %1 then %2").arg(firstVolume).arg(secondVolume)));
    QVERIFY2(qAbs(second.value(QStringLiteral("measured_lufs")).toDouble() + 20.0) < 1.0,
             qPrintable(QStringLiteral("measured %1 after normalising to -20")
                            .arg(second.value(QStringLiteral("measured_lufs")).toDouble())));
}

// Times come back over MCP rounded to 3 decimals, so a caller that reads a keyframe's time and
// writes a new value at it is up to 500 us away from the key it means. The write used to mint a
// second key beside the first, which then fought with it on playback.
// Keyframe times are relative to the clip, and the write was clamped only at the low end. A write
// made with the playhead past the clip stored a key beyond its end — one that can never render but
// still bends the curve up to it — and the whole class of stray keys was invisible until something
// drifted on screen.
void McpTest::keyframeWritesStayInsideTheClip()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject text = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 2.0}});
    QVERIFY(text.value(QStringLiteral("ok")).toBool());
    const QString clip = text.value(QStringLiteral("id")).toString();
    const double start = text.value(QStringLiteral("start")).toDouble();
    const double end = start + text.value(QStringLiteral("dur")).toDouble();
    QVERIFY(end > start);

    // Well past the end, and well before the start.
    for (const double at : {end + 5.0, start - 5.0}) {
        QVERIFY(dispatcher
                    .applyOne(QStringLiteral("set_keyframe"),
                              {{QStringLiteral("clip"), clip},
                               {QStringLiteral("prop"), QStringLiteral("opacity")},
                               {QStringLiteral("at"), at}, {QStringLiteral("value"), 0.5}})
                    .value(QStringLiteral("ok"))
                    .toBool());
    }

    const QJsonObject keys = dispatcher.applyOne(
        QStringLiteral("list_keyframes"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("opacity")}});
    QVERIFY(keys.value(QStringLiteral("ok")).toBool());
    for (const QJsonValue &v : keys.value(QStringLiteral("keys")).toArray()) {
        const double at = v.toObject().value(QStringLiteral("seconds")).toDouble();
        QVERIFY2(at >= start - 1e-6 && at <= end + 1e-6,
                 qPrintable(QStringLiteral("key at %1 is outside the clip [%2, %3]")
                                .arg(at).arg(start).arg(end)));
    }
}

void McpTest::writingAtAKeyframeReadbackTimeReusesTheKey()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject text = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 0.0}});
    QVERIFY(text.value(QStringLiteral("ok")).toBool());
    const QString clip = text.value(QStringLiteral("id")).toString();

    // A time that does not survive 3-decimal rounding intact.
    const double awkward = 1.23456;
    QVERIFY(dispatcher
                .applyOne(QStringLiteral("set_keyframe"),
                          {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("opacity")},
                           {QStringLiteral("at"), awkward}, {QStringLiteral("value"), 0.4}})
                .value(QStringLiteral("ok"))
                .toBool());

    const QJsonObject read = dispatcher.applyOne(
        QStringLiteral("list_keyframes"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("opacity")}});
    QVERIFY(read.value(QStringLiteral("ok")).toBool());
    QCOMPARE(read.value(QStringLiteral("keys")).toArray().size(), 1);
    const double exact = read.value(QStringLiteral("keys")).toArray().at(0).toObject()
                             .value(QStringLiteral("seconds")).toDouble();
    // What a client actually receives: replies are rounded to 3 decimals on the way out, so this
    // is the number the caller has to write back with. In-process the dispatcher hands back full
    // precision, so round it here the way the wire would.
    const double reported = std::round(exact * 1000.0) / 1000.0;
    QVERIFY2(!qFuzzyCompare(reported, exact), "the rounded time was expected to differ");

    // Writing at the time the reply gave must land on the key that is already there.
    QVERIFY(dispatcher
                .applyOne(QStringLiteral("set_keyframe"),
                          {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("opacity")},
                           {QStringLiteral("at"), reported}, {QStringLiteral("value"), 0.9}})
                .value(QStringLiteral("ok"))
                .toBool());

    const QJsonObject after = dispatcher.applyOne(
        QStringLiteral("list_keyframes"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("opacity")}});
    const QJsonArray keys = after.value(QStringLiteral("keys")).toArray();
    QVERIFY2(keys.size() == 1,
             qPrintable(QStringLiteral("expected one key, got %1").arg(keys.size())));
    QCOMPARE(keys.at(0).toObject().value(QStringLiteral("value")).toDouble(), 0.9);

    // A key the author really did put close by is still its own key.
    QVERIFY(dispatcher
                .applyOne(QStringLiteral("set_keyframe"),
                          {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("opacity")},
                           {QStringLiteral("at"), awkward + 0.02}, {QStringLiteral("value"), 0.1}})
                .value(QStringLiteral("ok"))
                .toBool());
    const QJsonObject distinct = dispatcher.applyOne(
        QStringLiteral("list_keyframes"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("opacity")}});
    QCOMPARE(distinct.value(QStringLiteral("keys")).toArray().size(), 2);
}

void McpTest::keyframeEasingThroughMcp()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject text = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 0.0}});
    QVERIFY(text.value(QStringLiteral("ok")).toBool());
    const QString clip = text.value(QStringLiteral("id")).toString();
    for (const double at : {0.0, 1.0, 2.0}) {
        QVERIFY(dispatcher
                    .applyOne(QStringLiteral("set_keyframe"),
                              {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("opacity")},
                               {QStringLiteral("at"), at}, {QStringLiteral("value"), 0.2 * (at + 1.0)}})
                    .value(QStringLiteral("ok"))
                    .toBool());
    }

    const QJsonObject presets = dispatcher.applyOne(QStringLiteral("list_easing_presets"), {});
    QVERIFY(presets.value(QStringLiteral("ok")).toBool());
    QStringList ids;
    for (const QJsonValue &v : presets.value(QStringLiteral("presets")).toArray()) {
        ids.append(v.toObject().value(QStringLiteral("id")).toString());
        QVERIFY(!v.toObject().contains(QStringLiteral("samples")));
    }
    QVERIFY(ids.contains(QStringLiteral("elasticOut")));
    QVERIFY(ids.contains(QStringLiteral("linear")));

    auto keysOf = [&]() {
        return dispatcher
            .applyOne(QStringLiteral("list_keyframes"),
                      {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("opacity")}})
            .value(QStringLiteral("keys"))
            .toArray();
    };
    auto setEasing = [&](QJsonObject extra) {
        extra.insert(QStringLiteral("clip"), clip);
        extra.insert(QStringLiteral("prop"), QStringLiteral("opacity"));
        return dispatcher.applyOne(QStringLiteral("set_keyframe_easing"), extra);
    };

    QVERIFY(setEasing({{QStringLiteral("at"), 0.0}, {QStringLiteral("preset"), QStringLiteral("cubicOut")}})
                .value(QStringLiteral("ok"))
                .toBool());
    QCOMPARE(keysOf().at(0).toObject().value(QStringLiteral("segmentEasing")).toString(), QStringLiteral("cubicOut"));
    QVERIFY(!keysOf().at(2).toObject().contains(QStringLiteral("segmentEasing")));

    QVERIFY(setEasing({{QStringLiteral("at"), 1.0},
                       {QStringLiteral("bezier"), QJsonArray{0.1, 0.7, 0.2, 1.0}}})
                .value(QStringLiteral("ok"))
                .toBool());
    const QJsonObject bezier = keysOf().at(1).toObject().value(QStringLiteral("segmentEasing")).toObject();
    QCOMPARE(bezier.value(QStringLiteral("kind")).toString(), QStringLiteral("bezier"));
    QCOMPARE(bezier.value(QStringLiteral("x1")).toDouble(), 0.1);

    QVERIFY(setEasing({{QStringLiteral("at"), 0.0}, {QStringLiteral("fn"), QStringLiteral("bounceOut")}})
                .value(QStringLiteral("ok"))
                .toBool());
    // bounceOut at the default amplitude and period is the built-in preset, so the readback names it.
    QCOMPARE(keysOf().at(0).toObject().value(QStringLiteral("segmentEasing")).toString(), QStringLiteral("bounceOut"));

    QVERIFY(setEasing({{QStringLiteral("all"), true}, {QStringLiteral("preset"), QStringLiteral("expoIn")}})
                .value(QStringLiteral("ok"))
                .toBool());
    QCOMPARE(keysOf().at(0).toObject().value(QStringLiteral("segmentEasing")).toString(), QStringLiteral("expoIn"));
    QCOMPARE(keysOf().at(1).toObject().value(QStringLiteral("segmentEasing")).toString(), QStringLiteral("expoIn"));

    const QJsonObject unknown = setEasing({{QStringLiteral("at"), 0.0}, {QStringLiteral("preset"), QStringLiteral("noSuchCurve")}});
    QVERIFY(!unknown.value(QStringLiteral("ok")).toBool());
    QCOMPARE(unknown.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    const QJsonObject twoShapes = setEasing({{QStringLiteral("at"), 0.0}, {QStringLiteral("preset"), QStringLiteral("linear")},
                                             {QStringLiteral("fn"), QStringLiteral("elasticIn")}});
    QVERIFY(!twoShapes.value(QStringLiteral("ok")).toBool());
    QCOMPARE(twoShapes.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
}

void McpTest::bulkSmoothKeyframesAndUnlinkedTangents()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(state.positionLinked());

    const QJsonObject text = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 0.0}});
    const QString clip = text.value(QStringLiteral("id")).toString();
    auto call = [&](const char *tool, QJsonObject args) {
        args.insert(QStringLiteral("clip"), clip);
        return dispatcher.applyOne(QString::fromLatin1(tool), args);
    };
    auto keysOf = [&](const char *prop) {
        return call("list_keyframes", {{QStringLiteral("prop"), QString::fromLatin1(prop)}})
            .value(QStringLiteral("keys")).toArray();
    };

    const int undoBefore = state.undoIndex();
    QJsonObject r = call("set_keyframes",
                         {{QStringLiteral("keys"),
                           QJsonObject{{QStringLiteral("positionX"), QJsonArray{QJsonArray{0.0, 0.0}, QJsonArray{1.0, 100.0}, QJsonArray{2.0, 50.0}}},
                                       {QStringLiteral("positionY"), QJsonArray{QJsonObject{{QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 0.0}},
                                                                        QJsonObject{{QStringLiteral("at"), 2.0}, {QStringLiteral("value"), 20.0}}}}}},
                          {QStringLiteral("interpolation"), QStringLiteral("smooth")}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QCOMPARE(r.value(QStringLiteral("written")).toObject().value(QStringLiteral("positionX")).toInt(), 3);
    QCOMPARE(state.undoIndex(), undoBefore + 1);
    QCOMPARE(keysOf("positionX").size(), 3);
    QCOMPARE(keysOf("positionY").size(), 2);
    const QJsonObject mid = keysOf("positionX").at(1).toObject();
    // slope = (50 - 0) / 2 s = 25/s; handles are a third of a 1 s segment.
    QVERIFY(qAbs(mid.value(QStringLiteral("outDx")).toDouble() - 1.0 / 3.0) < 1e-3);
    QVERIFY(qAbs(mid.value(QStringLiteral("outDy")).toDouble() - 25.0 / 3.0) < 1e-3);
    QVERIFY(qAbs(mid.value(QStringLiteral("inDy")).toDouble() + 25.0 / 3.0) < 1e-3);

    r = call("set_keyframes", {{QStringLiteral("keys"), QJsonObject{{QStringLiteral("positionX"), QJsonArray{QJsonArray{0.0, 5.0}, QJsonArray{1.5, 6.0}}}}},
                               {QStringLiteral("replace"), true}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(keysOf("positionX").size(), 2);
    QCOMPARE(keysOf("positionX").at(0).toObject().value(QStringLiteral("outDy")).toDouble(), 0.0);

    r = call("set_keyframes", {{QStringLiteral("keys"), QJsonObject{{QStringLiteral("positionX"), QJsonArray{QJsonArray{0.0, 9.0}}},
                                                                    {QStringLiteral("nope.prop"), QJsonArray{QJsonArray{0.0, 1.0}}}}},
                               {QStringLiteral("replace"), true}});
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(keysOf("positionX").size(), 2);
    QCOMPARE(keysOf("positionX").at(0).toObject().value(QStringLiteral("value")).toDouble(), 5.0);

    QVERIFY(!call("set_keyframes", {{QStringLiteral("keys"), QJsonObject{{QStringLiteral("positionX"), QJsonArray{QJsonArray{0.0}}}}}})
                 .value(QStringLiteral("ok")).toBool());
    QVERIFY(!call("set_keyframes", {{QStringLiteral("keys"), QJsonObject{{QStringLiteral("positionX"), QJsonArray{QJsonArray{0.0, 1.0}}}}},
                                    {QStringLiteral("interpolation"), QStringLiteral("wobbly")}})
                 .value(QStringLiteral("ok")).toBool());

    // x and y tangents are independent over MCP although the editor's link toggle is on.
    call("set_keyframes", {{QStringLiteral("keys"),
                            QJsonObject{{QStringLiteral("positionX"), QJsonArray{QJsonArray{0.0, 0.0}, QJsonArray{1.0, 100.0}}},
                                        {QStringLiteral("positionY"), QJsonArray{QJsonArray{0.0, 0.0}, QJsonArray{1.0, 100.0}}}}},
                           {QStringLiteral("replace"), true}});
    auto tangents = [&](const char *prop, double outDy) {
        return call("set_keyframe_tangents", {{QStringLiteral("prop"), QString::fromLatin1(prop)}, {QStringLiteral("at"), 0.0},
                                              {QStringLiteral("outDx"), 0.2}, {QStringLiteral("outDy"), outDy}});
    };
    QVERIFY(tangents("positionX", 30.0).value(QStringLiteral("ok")).toBool());
    QVERIFY(tangents("positionY", 70.0).value(QStringLiteral("ok")).toBool());
    QCOMPARE(keysOf("positionX").at(0).toObject().value(QStringLiteral("outDy")).toDouble(), 30.0);
    QCOMPARE(keysOf("positionY").at(0).toObject().value(QStringLiteral("outDy")).toDouble(), 70.0);
    QVERIFY(state.positionLinked());

    QVERIFY(call("set_keyframe_tangents", {{QStringLiteral("prop"), QStringLiteral("positionX")}, {QStringLiteral("at"), 0.0},
                                           {QStringLiteral("outDx"), 0.2}, {QStringLiteral("outDy"), 10.0},
                                           {QStringLiteral("linked"), true}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(keysOf("positionY").at(0).toObject().value(QStringLiteral("outDy")).toDouble(), 10.0);

    // Per-key and whole-property smooth.
    call("set_keyframes", {{QStringLiteral("keys"),
                            QJsonObject{{QStringLiteral("positionX"), QJsonArray{QJsonArray{0.0, 0.0}, QJsonArray{1.0, 10.0}, QJsonArray{2.0, 0.0}}}}},
                           {QStringLiteral("replace"), true}});
    state.setPlayheadSeconds(0.25);
    for (const char *mode : {"ease", "linear", "hold"}) {
        QVERIFY(call("set_keyframe_interpolation", {{QStringLiteral("prop"), QStringLiteral("positionX")}, {QStringLiteral("at"), 1.0},
                                                    {QStringLiteral("mode"), QString::fromLatin1(mode)}})
                    .value(QStringLiteral("ok")).toBool());
        QCOMPARE(state.playheadSeconds(), 0.25);
    }
    QCOMPARE(keysOf("positionX").at(1).toObject().value(QStringLiteral("hold")).toBool(), true);
    QVERIFY(call("set_keyframe", {{QStringLiteral("prop"), QStringLiteral("positionX")}, {QStringLiteral("at"), 1.0}, {QStringLiteral("value"), 10.0}})
                .value(QStringLiteral("ok")).toBool());
    const QJsonObject unknownProp = call("set_keyframe", {{QStringLiteral("prop"), QStringLiteral("text.nope")}, {QStringLiteral("at"), 1.0},
                                                          {QStringLiteral("value"), 1.0}});
    QVERIFY(!unknownProp.value(QStringLiteral("ok")).toBool());
    QCOMPARE(unknownProp.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(!state.setClipKeyframe(0, 0, QStringLiteral("nope"), 1.0, 1.0));
    QVERIFY(call("set_keyframe_interpolation", {{QStringLiteral("prop"), QStringLiteral("positionX")}, {QStringLiteral("at"), 1.0},
                                                {QStringLiteral("mode"), QStringLiteral("smooth")}})
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(qAbs(keysOf("positionX").at(1).toObject().value(QStringLiteral("outDx")).toDouble() - 1.0 / 3.0) < 1e-3);
    QCOMPARE(keysOf("positionX").at(0).toObject().value(QStringLiteral("outDx")).toDouble(), 0.0);
    QVERIFY(call("set_keyframe_easing", {{QStringLiteral("prop"), QStringLiteral("positionX")}, {QStringLiteral("all"), true},
                                         {QStringLiteral("smooth"), true}})
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(qAbs(keysOf("positionX").at(0).toObject().value(QStringLiteral("outDx")).toDouble() - 1.0 / 3.0) < 1e-3);
}

void McpTest::setVolumeRoundTrips()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject text = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 0.0}});
    QVERIFY(text.value(QStringLiteral("ok")).toBool());
    const QString clip = text.value(QStringLiteral("id")).toString();

    const QJsonObject set = dispatcher.applyOne(
        QStringLiteral("set_volume"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("value"), 0.5}});
    QVERIFY2(set.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(set).toJson(QJsonDocument::Compact)));
    QCOMPARE(set.value(QStringLiteral("value")).toDouble(), 0.5);
    QCOMPARE(set.value(QStringLiteral("volumeKeys")).toInt(), 1);

    const QJsonObject keys = dispatcher.applyOne(
        QStringLiteral("list_keyframes"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("volume")}});
    QVERIFY(keys.value(QStringLiteral("ok")).toBool());
    const QJsonArray points = keys.value(QStringLiteral("keys")).toArray();
    QCOMPARE(points.size(), 1);
    QCOMPARE(points.at(0).toObject().value(QStringLiteral("value")).toDouble(), 0.5);

    // Out of range is refused by the schema range before the mixer sees it.
    const QJsonObject loud = dispatcher.applyOne(
        QStringLiteral("set_volume"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("value"), 9.0}});
    QCOMPARE(loud.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(loud.value(QStringLiteral("detail")).toString().contains(QStringLiteral("0..2")));
}

void McpTest::audioReadOpsAreNotUndoable()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject result = dispatcher.apply(
        {{QStringLiteral("ops"),
          QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("audio_summary")}},
                     QJsonObject{{QStringLiteral("tool"), QStringLiteral("list_shapes")}},
                     QJsonObject{{QStringLiteral("tool"), QStringLiteral("set_beat_layers")},
                                 {QStringLiteral("args"),
                                  QJsonObject{{QStringLiteral("grid"), true}}}}}}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(result).toJson(QJsonDocument::Compact)));
    QVERIFY(!state.undoAvailable());
}

// The payoff of the whole toolbox: extraSnapTargets() already feeds drift::snapTime, so arming
// the grid makes every ordinary placement op quantise without asking for it. Nothing in the
// audio ops themselves would fail if this stopped working, so it needs its own test.
void McpTest::armedBeatGridMakesMoveClipSnap()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("clicks.wav"));
    QVERIFY(writeClickTrack(source, 12));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(!importAndPlace(dispatcher, source, 0.0).isEmpty());

    const QJsonObject beats = dispatcher.applyOne(
        QStringLiteral("detect_beats"),
        {{QStringLiteral("start"), 0.0}, {QStringLiteral("duration"), 10.0}});
    QVERIFY(beats.value(QStringLiteral("ok")).toBool());
    const QJsonArray grid = beats.value(QStringLiteral("beats")).toArray();
    if (grid.isEmpty())
        QSKIP("no tempo found in the generated click track");

    // Two beats, seconds apart. They have to be different targets: snapTime does not exclude the
    // clip being moved, so aiming the armed move at where the unarmed one already parked the
    // clip would snap it to itself at distance 0 and prove nothing.
    //
    // Mid-range, so neither is near the targets snapTime always has (0, the playhead, and every
    // clip edge). The title goes on its own text track, so the music clip is not in its way.
    double unarmedBeat = 0.0;
    double beat = 0.0;
    for (const QJsonValue &v : grid) {
        const double t = v.toDouble();
        if (unarmedBeat <= 0.0 && t > 3.0)
            unarmedBeat = t;
        else if (unarmedBeat > 0.0 && t > unarmedBeat + 2.0) {
            beat = t;
            break;
        }
    }
    if (unarmedBeat <= 0.0 || beat <= 0.0)
        QSKIP("no usable pair of beats in the analysed range");

    const QJsonObject text = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 30.0}});
    QVERIFY(text.value(QStringLiteral("ok")).toBool());
    const QString title = text.value(QStringLiteral("id")).toString();

    // Grid off: the clip lands exactly where it was told, 40 ms off the beat.
    const QJsonObject unarmed = dispatcher.applyOne(
        QStringLiteral("move_clip"),
        {{QStringLiteral("clip"), title}, {QStringLiteral("at"), unarmedBeat + 0.04}});
    QVERIFY(unarmed.value(QStringLiteral("ok")).toBool());
    QVERIFY2(std::abs(unarmed.value(QStringLiteral("placed")).toDouble() - (unarmedBeat + 0.04))
                 < 0.005,
             qPrintable(QJsonDocument(unarmed).toJson(QJsonDocument::Compact)));

    const QJsonObject layers = dispatcher.applyOne(QStringLiteral("set_beat_layers"),
                                                   {{QStringLiteral("grid"), true}});
    QVERIFY2(layers.value(QStringLiteral("snapTargets")).toInt() > 0,
             qPrintable(QJsonDocument(layers).toJson(QJsonDocument::Compact)));

    // Grid on: the same 40 ms miss is now pulled onto the beat.
    const QJsonObject armed = dispatcher.applyOne(
        QStringLiteral("move_clip"),
        {{QStringLiteral("clip"), title}, {QStringLiteral("at"), beat + 0.04}});
    QVERIFY(armed.value(QStringLiteral("ok")).toBool());
    QVERIFY2(std::abs(armed.value(QStringLiteral("placed")).toDouble() - beat) < 0.005,
             qPrintable(QStringLiteral("beat=%1 targets=%2 reply=%3")
                            .arg(beat)
                            .arg(layers.value(QStringLiteral("snapTargets")).toInt())
                            .arg(QString::fromUtf8(
                                QJsonDocument(armed).toJson(QJsonDocument::Compact)))));
}

// --- scene toolbox ----------------------------------------------------------

void McpTest::sceneToolboxExposesSchemas()
{
    const QJsonObject box = drift::mcp::toolboxPayload(QStringLiteral("scene"));
    QVERIFY(box.value(QStringLiteral("ok")).toBool());

    QStringList names;
    for (const QJsonValue &v : box.value(QStringLiteral("tools")).toArray())
        names.append(v.toObject().value(QStringLiteral("name")).toString());

    for (const char *expected : {"detect_scenes", "list_scenes", "describe_clip", "find_scenes",
                                 "split_on_scenes", "bookmark_scenes"}) {
        QVERIFY2(names.contains(QLatin1String(expected)), expected);
    }

    // ai_capabilities belongs to the ai toolbox, not scene.
    const QJsonObject ai = drift::mcp::toolboxPayload(QStringLiteral("ai"));
    QStringList aiNames;
    for (const QJsonValue &v : ai.value(QStringLiteral("tools")).toArray())
        aiNames.append(v.toObject().value(QStringLiteral("name")).toString());
    QVERIFY(aiNames.contains(QStringLiteral("ai_capabilities")));
}

void McpTest::sceneOpsRequireAnalysisFirst()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    // Reading before scanning must say so, rather than returning an empty success that an
    // agent would read as "this clip has no scenes".
    for (const char *tool : {"list_scenes", "describe_clip"}) {
        const QJsonObject result = dispatcher.applyOne(QLatin1String(tool), {});
        QCOMPARE(result.value(QStringLiteral("ok")).toBool(), false);
        QCOMPARE(result.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    }

    // find_scenes searches the cache rather than the live analysis, so an empty timeline is a
    // legitimate empty result, not an error.
    const QJsonObject found = dispatcher.applyOne(QStringLiteral("find_scenes"), {});
    QVERIFY(found.value(QStringLiteral("ok")).toBool());
    QCOMPARE(found.value(QStringLiteral("n")).toInt(), 0);

    // Scene detection on a text clip is a bad request, not a crash.
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    const QString id =
        state.mcp()->compactClip(state.selectedTrack(), state.selectedClip())
            .value(QStringLiteral("id")).toString();
    const QJsonObject onText = dispatcher.applyOne(
        QStringLiteral("detect_scenes"), QJsonObject{{QStringLiteral("clip"), id}});
    QCOMPARE(onText.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(onText.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
}

void McpTest::sceneWorkflowEndToEnd()
{
    const QString ffmpeg = ffmpegPath();
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // Four visually distinct three-second shots, so the cuts are at 3, 6 and 9 seconds.
    QStringList parts;
    for (int i = 0; i < 4; ++i) {
        const QString part = dir.filePath(QStringLiteral("part%1.mp4").arg(i));
        QProcess proc;
        proc.start(ffmpeg, {QStringLiteral("-y"),
                            QStringLiteral("-f"), QStringLiteral("lavfi"),
                            QStringLiteral("-i"),
                            QStringLiteral("testsrc2=size=320x180:rate=30:duration=3"),
                            QStringLiteral("-filter:v"),
                            QStringLiteral("hue=h=%1").arg(i * 90),
                            QStringLiteral("-c:v"), QStringLiteral("libx264"),
                            QStringLiteral("-preset"), QStringLiteral("ultrafast"),
                            QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), part});
        QVERIFY(proc.waitForFinished(120000) && proc.exitCode() == 0);
        parts.append(part);
    }

    const QString listFile = dir.filePath(QStringLiteral("list.txt"));
    {
        QFile f(listFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        for (const QString &part : parts)
            f.write(QStringLiteral("file '%1'\n").arg(part).toUtf8());
    }
    const QString source = dir.filePath(QStringLiteral("cuts.mp4"));
    {
        QProcess proc;
        proc.start(ffmpeg, {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("concat"),
                            QStringLiteral("-safe"), QStringLiteral("0"),
                            QStringLiteral("-i"), listFile,
                            QStringLiteral("-c"), QStringLiteral("copy"), source});
        QVERIFY(proc.waitForFinished(120000) && proc.exitCode() == 0);
    }

    AssetLibrary library;
    AppController state(&library);

    drift::Project &project = *state.project();
    drift::Track track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Clip clip;
    clip.id = QStringLiteral("scene-clip");
    clip.type = drift::ClipType::Video;
    clip.path = source;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(12.0);
    clip.srcIn = 0;
    clip.srcOut = drift::secondsToUs(12.0);
    track.clips.append(clip);
    project.tracks().clear();
    project.tracks().append(track);

    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject clipRef{{QStringLiteral("clip"), QStringLiteral("scene-clip")}};

    QSignalSpy finished(state.scenes(), &SceneDetectController::finished);
    const QJsonObject started = dispatcher.applyOne(QStringLiteral("detect_scenes"), clipRef);
    QVERIFY2(started.value(QStringLiteral("ok")).toBool(),
             qPrintable(started.value(QStringLiteral("detail")).toString()));

    // Either it started asynchronously, or a previous run left a usable cache entry.
    if (!started.value(QStringLiteral("cached")).toBool()) {
        QVERIFY(started.value(QStringLiteral("started")).toBool());
        QVERIFY2(finished.wait(180000), "scene detection did not finish");
        QVERIFY2(finished.at(0).at(0).toBool(), qPrintable(finished.at(0).at(1).toString()));
    }

    // The async job is advertised where the catalog says it is.
    const QJsonObject inspect = dispatcher.inspect(
        QJsonObject{{QStringLiteral("detail"), true}});
    const QJsonObject sceneState =
        inspect.value(QStringLiteral("jobs")).toObject().value(QStringLiteral("sceneDetect")).toObject();
    QCOMPARE(sceneState.value(QStringLiteral("active")).toBool(), false);
    QCOMPARE(sceneState.value(QStringLiteral("clip")).toString(), QStringLiteral("scene-clip"));

    const QJsonObject listed = dispatcher.applyOne(QStringLiteral("list_scenes"), {});
    QVERIFY(listed.value(QStringLiteral("ok")).toBool());
    const QJsonArray scenes = listed.value(QStringLiteral("scenes")).toArray();
    QCOMPARE(scenes.size(), 4);

    // Boundaries land on the real cuts, and the timeline mapping is filled in.
    const double expected[] = {0.0, 3.0, 6.0, 9.0};
    for (int i = 0; i < scenes.size(); ++i) {
        const QJsonObject scene = scenes.at(i).toObject();
        QVERIFY2(std::abs(scene.value(QStringLiteral("start")).toDouble() - expected[i]) < 0.1,
                 qPrintable(QStringLiteral("scene %1 starts at %2")
                                .arg(i)
                                .arg(scene.value(QStringLiteral("start")).toDouble())));
        // This clip is untrimmed and unretimed, so source and timeline times coincide.
        QVERIFY(std::abs(scene.value(QStringLiteral("timeline_start")).toDouble()
                         - scene.value(QStringLiteral("start")).toDouble())
                < 0.01);
    }

    // Asking for labels without the model must fail with a message naming what to install,
    // so an agent can relay it instead of retrying. The dispatcher resolves the clip before
    // the op sees with_objects, which is why this needs a real clip rather than an empty ref.
    if (!drift::ObjectDetector::modelPresent()) {
        QJsonObject labelled = clipRef;
        labelled.insert(QStringLiteral("with_objects"), true);
        const QJsonObject refused = dispatcher.applyOne(QStringLiteral("detect_scenes"), labelled);
        QCOMPARE(refused.value(QStringLiteral("ok")).toBool(), false);
        QVERIFY2(refused.value(QStringLiteral("detail")).toString().contains(
                     QStringLiteral("object-model")),
                 qPrintable(refused.value(QStringLiteral("detail")).toString()));
    }

    // describe_clip summarises the same analysis in one call.
    const QJsonObject described = dispatcher.applyOne(QStringLiteral("describe_clip"), {});
    QVERIFY(described.value(QStringLiteral("ok")).toBool());
    QCOMPARE(described.value(QStringLiteral("scenes")).toInt(), 4);
    QCOMPARE(described.value(QStringLiteral("cuts")).toInt(), 3);
    QCOMPARE(described.value(QStringLiteral("objects_scanned")).toBool(), false);

    // find_scenes reaches the same clip through the on-disk cache.
    const QJsonObject found = dispatcher.applyOne(QStringLiteral("find_scenes"), {});
    QVERIFY(found.value(QStringLiteral("ok")).toBool());
    QCOMPARE(found.value(QStringLiteral("n")).toInt(), 4);

    // bookmark_scenes marks the three interior boundaries, not the clip's own start.
    const QJsonObject marked = dispatcher.applyOne(QStringLiteral("bookmark_scenes"), clipRef);
    QVERIFY(marked.value(QStringLiteral("ok")).toBool());
    QCOMPARE(marked.value(QStringLiteral("added")).toInt(), 3);

    // split_on_scenes: the id passed in still names the first piece, and however many cuts it
    // made it collapses into a single undo step.
    const QJsonObject split = dispatcher.applyOne(QStringLiteral("split_on_scenes"), clipRef);
    QVERIFY2(split.value(QStringLiteral("ok")).toBool(),
             qPrintable(split.value(QStringLiteral("detail")).toString()));
    QCOMPARE(split.value(QStringLiteral("clips")).toArray().size(), 4);
    QCOMPARE(split.value(QStringLiteral("clips")).toArray().at(0).toString(),
             QStringLiteral("scene-clip"));
    QCOMPARE(project.tracks().at(0).clips.size(), 4);

    QVERIFY(state.undoAvailable());
    state.undo();
    QCOMPARE(project.tracks().at(0).clips.size(), 1);
}

void McpTest::audioTagToolsNeedTheirAddons()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject findArgs{{QStringLiteral("term"), QStringLiteral("zzqx not a sound")},
                               {QStringLiteral("start"), 0.0},
                               {QStringLiteral("duration"), 5.0}};

    const QJsonObject find = dispatcher.applyOne(QStringLiteral("audio_find"), findArgs);
    QVERIFY(!find.value(QStringLiteral("ok")).toBool());
    if (!drift::ClapTagger::modelPresent()) {
        // Missing add-on: the same shape as detect_silence method:vad, with the install call.
        QCOMPARE(find.value(QStringLiteral("error")).toString(), QStringLiteral("addon_missing"));
        QVERIFY(find.value(QStringLiteral("detail")).toString().contains(QStringLiteral("install_addon({id:\"audio.clap\"})")));
        QCOMPARE(dispatcher.applyOne(QStringLiteral("audio_rank"), {{QStringLiteral("term"), QStringLiteral("zzqx not a sound")}})
                     .value(QStringLiteral("error")).toString(),
                 QStringLiteral("addon_missing"));
        QCOMPARE(dispatcher.applyOne(QStringLiteral("audio_tag"), {{QStringLiteral("start"), 0.0}, {QStringLiteral("duration"), 5.0}})
                     .value(QStringLiteral("error")).toString(),
                 QStringLiteral("addon_missing"));
        return;
    }
    if (find.value(QStringLiteral("error")).toString() == QLatin1String("addon_missing"))
        QSKIP("Audio tagging model present but unusable here (no ONNX Runtime)");
    QCOMPARE(find.value(QStringLiteral("error")).toString(), QStringLiteral("unknown_term"));
    QVERIFY(!find.value(QStringLiteral("closest")).toArray().isEmpty());
}

void McpTest::audioTagToolsAnalyseImportedAudio()
{
    const QString refDir = qEnvironmentVariable("DRIFT_AUDIO_REFDATA_DIR");
    if (refDir.isEmpty() || ffmpegPath().isEmpty() || !drift::ClapTagger::modelPresent()
        || !drift::AstClassifier::modelPresent()) {
        QSKIP("Set DRIFT_AUDIO_REFDATA_DIR, DRIFT_AUDIO_CLAP_MODEL_DIR and DRIFT_AUDIO_AST_MODEL_DIR (and have ffmpeg) to run");
    }
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("film.wav"));
    QVERIFY(runFfmpeg({QStringLiteral("-f"), QStringLiteral("f32le"), QStringLiteral("-ar"), QStringLiteral("48000"),
                       QStringLiteral("-ac"), QStringLiteral("1"), QStringLiteral("-i"),
                       QDir(refDir).filePath(QStringLiteral("film_window_0_10s.wav48k.f32")),
                       QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"), source}));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(!importAndPlace(dispatcher, source, 0.0).isEmpty());
    const QJsonObject range{{QStringLiteral("start"), 0.0}, {QStringLiteral("duration"), 10.0}};
    auto call = [&](const char *tool, QJsonObject args) {
        for (auto it = range.begin(); it != range.end(); ++it)
            args.insert(it.key(), it.value());
        const QJsonObject r = dispatcher.applyOne(QString::fromLatin1(tool), args);
        if (!r.value(QStringLiteral("ok")).toBool())
            qWarning("%s: %s", tool, qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
        return r;
    };
    if (call("audio_presence", {}).value(QStringLiteral("error")).toString() == QLatin1String("addon_missing"))
        QSKIP("Audio models present but unusable here (no ONNX Runtime)");

    const QJsonObject presence = call("audio_presence", {});
    QVERIFY(presence.value(QStringLiteral("ok")).toBool());
    QVERIFY(presence.value(QStringLiteral("music_seconds")).toDouble() > 5.0);
    QVERIFY(!presence.value(QStringLiteral("segments")).toArray().isEmpty());

    const QJsonObject tag = call("audio_tag", {});
    QVERIFY(tag.value(QStringLiteral("ok")).toBool());
    QVERIFY(!tag.value(QStringLiteral("sections")).toArray().isEmpty());
    QVERIFY(!tag.value(QStringLiteral("events")).toArray().isEmpty());
    QVERIFY(tag.value(QStringLiteral("models")).toObject().value(QStringLiteral("ast")).toBool());

    const QJsonObject find = call("audio_find", {{QStringLiteral("term"), QStringLiteral("a warm analog synth pad")}});
    QVERIFY(find.value(QStringLiteral("ok")).toBool());
    const QJsonArray moments = find.value(QStringLiteral("moments")).toArray();
    QVERIFY(!moments.isEmpty());
    QVERIFY(moments.first().toObject().value(QStringLiteral("z")).toDouble() > 1.5);

    const QJsonObject unknown = call("audio_find", {{QStringLiteral("term"), QStringLiteral("warm analog synth")}});
    QCOMPARE(unknown.value(QStringLiteral("error")).toString(), QStringLiteral("unknown_term"));
    QVERIFY(unknown.value(QStringLiteral("closest")).toArray().contains(QStringLiteral("a warm analog synth pad")));

    const QJsonObject rank = dispatcher.applyOne(QStringLiteral("audio_rank"), {{QStringLiteral("term"), QStringLiteral("a warm analog synth pad")}});
    QVERIFY2(rank.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(rank).toJson(QJsonDocument::Compact)));
    QCOMPARE(rank.value(QStringLiteral("results")).toArray().size(), 1);

    const QJsonObject sheet = call("audio_sheet", {{QStringLiteral("return"), QStringLiteral("path")}, {QStringLiteral("frames"), false}});
    QVERIFY2(sheet.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(sheet).toJson(QJsonDocument::Compact)));
    QVERIFY(!sheet.value(QStringLiteral("sections")).toArray().isEmpty());
    QVERIFY(sheet.value(QStringLiteral("presence")).toObject().value(QStringLiteral("music_seconds")).toDouble() > 5.0);
    QVERIFY(QFileInfo::exists(sheet.value(QStringLiteral("path")).toString()));
    const QJsonObject untagged = call("audio_sheet", {{QStringLiteral("return"), QStringLiteral("path")}, {QStringLiteral("frames"), false}, {QStringLiteral("tags"), false}});
    QVERIFY(untagged.value(QStringLiteral("ok")).toBool());
    QVERIFY(!untagged.contains(QStringLiteral("sections")));
}

void McpTest::aiCapabilitiesReportsMissingModels()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject result = dispatcher.applyOne(QStringLiteral("ai_capabilities"), {});
    QVERIFY(result.value(QStringLiteral("ok")).toBool());

    const QJsonArray models = result.value(QStringLiteral("models")).toArray();
    QVERIFY(models.size() >= 5);

    bool sawObjectModel = false;
    for (const QJsonValue &v : models) {
        const QJsonObject model = v.toObject();
        QVERIFY(model.contains(QStringLiteral("installed")));
        QVERIFY(!model.value(QStringLiteral("unlocks")).toString().isEmpty());
        if (model.value(QStringLiteral("kind")).toString() == QLatin1String("object-model")) {
            sawObjectModel = true;
            // Whether it is installed depends on the machine, so assert the report agrees
            // with reality rather than baking in either answer — claiming a capability that
            // then fails is the bug this op exists to prevent.
            QCOMPARE(model.value(QStringLiteral("installed")).toBool(),
                     drift::ObjectDetector::modelPresent());
        }
    }
    QVERIFY(sawObjectModel);

    // The runtime matters as much as the models: a model with nothing to execute it is not a
    // capability, so the report must name one either way.
    QVERIFY(!result.value(QStringLiteral("runtime")).toString().isEmpty());
}

void McpTest::undoExemptOpsMatchCatalogLimitations()
{
    const QJsonObject cat = drift::mcp::catalogPayload();
    QString blob;
    for (const QJsonValue &v : cat.value(QStringLiteral("limitations")).toArray())
        blob += v.toString() + QLatin1Char(' ');
    for (const QString &op : drift::mcp::undoExemptOps())
        QVERIFY2(blob.contains(op), qPrintable(op));
}

void McpTest::selectionBasedOpsExcludePlayheadOps()
{
    const QStringList ops = drift::mcp::selectionBasedOps();
    QVERIFY(ops.contains(QStringLiteral("separate_audio")));
    QVERIFY(ops.contains(QStringLiteral("copy_selection")));
    QVERIFY(!ops.contains(QStringLiteral("freeze_frame")));
    QVERIFY(!ops.contains(QStringLiteral("paste_at_playhead")));

    const QJsonObject cat = drift::mcp::catalogPayload({.brief = {}, .guide = true, .endpoints = {}});
    const QString guide = cat.value(QStringLiteral("guide")).toString();
    QVERIFY(guide.contains(QStringLiteral("freeze_frame and paste_at_playhead are playhead-based")));
}

void McpTest::inspectReportsSelectionAndUndo()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject empty = dispatcher.inspect({});
    QVERIFY(empty.value(QStringLiteral("ok")).toBool());
    QVERIFY(!empty.contains(QStringLiteral("selection")));
    const QJsonObject undo0 = empty.value(QStringLiteral("undo")).toObject();
    QCOMPARE(undo0.value(QStringLiteral("can")).toBool(), false);
    QCOMPARE(undo0.value(QStringLiteral("depth")).toInt(), 0);

    const QJsonObject added = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("Hello")}, {QStringLiteral("at"), 0.0}});
    QVERIFY(added.value(QStringLiteral("ok")).toBool());
    const QString id = added.value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());

    const QJsonObject withSel = dispatcher.inspect({});
    const QJsonObject sel = withSel.value(QStringLiteral("selection")).toObject();
    QCOMPARE(sel.value(QStringLiteral("clip")).toString(), id);
    QVERIFY(sel.contains(QStringLiteral("track")));
    QVERIFY(sel.contains(QStringLiteral("index")));
    const QJsonObject undo1 = withSel.value(QStringLiteral("undo")).toObject();
    QCOMPARE(undo1.value(QStringLiteral("can")).toBool(), true);
    QVERIFY(undo1.value(QStringLiteral("depth")).toInt() >= 1);

    QVERIFY(dispatcher.applyOne(QStringLiteral("clear_selection"), {}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!dispatcher.inspect({}).contains(QStringLiteral("selection")));
}

void McpTest::unusedAssetsAreListedAndRemoved()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate test media");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString used = dir.filePath(QStringLiteral("used.wav"));
    const QString spare = dir.filePath(QStringLiteral("spare.wav"));
    QVERIFY(writeClickTrack(used, 2));
    QVERIFY(writeClickTrack(spare, 2));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(!importAndPlace(dispatcher, used, 0.0).isEmpty());
    const QJsonObject imported = dispatcher.applyOne(
        QStringLiteral("import_media"), {{QStringLiteral("paths"), QJsonArray{spare}}});
    QVERIFY2(imported.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(imported).toJson()));
    QTRY_COMPARE(library.count(), 2);

    const auto clipsFor = [&](const QJsonObject &list, const QString &name) {
        for (const QJsonValue &v : list.value(QStringLiteral("assets")).toArray()) {
            if (v.toObject().value(QStringLiteral("name")).toString() == name)
                return v.toObject().value(QStringLiteral("clips")).toInt(-1);
        }
        return -2;
    };
    const QJsonObject withUsage = dispatcher.applyOne(QStringLiteral("list_assets"), {{QStringLiteral("usage"), true}});
    QCOMPARE(clipsFor(withUsage, QStringLiteral("used.wav")), 1);
    QCOMPARE(clipsFor(withUsage, QStringLiteral("spare.wav")), 0);
    // Without usage the rows stay as they were.
    QCOMPARE(clipsFor(dispatcher.applyOne(QStringLiteral("list_assets"), {}), QStringLiteral("used.wav")), -1);

    // An asset made from another (a stabilized render points at its original) keeps that
    // original in use with no clips: it is reported and kept.
    {
        const QString spareId = library.assetAt(1).id;
        const QString usedId = library.assetAt(0).id;
        drift::MediaAsset *render = state.project()->asset(usedId);
        QVERIFY(render);
        render->generator = QJsonObject{{QStringLiteral("sourceAssetId"), spareId}};
        const QJsonObject listed = dispatcher.applyOne(QStringLiteral("list_assets"), {{QStringLiteral("usage"), true}});
        int derived = -1;
        for (const QJsonValue &v : listed.value(QStringLiteral("assets")).toArray()) {
            if (v.toObject().value(QStringLiteral("id")).toString() == spareId)
                derived = v.toObject().value(QStringLiteral("derived")).toInt();
        }
        QCOMPARE(derived, 1);
        const QJsonObject kept = dispatcher.applyOne(QStringLiteral("remove_unused_assets"), {});
        QCOMPARE(kept.value(QStringLiteral("removed")).toInt(), 0);
        QCOMPARE(kept.value(QStringLiteral("kept_sources")).toInt(), 1);
        QCOMPARE(library.count(), 2);
        render->generator = QJsonObject();
    }

    const QJsonObject dry = dispatcher.applyOne(QStringLiteral("remove_unused_assets"), {{QStringLiteral("dry_run"), true}});
    QVERIFY(dry.value(QStringLiteral("ok")).toBool());
    QCOMPARE(dry.value(QStringLiteral("assets")).toArray().size(), 1);
    QCOMPARE(dry.value(QStringLiteral("removed")).toInt(), 0);
    QCOMPARE(library.count(), 2);

    const QJsonObject removed = dispatcher.applyOne(QStringLiteral("remove_unused_assets"), {});
    QVERIFY2(removed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(removed).toJson()));
    QCOMPARE(removed.value(QStringLiteral("removed")).toInt(), 1);
    QCOMPARE(library.count(), 1);
    QCOMPARE(library.assetAt(0).name, QStringLiteral("used.wav"));

    // One undo step brings it back; nothing left to remove after that is a no-op.
    state.undo();
    QCOMPARE(library.count(), 2);
    state.redo();
    QCOMPARE(dispatcher.applyOne(QStringLiteral("remove_unused_assets"), {}).value(QStringLiteral("removed")).toInt(), 0);
}

void McpTest::memoryStatsAndClearCache()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("video.mp4"));
    QVERIFY(writeVideoToneGapTone(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 0.0);
    QVERIFY(!clip.isEmpty());
    // Reading frames opens a decoder and fills its cache.
    const QJsonObject read = dispatcher.frames({{QStringLiteral("clip"), clip}, {QStringLiteral("n"), 4}});
    if (read.value(QStringLiteral("isError")).toBool())
        QSKIP("Compositor could not produce a frame in this environment");

    const QJsonObject stats = dispatcher.applyOne(QStringLiteral("memory_stats"), {});
    QVERIFY2(stats.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(stats).toJson()));
#if defined(Q_OS_LINUX)
    const QJsonObject process = stats.value(QStringLiteral("process")).toObject();
    QVERIFY(process.value(QStringLiteral("rss_bytes")).toDouble() > 0);
    QVERIFY(process.value(QStringLiteral("peak_rss_bytes")).toDouble()
            >= process.value(QStringLiteral("rss_bytes")).toDouble());
#endif
    const QJsonObject cache = stats.value(QStringLiteral("frame_cache")).toObject();
    QVERIFY(cache.value(QStringLiteral("budget_bytes")).toDouble() > 0);
    QVERIFY(cache.value(QStringLiteral("frames")).toInt() > 0);
    QVERIFY(cache.value(QStringLiteral("bytes")).toDouble() > 0);
    const QJsonObject decoders = stats.value(QStringLiteral("decoders")).toObject();
    QVERIFY(decoders.value(QStringLiteral("readers")).toInt() > 0);
    QVERIFY(decoders.value(QStringLiteral("video_workers")).toInt() > 0);
    QVERIFY(stats.value(QStringLiteral("undo_history")).toObject().contains(QStringLiteral("steps")));

    // Nothing is mid-decode now, so every decoder closes and its frames go with it.
    const QJsonObject cleared = dispatcher.applyOne(QStringLiteral("clear_cache"), {});
    QVERIFY2(cleared.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(cleared).toJson()));
    const QJsonObject after = cleared.value(QStringLiteral("after")).toObject();
    QCOMPARE(after.value(QStringLiteral("decoders")).toObject().value(QStringLiteral("video_workers")).toInt(), 0);
    QCOMPARE(after.value(QStringLiteral("decoders")).toObject().value(QStringLiteral("readers")).toInt(), 0);
    QCOMPARE(after.value(QStringLiteral("frame_cache")).toObject().value(QStringLiteral("frames")).toInt(), 0);
    QCOMPARE(after.value(QStringLiteral("frame_cache")).toObject().value(QStringLiteral("bytes")).toDouble(), 0.0);
    QVERIFY(cleared.value(QStringLiteral("before")).toObject().value(QStringLiteral("frame_cache")).toObject()
                .value(QStringLiteral("frames")).toInt() > 0);

    // And the clip still renders afterwards.
    QVERIFY(!dispatcher.frames({{QStringLiteral("clip"), clip}, {QStringLiteral("n"), 2}})
                 .value(QStringLiteral("isError")).toBool());
}

void McpTest::listHistoryLabelsApplyBatch()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject batch = dispatcher.apply(
        {{QStringLiteral("ops"),
          QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("add_text")},
                                 {QStringLiteral("args"),
                                  QJsonObject{{QStringLiteral("text"), QStringLiteral("A")},
                                              {QStringLiteral("at"), 0.0}}}}}}});
    QVERIFY(batch.value(QStringLiteral("ok")).toBool());

    const QJsonObject history = dispatcher.applyOne(QStringLiteral("list_history"), {});
    QVERIFY(history.value(QStringLiteral("ok")).toBool());
    const QJsonArray entries = history.value(QStringLiteral("entries")).toArray();
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries.last().toObject().value(QStringLiteral("label")).toString(),
             QStringLiteral("Origin"));
    QCOMPARE(history.value(QStringLiteral("current")).toInt(), 1);
    const QString label = entries.first().toObject().value(QStringLiteral("label")).toString();
    QVERIFY2(label.contains(QStringLiteral("add_text")), qPrintable(label));
    const QString shortHash = entries.first().toObject().value(QStringLiteral("short")).toString();
    QCOMPARE(shortHash.size(), 12);
    QCOMPARE(history.value(QStringLiteral("hash")).toString().size(), 64);
    QCOMPARE(history.value(QStringLiteral("short")).toString(), shortHash);
    QVERIFY(history.value(QStringLiteral("hash")).toString().startsWith(shortHash));
}

namespace {
// The history settings live in QSettings: isolated from the host's store and removed afterwards.
auto isolateUndoHistorySettings()
{
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestMcpUndoHistory"));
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

QJsonObject addTextOp(int i)
{
    return {{QStringLiteral("ops"),
             QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("add_text")},
                                    {QStringLiteral("args"),
                                     QJsonObject{{QStringLiteral("text"), QStringLiteral("T%1").arg(i)},
                                                 {QStringLiteral("at"), i * 2.0}}}}}}};
}
} // namespace

// With a step limit, the trim runs after each edit; history read over MCP straight after the
// edits (no event loop in between) must already be the trimmed one, or its indices go stale.
void McpTest::listHistoryReflectsTheHistoryLimit()
{
    const auto restore = isolateUndoHistorySettings();

    AssetLibrary library;
    AppController state(&library);
    state.preferences()->setUndoHistoryLimit(2);
    drift::mcp::McpDispatcher dispatcher(&state);
    for (int i = 0; i < 4; ++i) {
        const QJsonObject batch = dispatcher.apply(
            {{QStringLiteral("ops"),
              QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("add_text")},
                                     {QStringLiteral("args"),
                                      QJsonObject{{QStringLiteral("text"), QStringLiteral("T%1").arg(i)},
                                                  {QStringLiteral("at"), i * 2.0}}}}}}});
        QVERIFY(batch.value(QStringLiteral("ok")).toBool());
    }

    const QJsonObject history = dispatcher.applyOne(QStringLiteral("list_history"), {});
    QVERIFY(history.value(QStringLiteral("ok")).toBool());
    QCOMPARE(history.value(QStringLiteral("entries")).toArray().size(), 3); // two steps + origin
    QCOMPARE(history.value(QStringLiteral("current")).toInt(), 2);
}

// No event loop runs between these calls, so a trim queued by one is still pending at the next:
// every history op has to see the stack as the limit leaves it.
void McpTest::historyOpsSeeTheTrimmedStack()
{
    const auto restore = isolateUndoHistorySettings();
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    for (int i = 0; i < 5; ++i)
        QVERIFY(dispatcher.apply(addTextOp(i)).value(QStringLiteral("ok")).toBool());

    // restore_snapshot by a hash read before the limit: the trim renumbers the stack, and the
    // hash must still land on its own state.
    const QJsonObject before = dispatcher.applyOne(QStringLiteral("list_history"), {{QStringLiteral("limit"), 10}});
    QString hashAt3;
    for (const QJsonValue &v : before.value(QStringLiteral("entries")).toArray()) {
        if (v.toObject().value(QStringLiteral("index")).toInt() == 3)
            hashAt3 = v.toObject().value(QStringLiteral("short")).toString();
    }
    QVERIFY(!hashAt3.isEmpty());
    state.preferences()->setUndoHistoryLimit(2);
    const QJsonObject restored = dispatcher.applyOne(QStringLiteral("restore_snapshot"), {{QStringLiteral("hash"), hashAt3}});
    QVERIFY2(restored.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(restored).toJson()));
    QCOMPARE(restored.value(QStringLiteral("short")).toString(), hashAt3);
    QCOMPARE(state.undoHistory().size(), 2);
    QCOMPARE(restored.value(QStringLiteral("index")).toInt(), 0);

    // undo_to forward through redo steps takes the applied steps past the limit: the reply carries
    // the index after the trim that move causes, on the state that was asked for. Built on a fresh
    // controller with no limit first, so five redo steps are waiting when the limit arrives.
    {
        AppController fresh(&library);
        fresh.preferences()->setUndoHistoryLimit(0);
        drift::mcp::McpDispatcher freshDispatcher(&fresh);
        for (int i = 0; i < 5; ++i)
            QVERIFY(freshDispatcher.apply(addTextOp(i)).value(QStringLiteral("ok")).toBool());
        const QJsonObject newest = freshDispatcher.applyOne(QStringLiteral("list_history"), {});
        const QString newestHash = newest.value(QStringLiteral("short")).toString();
        QVERIFY(freshDispatcher.applyOne(QStringLiteral("undo_to"), {{QStringLiteral("index"), 0}})
                    .value(QStringLiteral("ok")).toBool());
        fresh.preferences()->setUndoHistoryLimit(2); // index 0: nothing to trim yet
        QCOMPARE(fresh.undoHistory().size(), 5);
        const QJsonObject forward =
            freshDispatcher.applyOne(QStringLiteral("undo_to"), {{QStringLiteral("index"), 5}});
        QVERIFY(forward.value(QStringLiteral("ok")).toBool());
        QCOMPARE(forward.value(QStringLiteral("index")).toInt(), 2);
        QCOMPARE(forward.value(QStringLiteral("short")).toString(), newestHash);
        QCOMPARE(fresh.undoIndex(), 2);
        QCOMPARE(fresh.undoHistory().size(), 2);
        state.preferences()->setUndoHistoryLimit(2); // shared store; keep the outer test's value
    }

    // Off, then undo straight away: the steps waiting to be dropped are not undone.
    state.preferences()->setUndoHistoryMode(QStringLiteral("off"));
    const QJsonObject undo = dispatcher.applyOne(QStringLiteral("undo"), {});
    QVERIFY(!undo.value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.undoHistory().size(), 0);
}

void McpTest::historyHousekeepingOps()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto testMode = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    const auto restore = isolateUndoHistorySettings();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("history.drift"));

    AssetLibrary library;
    AppController state(&library);
    state.preferences()->setUndoHistoryMode(QStringLiteral("project"));
    drift::mcp::McpDispatcher dispatcher(&state);
    for (int i = 0; i < 5; ++i)
        QVERIFY(dispatcher.apply(addTextOp(i)).value(QStringLiteral("ok")).toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());
    // Saved, so the clear below is what makes it changed again.
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    QVERIFY(!state.projectFile()->hasUnsavedChanges());

    QJsonObject stats = dispatcher.applyOne(QStringLiteral("history_stats"), {});
    QVERIFY2(stats.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(stats).toJson()));
    QCOMPARE(stats.value(QStringLiteral("steps")).toInt(), 5);
    QCOMPARE(stats.value(QStringLiteral("undoable")).toInt(), 4);
    QCOMPARE(stats.value(QStringLiteral("redoable")).toInt(), 1);
    QCOMPARE(stats.value(QStringLiteral("snapshots")).toInt(), 10); // a before and an after per step
    QVERIFY(!stats.contains(QStringLiteral("json_bytes"))); // only on request: it serialises every state
    QVERIFY(dispatcher.applyOne(QStringLiteral("history_stats"), {{QStringLiteral("size"), true}})
                .value(QStringLiteral("json_bytes")).toDouble() > 0);
    QVERIFY(stats.value(QStringLiteral("saved_with_project")).toBool());
    QCOMPARE(stats.value(QStringLiteral("history_only_media")).toInt(), 0);
    QJsonObject settings = stats.value(QStringLiteral("settings")).toObject();
    QCOMPARE(settings.value(QStringLiteral("source")).toString(), QStringLiteral("global"));
    QCOMPARE(settings.value(QStringLiteral("steps")).toInt(), 200); // the default limit

    // keep_last keeps the newest undoable steps and drops the redo one; the project stays.
    const int clipsBefore = dispatcher.inspect({}).value(QStringLiteral("clips")).toInt();
    const QJsonObject cleared = dispatcher.applyOne(QStringLiteral("clear_history"), {{QStringLiteral("keep_last"), 2}});
    QVERIFY(cleared.value(QStringLiteral("ok")).toBool());
    QCOMPARE(cleared.value(QStringLiteral("removed")).toInt(), 3);
    QCOMPARE(cleared.value(QStringLiteral("steps")).toInt(), 2);
    QCOMPARE(cleared.value(QStringLiteral("index")).toInt(), 2);
    QCOMPARE(dispatcher.inspect({}).value(QStringLiteral("clips")).toInt(), clipsBefore);
    QVERIFY(!state.redoAvailable());
    // A saved history is part of the file, so clearing it is a change to save.
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    // The kept steps still undo and redo.
    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(dispatcher.inspect({}).value(QStringLiteral("clips")).toInt(), clipsBefore - 1);
    QVERIFY(dispatcher.applyOne(QStringLiteral("redo"), {}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(dispatcher.inspect({}).value(QStringLiteral("clips")).toInt(), clipsBefore);

    // This project's own limit, saved with it.
    QJsonObject limit = dispatcher.applyOne(QStringLiteral("set_history_limit"),
                                            {{QStringLiteral("steps"), 1}, {QStringLiteral("persist"), false}});
    QVERIFY2(limit.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(limit).toJson()));
    QCOMPARE(limit.value(QStringLiteral("steps")).toInt(), 1);
    QCOMPARE(limit.value(QStringLiteral("mode")).toString(), QStringLiteral("session"));
    QCOMPARE(limit.value(QStringLiteral("source")).toString(), QStringLiteral("project"));
    QCOMPARE(limit.value(QStringLiteral("steps_kept")).toInt(), 1);
    QVERIFY(!dispatcher.applyOne(QStringLiteral("history_stats"), {})
                 .value(QStringLiteral("saved_with_project")).toBool());

    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    AppController reopened(&library);
    reopened.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY(!reopened.projectFile()->projectLoadPending());
    drift::mcp::McpDispatcher reopenedDispatcher(&reopened);
    settings = reopenedDispatcher.applyOne(QStringLiteral("history_stats"), {})
                   .value(QStringLiteral("settings")).toObject();
    QCOMPARE(settings.value(QStringLiteral("source")).toString(), QStringLiteral("project"));
    QCOMPARE(settings.value(QStringLiteral("mode")).toString(), QStringLiteral("session"));
    QCOMPARE(settings.value(QStringLiteral("steps")).toInt(), 1);
    QCOMPARE(reopened.undoHistory().size(), 0); // session mode: nothing was saved to load

    // 0 turns history off for this project without losing its persist choice: a limit again
    // brings back "session".
    limit = dispatcher.applyOne(QStringLiteral("set_history_limit"), {{QStringLiteral("steps"), 0}});
    QCOMPARE(limit.value(QStringLiteral("mode")).toString(), QStringLiteral("off"));
    QCOMPARE(limit.value(QStringLiteral("steps_kept")).toInt(), 0);
    limit = dispatcher.applyOne(QStringLiteral("set_history_limit"), {{QStringLiteral("steps"), 5}});
    QCOMPARE(limit.value(QStringLiteral("mode")).toString(), QStringLiteral("session"));
    QCOMPARE(limit.value(QStringLiteral("steps")).toInt(), 5);

    // The same setting again is not a change to the project.
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    dispatcher.applyOne(QStringLiteral("set_history_limit"), {{QStringLiteral("steps"), 5}});
    QVERIFY(!state.projectFile()->hasUnsavedChanges());

    // With the app's history off, a project limit turns it on (for the session, unless asked).
    state.preferences()->setUndoHistoryMode(QStringLiteral("off"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("history_stats"), {})
                 .value(QStringLiteral("settings")).toObject().value(QStringLiteral("mode")).toString(),
             QStringLiteral("session"));
    dispatcher.applyOne(QStringLiteral("set_history_limit"), {{QStringLiteral("reset"), true}});
    QCOMPARE(dispatcher.applyOne(QStringLiteral("history_stats"), {})
                 .value(QStringLiteral("settings")).toObject().value(QStringLiteral("mode")).toString(),
             QStringLiteral("off"));
    limit = dispatcher.applyOne(QStringLiteral("set_history_limit"), {{QStringLiteral("steps"), -1}});
    QCOMPARE(limit.value(QStringLiteral("mode")).toString(), QStringLiteral("session"));
    QCOMPARE(limit.value(QStringLiteral("steps")).toInt(), -1);
    QVERIFY(dispatcher.apply(addTextOp(9)).value(QStringLiteral("ok")).toBool());
    QVERIFY(state.undoAvailable());
    state.preferences()->setUndoHistoryMode(QStringLiteral("project"));
    limit = dispatcher.applyOne(QStringLiteral("set_history_limit"), {{QStringLiteral("reset"), true}});
    QCOMPARE(limit.value(QStringLiteral("source")).toString(), QStringLiteral("global"));
    QCOMPARE(limit.value(QStringLiteral("mode")).toString(), QStringLiteral("project"));
    QCOMPARE(limit.value(QStringLiteral("steps")).toInt(), 200);
    QVERIFY(!dispatcher.applyOne(QStringLiteral("set_history_limit"), {}).value(QStringLiteral("ok")).toBool());
}

void McpTest::applyWithoutHistoryJoinsTheNewestStep()
{
    const auto restore = isolateUndoHistorySettings();
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto clips = [&] { return dispatcher.inspect({}).value(QStringLiteral("clips")).toInt(); };
    const auto quiet = [&](int i) {
        QJsonObject args = addTextOp(i);
        args.insert(QStringLiteral("history"), false);
        return dispatcher.apply(args);
    };
    QJsonObject stringForm = addTextOp(0);
    stringForm.insert(QStringLiteral("history"), QStringLiteral("false"));
    QCOMPARE(dispatcher.apply(stringForm).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(clips(), 0);

    // No step yet: the edit becomes part of the starting state, with nothing to undo.
    QVERIFY(quiet(0).value(QStringLiteral("ok")).toBool());
    QCOMPARE(clips(), 1);
    QVERIFY(!state.undoAvailable());

    // One step, then a batch without its own: undo takes both back, redo brings both.
    QVERIFY(dispatcher.apply(addTextOp(1)).value(QStringLiteral("ok")).toBool());
    QVERIFY(quiet(2).value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.undoHistory().size(), 1);
    QCOMPARE(clips(), 3);
    state.undo();
    QCOMPARE(clips(), 1);
    state.redo();
    QCOMPARE(clips(), 3);

    // Undone steps are dropped: their states no longer follow from the project.
    QVERIFY(dispatcher.apply(addTextOp(3)).value(QStringLiteral("ok")).toBool());
    state.undo();
    QVERIFY(state.redoAvailable());
    QVERIFY(quiet(4).value(QStringLiteral("ok")).toBool());
    QVERIFY(!state.redoAvailable());
    QCOMPARE(clips(), 4);
    state.undo();
    QCOMPARE(clips(), 1);

    // A batch that fails part-way still folds what ran.
    state.redo();
    QJsonObject failing = addTextOp(5);
    QJsonArray ops = failing.value(QStringLiteral("ops")).toArray();
    ops.append(QJsonObject{{QStringLiteral("tool"), QStringLiteral("delete_clip")},
                           {QStringLiteral("args"), QJsonObject{{QStringLiteral("clip"), QStringLiteral("nope")}}}});
    failing.insert(QStringLiteral("ops"), ops);
    failing.insert(QStringLiteral("history"), false);
    QVERIFY(!dispatcher.apply(failing).value(QStringLiteral("ok")).toBool());
    QCOMPARE(clips(), 5);
    QCOMPARE(state.undoHistory().size(), 1);
    state.undo(); // the folded op goes with the step it joined
    QCOMPARE(clips(), 1);
    state.redo();
    QCOMPARE(clips(), 5);

    // Unsaved afterwards, like any edit: nothing was pushed, so this is set explicitly.
    {
        QStandardPaths::setTestModeEnabled(true);
        const auto testMode = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        state.projectFile()->saveProject(QUrl::fromLocalFile(dir.filePath(QStringLiteral("quiet.drift"))));
        state.projectFile()->waitForSave();
        QVERIFY(!state.projectFile()->hasUnsavedChanges());
        QVERIFY(quiet(6).value(QStringLiteral("ok")).toBool());
        QVERIFY(state.projectFile()->hasUnsavedChanges());
        QVERIFY(dispatcher.inspect({}).value(QStringLiteral("dirty")).toBool());

        // A batch that changes nothing leaves history and the saved state alone: redo survives
        // and a clean project stays clean.
        state.undo();
        QVERIFY(state.redoAvailable());
        state.projectFile()->saveProject(QUrl::fromLocalFile(dir.filePath(QStringLiteral("quiet.drift"))));
        state.projectFile()->waitForSave();
        QVERIFY(!state.projectFile()->hasUnsavedChanges());
        const QString anyClip = dispatcher.inspect({{QStringLiteral("clips"), true}})
                                    .value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                    .value(QStringLiteral("items")).toArray().at(0).toObject()
                                    .value(QStringLiteral("id")).toString();
        QVERIFY(!anyClip.isEmpty());
        const QString sameName = state.project()->tracks().at(0).clips.at(0).name;
        QJsonObject noop{{QStringLiteral("history"), false},
                         {QStringLiteral("ops"),
                          QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("set_clip_name")},
                                                 {QStringLiteral("args"),
                                                  QJsonObject{{QStringLiteral("clip"), anyClip},
                                                              {QStringLiteral("name"), sameName}}}}}}};
        QVERIFY(dispatcher.apply(noop).value(QStringLiteral("ok")).toBool());
        QVERIFY(state.redoAvailable());
        QVERIFY(!state.projectFile()->hasUnsavedChanges());
    }
}

void McpTest::undoToRestoresSnapshot()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    QVERIFY(dispatcher.applyOne(QStringLiteral("add_text"),
                                {{QStringLiteral("text"), QStringLiteral("A")},
                                 {QStringLiteral("at"), 0.0}})
                .value(QStringLiteral("ok"))
                .toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("add_text"),
                                {{QStringLiteral("text"), QStringLiteral("B")},
                                 {QStringLiteral("at"), 0.0}})
                .value(QStringLiteral("ok"))
                .toBool());

    const QJsonObject history = dispatcher.applyOne(QStringLiteral("list_history"), {});
    QCOMPARE(history.value(QStringLiteral("current")).toInt(), 2);
    QCOMPARE(dispatcher.inspect({}).value(QStringLiteral("clips")).toInt(), 2);

    const QJsonObject jumped = dispatcher.applyOne(QStringLiteral("undo_to"),
                                                   {{QStringLiteral("index"), 1}});
    QVERIFY(jumped.value(QStringLiteral("ok")).toBool());
    QCOMPARE(jumped.value(QStringLiteral("index")).toInt(), 1);
    QCOMPARE(dispatcher.inspect({}).value(QStringLiteral("clips")).toInt(), 1);
}

void McpTest::setRippleIsNotUndoable()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject result = dispatcher.applyOne(QStringLiteral("set_ripple"),
                                                   {{QStringLiteral("enabled"), true}});
    QVERIFY(result.value(QStringLiteral("ok")).toBool());
    QCOMPARE(result.value(QStringLiteral("ripple")).toBool(), true);
    QCOMPARE(state.rippleEnabled(), true);
    QVERIFY(!state.undoAvailable());
}

namespace {
class GapController : public AppController
{
public:
    using AppController::AppController;
    using AppController::notifyTracksChanged;
};

drift::Clip gapTestClip(const char *id, double start, double dur, drift::ClipType type)
{
    drift::Clip clip;
    clip.id = QString::fromLatin1(id);
    clip.type = type;
    clip.timelineStart = drift::secondsToUs(start);
    clip.timelineDuration = drift::secondsToUs(dur);
    clip.srcOut = clip.timelineDuration;
    return clip;
}
} // namespace

void McpTest::closeGapAllTracksMovesEmptyTracks()
{
    AssetLibrary library;
    GapController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    constexpr auto V = drift::ClipType::Video;
    constexpr auto A = drift::ClipType::Audio;
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.clips = {gapTestClip("a", 0, 2, V), gapTestClip("b", 4, 2, V)};
    drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    a1.clips = {gapTestClip("m1", 0, 2, A), gapTestClip("m2", 4, 5, A)};
    drift::Track a2{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    a2.clips = {gapTestClip("span", 1, 4, A)};
    state.project()->tracks() = {v1, a1, a2};
    state.notifyTracksChanged();
    const auto startOf = [&](const char *id) {
        for (const drift::Track &track : state.project()->tracks())
            for (const drift::Clip &clip : track.clips)
                if (clip.id == QLatin1String(id))
                    return drift::usToSeconds(clip.timelineStart);
        return -1.0;
    };

    const QJsonObject r = dispatcher.applyOne(QStringLiteral("close_gap"),
                                              {{QStringLiteral("track"), 0}, {QStringLiteral("at"), 2.0},
                                               {QStringLiteral("all_tracks"), true}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
    QCOMPARE(startOf("b"), 2.0);
    QCOMPARE(startOf("m2"), 2.0);
    QCOMPARE(startOf("span"), 1.0);
    QCOMPARE(r.value(QStringLiteral("moved_tracks")).toArray(), (QJsonArray{0, 1}));
    const QJsonArray skipped = r.value(QStringLiteral("skipped_tracks")).toArray();
    QCOMPARE(skipped.size(), 1);
    QCOMPARE(skipped.at(0).toObject().value(QStringLiteral("track")).toInt(), 2);
    QCOMPARE(skipped.at(0).toObject().value(QStringLiteral("reason")).toString(), QStringLiteral("clip_in_gap"));
    QCOMPARE(skipped.at(0).toObject().value(QStringLiteral("blocker")).toString(), QStringLiteral("span"));
    QCOMPARE(r.value(QStringLiteral("moved")).toArray().size(), 2);
    QCOMPARE(r.value(QStringLiteral("closed")).toObject().value(QStringLiteral("width")).toDouble(), 2.0);
    state.undo();
    QCOMPARE(startOf("b"), 4.0);
    QCOMPARE(startOf("m2"), 4.0);

    // Without all_tracks the unlinked track stays, as before.
    QVERIFY(dispatcher.applyOne(QStringLiteral("close_gap"), {{QStringLiteral("track"), 0}, {QStringLiteral("at"), 2.0}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(startOf("b"), 2.0);
    QCOMPARE(startOf("m2"), 4.0);
    state.undo();

    // A locked origin is refused; an unknown track is not found.
    state.project()->tracks()[0].locked = true;
    QCOMPARE(dispatcher.applyOne(QStringLiteral("close_gap"), {{QStringLiteral("track"), 0}, {QStringLiteral("at"), 2.0},
                                                                {QStringLiteral("all_tracks"), true}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(startOf("m2"), 4.0);
    QCOMPARE(dispatcher.applyOne(QStringLiteral("close_gap"), {{QStringLiteral("track"), 42}, {QStringLiteral("at"), 2.0},
                                                                {QStringLiteral("all_tracks"), true}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
}

void McpTest::closeGapsAllTracksClosesEachHole()
{
    AssetLibrary library;
    GapController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    constexpr auto V = drift::ClipType::Video;
    constexpr auto A = drift::ClipType::Audio;
    // V1 holes: [2,4) and [6,8). A1 is empty over the first and has a clip in the second.
    drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    v1.clips = {gapTestClip("a", 0, 2, V), gapTestClip("b", 4, 2, V), gapTestClip("c", 8, 2, V)};
    drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    a1.clips = {gapTestClip("m1", 0, 2, A), gapTestClip("mid", 7, 0.5, A), gapTestClip("m3", 9, 1, A)};
    state.project()->tracks() = {v1, a1};
    state.notifyTracksChanged();
    const auto startOf = [&](const char *id) {
        for (const drift::Track &track : state.project()->tracks())
            for (const drift::Clip &clip : track.clips)
                if (clip.id == QLatin1String(id))
                    return drift::usToSeconds(clip.timelineStart);
        return -1.0;
    };

    const QJsonObject r = dispatcher.applyOne(QStringLiteral("close_gaps"),
                                              {{QStringLiteral("track"), 0}, {QStringLiteral("all_tracks"), true}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
    QCOMPARE(r.value(QStringLiteral("closed")).toArray().size(), 2);
    QCOMPARE(startOf("b"), 2.0);
    QCOMPARE(startOf("c"), 4.0);
    QCOMPARE(startOf("mid"), 5.0); // the first hole's width only
    QCOMPARE(startOf("m3"), 7.0);
    QCOMPARE(r.value(QStringLiteral("moved_tracks")).toArray(), (QJsonArray{0, 1}));
    const QJsonArray skipped = r.value(QStringLiteral("skipped_tracks")).toArray();
    QCOMPARE(skipped.size(), 1);
    const QJsonObject skip = skipped.at(0).toObject();
    QCOMPARE(skip.value(QStringLiteral("track")).toInt(), 1);
    QCOMPARE(skip.value(QStringLiteral("at")).toDouble(), 6.0);
    QCOMPARE(skip.value(QStringLiteral("reason")).toString(), QStringLiteral("clip_in_gap"));
    QCOMPARE(skip.value(QStringLiteral("blocker")).toString(), QStringLiteral("mid"));
    state.undo(); // one step
    QCOMPARE(startOf("b"), 4.0);
    QCOMPARE(startOf("c"), 8.0);
    QCOMPARE(startOf("mid"), 7.0);
}

void McpTest::closeGapAllTracksSnapsAndRefusesCleanly()
{
    AssetLibrary library;
    GapController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    constexpr auto V = drift::ClipType::Video;
    constexpr auto A = drift::ClipType::Audio;
    const auto startUs = [&](const char *id) {
        for (const drift::Track &track : state.project()->tracks())
            for (const drift::Clip &clip : track.clips)
                if (clip.id == QLatin1String(id))
                    return clip.timelineStart;
        return drift::TimeUs(-1);
    };
    const auto call = [&](const char *tool, QJsonObject args) {
        args.insert(QStringLiteral("all_tracks"), true);
        return dispatcher.applyOne(QLatin1String(tool), args);
    };

    // `at` copied from a reply is rounded to milliseconds: 2.033 for a clip ending at 2033333 us.
    {
        drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        v1.clips = {gapTestClip("a", 0, 1, V), gapTestClip("b", 4, 2, V)};
        v1.clips[0].timelineDuration = 2'033'333;
        v1.clips[0].srcOut = 2'033'333;
        drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        a1.clips = {gapTestClip("m", 4, 3, A)};
        state.project()->tracks() = {v1, a1};
        state.notifyTracksChanged();
        QJsonObject r = call("close_gap", {{QStringLiteral("track"), 0}, {QStringLiteral("at"), 2.033}});
        QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
        QCOMPARE(startUs("b"), drift::TimeUs(2'033'333));
        QCOMPARE(startUs("m"), drift::TimeUs(2'033'333));
        QCOMPARE(r.value(QStringLiteral("moved_tracks")).toArray(), (QJsonArray{0, 1}));
        // 8.04 s is 8039999 us truncated; a clip ending at exactly 8040000 still has a gap after it.
        state.project()->tracks()[0].clips[0].timelineDuration = 8'040'000;
        state.project()->tracks()[0].clips[1].timelineStart = 10'000'000;
        state.project()->tracks()[1].clips[0].timelineStart = 10'000'000;
        state.notifyTracksChanged();
        r = call("close_gap", {{QStringLiteral("track"), 0}, {QStringLiteral("at"), 8.04}});
        QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
        QCOMPARE(startUs("b"), drift::TimeUs(8'040'000));
    }

    // close_gaps with from/to: only the hole inside the range closes, on every empty track.
    {
        drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        v1.clips = {gapTestClip("a", 0, 2, V), gapTestClip("b", 4, 2, V), gapTestClip("c", 8, 2, V)};
        drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        a1.clips = {gapTestClip("x", 0, 1, A), gapTestClip("y", 9, 3, A)};
        state.project()->tracks() = {v1, a1};
        state.notifyTracksChanged();
        const QJsonObject r = call("close_gaps", {{QStringLiteral("track"), 0}, {QStringLiteral("from"), 5.0},
                                                  {QStringLiteral("to"), 9.0}});
        QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
        QCOMPARE(r.value(QStringLiteral("closed")).toArray().size(), 1);
        QCOMPARE(startUs("b"), drift::secondsToUs(4.0));
        QCOMPARE(startUs("c"), drift::secondsToUs(6.0));
        QCOMPARE(startUs("y"), drift::secondsToUs(7.0));
        QCOMPARE(r.value(QStringLiteral("moved_tracks")).toArray(), (QJsonArray{0, 1}));
        QVERIFY(r.value(QStringLiteral("skipped_tracks")).toArray().isEmpty());
    }

    // Skipped tracks within one gap come back in track order.
    {
        drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        v1.clips = {gapTestClip("a", 0, 2, V), gapTestClip("b", 4, 2, V)};
        drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        a1.clips = {gapTestClip("s1", 1, 4, A), gapTestClip("t1", 7, 1, A)};
        drift::Track a2{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        a2.clips = {gapTestClip("s2", 1, 4, A), gapTestClip("t2", 7, 1, A)};
        drift::Track a3{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        a3.clips = {gapTestClip("s3", 1, 4, A), gapTestClip("t3", 7, 1, A)};
        state.project()->tracks() = {v1, a1, a2, a3};
        state.notifyTracksChanged();
        const QJsonObject r = call("close_gaps", {{QStringLiteral("track"), 0}});
        QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson()));
        QJsonArray tracks;
        for (const QJsonValue &v : r.value(QStringLiteral("skipped_tracks")).toArray())
            tracks.append(v.toObject().value(QStringLiteral("track")));
        QCOMPARE(tracks, (QJsonArray{1, 2, 3}));
    }

    // Refusals say why with ids, and change nothing (no undo step).
    {
        drift::Track v1{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        v1.clips = {gapTestClip("a", 0, 2, V), gapTestClip("b", 4, 2, V)};
        drift::Track fx{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        fx.clips = {gapTestClip("g1", 0, 1, drift::ClipType::Adjustment), gapTestClip("g2", 3, 1, drift::ClipType::Adjustment)};
        drift::Track a1{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        a1.clips = {gapTestClip("over", 1, 4, A)};
        v1.clips[0].linkId = QStringLiteral("pair");
        a1.clips[0].linkId = QStringLiteral("pair");
        state.project()->tracks() = {v1, fx, a1};
        state.notifyTracksChanged();
        const int steps = int(state.undoHistory().size());

        QJsonObject r = call("close_gap", {{QStringLiteral("track"), 0}, {QStringLiteral("at"), 2.0}});
        QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QVERIFY2(r.value(QStringLiteral("detail")).toString().contains(QStringLiteral("over")),
                 qPrintable(QJsonDocument(r).toJson()));
        // The adjustment track is refused as the origin by both ops.
        r = call("close_gap", {{QStringLiteral("track"), 1}, {QStringLiteral("at"), 1.0}});
        QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        r = call("close_gaps", {{QStringLiteral("track"), 1}});
        QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        // A locked origin.
        state.project()->tracks()[0].locked = true;
        r = call("close_gap", {{QStringLiteral("track"), 0}, {QStringLiteral("at"), 2.0}});
        QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QVERIFY(r.value(QStringLiteral("detail")).toString().contains(QStringLiteral("Track 0 is locked")));
        state.project()->tracks()[0].locked = false;

        QCOMPARE(startUs("b"), drift::secondsToUs(4.0));
        QCOMPARE(startUs("g2"), drift::secondsToUs(3.0));
        QCOMPARE(int(state.undoHistory().size()), steps);
    }
}

void McpTest::closeGapClosesOneHole()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    QVERIFY(dispatcher.applyOne(QStringLiteral("set_overlap"), {{QStringLiteral("enabled"), true}})
                .value(QStringLiteral("ok"))
                .toBool());

    const QJsonObject a = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 0.0}});
    QVERIFY(a.value(QStringLiteral("ok")).toBool());
    const QJsonObject b = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("B")}, {QStringLiteral("at"), 10.0}});
    QVERIFY(b.value(QStringLiteral("ok")).toBool());
    QCOMPARE(b.value(QStringLiteral("start")).toDouble(), 10.0);

    const int track = b.value(QStringLiteral("track")).toInt();
    const double gapAt = a.value(QStringLiteral("start")).toDouble()
                         + a.value(QStringLiteral("dur")).toDouble();
    const QJsonObject closed = dispatcher.applyOne(
        QStringLiteral("close_gap"),
        {{QStringLiteral("track"), track}, {QStringLiteral("at"), gapAt}});
    QVERIFY(closed.value(QStringLiteral("ok")).toBool());

    const QJsonObject inspect = dispatcher.inspect({{QStringLiteral("clips"), true}});
    const QJsonArray items = inspect.value(QStringLiteral("tracks")).toArray().at(track).toObject()
                                 .value(QStringLiteral("items")).toArray();
    QVERIFY(items.size() >= 2);
    const QString bid = b.value(QStringLiteral("id")).toString();
    bool found = false;
    for (const QJsonValue &v : items) {
        const QJsonObject clip = v.toObject();
        if (clip.value(QStringLiteral("id")).toString() != bid)
            continue;
        found = true;
        QCOMPARE(clip.value(QStringLiteral("start")).toDouble(), gapAt);
    }
    QVERIFY(found);
}

void McpTest::saveProjectWithoutPathUsesCurrent()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject neverSaved = dispatcher.applyOne(QStringLiteral("save_project"), {});
    QCOMPARE(neverSaved.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(neverSaved.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("named.drift"));
    QVERIFY(dispatcher.applyOne(QStringLiteral("save_project"), {{QStringLiteral("path"), path}})
                .value(QStringLiteral("ok"))
                .toBool());

    const QJsonObject again = dispatcher.applyOne(QStringLiteral("save_project"), {});
    QVERIFY2(again.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(again).toJson(QJsonDocument::Compact)));
    QCOMPARE(again.value(QStringLiteral("path")).toString(), path);

    // saveAs has to name the copy: falling back to the current path would rewrite the project it
    // was asked to leave alone.
    const QJsonObject noPath = dispatcher.applyOne(QStringLiteral("save_project"),
                                                  {{QStringLiteral("saveAs"), true}});
    QCOMPARE(noPath.value(QStringLiteral("ok")).toBool(), false);
    const QJsonObject samePath =
        dispatcher.applyOne(QStringLiteral("save_project"),
                            {{QStringLiteral("path"), path}, {QStringLiteral("saveAs"), true}});
    QCOMPARE(samePath.value(QStringLiteral("ok")).toBool(), false);

    const QByteArray originalBytes = readFile(path);
    QVERIFY(!originalBytes.isEmpty());
    const QString copyPath = dir.filePath(QStringLiteral("named-v2.drift"));
    QVERIFY(dispatcher
                .applyOne(QStringLiteral("save_project"),
                          {{QStringLiteral("path"), copyPath}, {QStringLiteral("saveAs"), true}})
                .value(QStringLiteral("ok"))
                .toBool());
    QCOMPARE(state.projectFile()->currentProjectPath(), copyPath);
    QCOMPARE(readFile(path), originalBytes);
}

void McpTest::detectSilenceFindsInjectedGap()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("half-tone.wav"));
    QVERIFY(writeHalfSilentTone(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 0.0);
    QVERIFY(!clip.isEmpty());

    const QJsonObject result = dispatcher.applyOne(
        QStringLiteral("detect_silence"),
        {{QStringLiteral("clip"), clip},
         {QStringLiteral("threshold"), 0.02},
         {QStringLiteral("min_duration"), 0.35}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(result).toJson(QJsonDocument::Compact)));
    QCOMPARE(result.value(QStringLiteral("source")).toString(), QStringLiteral("clip"));
    const QJsonArray ranges = result.value(QStringLiteral("ranges")).toArray();
    QVERIFY2(!ranges.isEmpty(), qPrintable(QJsonDocument(result).toJson(QJsonDocument::Compact)));
    const QJsonObject gap = ranges.last().toObject();
    QVERIFY(gap.value(QStringLiteral("start")).toDouble() > 1.5);
    QVERIFY(gap.value(QStringLiteral("end")).toDouble() > 3.0);
}

void McpTest::setEffectStringParamSetsFileParam()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject listed = dispatcher.applyOne(QStringLiteral("list_effects"),
                                                   {{QStringLiteral("id"), QStringLiteral("face_swap")}});
    if (!listed.value(QStringLiteral("ok")).toBool())
        QSKIP("face_swap effect is not in the test catalog");

    const QJsonObject added = dispatcher.applyOne(
        QStringLiteral("add_text"),
        {{QStringLiteral("text"), QStringLiteral("Face")}, {QStringLiteral("at"), 0.0}});
    QVERIFY(added.value(QStringLiteral("ok")).toBool());
    const QString clip = added.value(QStringLiteral("id")).toString();

    const QJsonObject fx = dispatcher.applyOne(
        QStringLiteral("add_effect"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("effect"), QStringLiteral("face_swap")}});
    QVERIFY2(fx.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(fx).toJson(QJsonDocument::Compact)));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString image = dir.filePath(QStringLiteral("face.png"));
    {
        QFile f(image);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray::fromHex("89504e470d0a1a0a"));
    }

    const QJsonObject set = dispatcher.applyOne(
        QStringLiteral("set_effect_string_param"),
        {{QStringLiteral("clip"), clip},
         {QStringLiteral("index"), 0},
         {QStringLiteral("key"), QStringLiteral("sourceImage")},
         {QStringLiteral("value"), image}});
    QVERIFY2(set.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(set).toJson(QJsonDocument::Compact)));
}

void McpTest::addShapeReturnsMintedId()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject shapes = dispatcher.applyOne(QStringLiteral("list_shapes"), {});
    QVERIFY(shapes.value(QStringLiteral("ok")).toBool());
    const QJsonArray list = shapes.value(QStringLiteral("shapes")).toArray();
    if (list.isEmpty())
        QSKIP("no builtin shapes");
    const QString shapeId = list.at(0).toObject().value(QStringLiteral("id")).toString();
    QVERIFY(!shapeId.isEmpty());

    const QJsonObject added = dispatcher.applyOne(
        QStringLiteral("add_shape"),
        {{QStringLiteral("shape"), shapeId}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(added).toJson(QJsonDocument::Compact)));
    QVERIFY(!added.value(QStringLiteral("id")).toString().isEmpty());
    QCOMPARE(added.value(QStringLiteral("n")).toInt(), 1);
}

// set_shape_style takes a layer patch, the whole stack or the legacy flat keys; the layer tools
// and set_keyframe reach a shape's stack the way they reach a caption's.
void McpTest::shapeStyleLayersAndKeyframes()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject added = dispatcher.applyOne(QStringLiteral("add_shape"),
                                                  {{QStringLiteral("shape"), QStringLiteral("star")}, {QStringLiteral("at"), 0.0}});
    QVERIFY(added.value(QStringLiteral("ok")).toBool());
    const QString id = added.value(QStringLiteral("id")).toString();
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const auto layers = [&] {
        return drift::appdetail::shapeStyleViewToVariant(state.clipAt(track, clip).shapeStyle).value(QStringLiteral("layers")).toList();
    };
    const auto layerNamed = [&](const QString &layerId) {
        for (const QVariant &v : layers())
            if (v.toMap().value(QStringLiteral("id")).toString() == layerId)
                return v.toMap();
        return QVariantMap();
    };

    // Legacy flat keys with the corrected enum spellings.
    QJsonObject r = dispatcher.applyOne(QStringLiteral("set_shape_style"),
                                        {{QStringLiteral("clip"), id},
                                         {QStringLiteral("style"), QJsonObject{{QStringLiteral("fillKind"), QStringLiteral("radial")},
                                                                               {QStringLiteral("fill"), QStringLiteral("#ff0000")},
                                                                               {QStringLiteral("strokeStyle"), QStringLiteral("dashdot")},
                                                                               {QStringLiteral("points"), 8}}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QCOMPARE(layerNamed(QStringLiteral("fill")).value(QStringLiteral("paint")).toMap().value(QStringLiteral("kind")).toString(),
             QStringLiteral("gradient"));
    QCOMPARE(layerNamed(QStringLiteral("stroke")).value(QStringLiteral("dash")).toString(), QStringLiteral("dashdot"));
    QCOMPARE(state.clipAt(track, clip).shapeStyle.points, 8);

    // A layer patch.
    r = dispatcher.applyOne(QStringLiteral("set_shape_style"),
                            {{QStringLiteral("clip"), id},
                             {QStringLiteral("style"), QJsonObject{{QStringLiteral("layer"), QJsonObject{{QStringLiteral("id"), QStringLiteral("stroke")},
                                                                                                        {QStringLiteral("width"), 7.0},
                                                                                                        {QStringLiteral("strokeAlign"), QStringLiteral("outside")}}}}}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(layerNamed(QStringLiteral("stroke")).value(QStringLiteral("width")).toDouble(), 7.0);
    QCOMPARE(layerNamed(QStringLiteral("stroke")).value(QStringLiteral("strokeAlign")).toString(), QStringLiteral("outside"));

    // The layer tools.
    r = dispatcher.applyOne(QStringLiteral("add_shape_layer"), {{QStringLiteral("clip"), id}, {QStringLiteral("kind"), QStringLiteral("glow")}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const QString glowId = r.value(QStringLiteral("layerId")).toString();
    QVERIFY(!glowId.isEmpty());
    QVERIFY(glowId != id);
    QCOMPARE(layers().size(), 3);
    r = dispatcher.applyOne(QStringLiteral("set_text_layer"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("id"), glowId},
                             {QStringLiteral("layer"), QJsonObject{{QStringLiteral("blur"), 30.0}}}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(layerNamed(glowId).value(QStringLiteral("blur")).toDouble(), 30.0);
    r = dispatcher.applyOne(QStringLiteral("remove_shape_layer"), {{QStringLiteral("clip"), id}, {QStringLiteral("id"), glowId}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(layers().size(), 2);

    // Keyframes on a knob and a layer field.
    r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("shape.cornerRadius")},
                             {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 0.0}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("shape.cornerRadius")},
                             {QStringLiteral("at"), 2.0}, {QStringLiteral("value"), 40.0}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("shape.layer.fill.gradient.angle")},
                             {QStringLiteral("at"), 1.0}, {QStringLiteral("value"), 180.0}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    const QJsonObject listed = dispatcher.applyOne(QStringLiteral("list_keyframes"),
                                                   {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("shape.cornerRadius")}});
    QCOMPARE(listed.value(QStringLiteral("keys")).toArray().size(), 2);
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("shape.cornerRadius"), 1.0, 0.0), 20.0);
    QVERIFY(state.clipAnimatedProperties(track, clip).contains(QStringLiteral("shape.layer.fill.gradient.angle")));
    // Colour fan-out onto the stroke layer.
    state.setClipColorKeyframe(track, clip, QStringLiteral("shape.layer.stroke.color"), 1.0, QColor(0, 128, 255));
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("shape.layer.stroke.color.b"), 1.0, 0.0), 1.0);
}

namespace {

QString lottieFixture()
{
    QFile file(QStringLiteral(DRIFT_TEST_DATA_DIR "/vector/slide.json"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.readAll());
}

int totalClips(AppController &s)
{
    int n = 0;
    for (const TrackView &t : s.tracks())
        n += t.clips.size();
    return n;
}

} // namespace

void McpTest::motionToolboxIsCatalogued()
{
    QVERIFY(drift::mcp::toolboxNames().contains(QStringLiteral("motion")));
    for (const char *op : {"add_lottie", "add_svg", "inspect_lottie", "set_lottie_source", "set_lottie_options",
                           "set_lottie_slot", "list_lottie_slots", "get_lottie_source"}) {
        QVERIFY2(drift::mcp::isKnownOp(QLatin1String(op)), op);
        QCOMPARE(drift::mcp::toolboxForOp(QLatin1String(op)), QStringLiteral("motion"));
    }
    QVERIFY(drift::mcp::isReadOnlyOp(QStringLiteral("inspect_lottie")));
    QVERIFY(drift::mcp::isReadOnlyOp(QStringLiteral("list_lottie_slots")));
    QVERIFY(drift::mcp::isReadOnlyOp(QStringLiteral("get_lottie_source")));
    QVERIFY(!drift::mcp::isReadOnlyOp(QStringLiteral("add_lottie")));
    const QJsonObject box = drift::mcp::toolboxPayload(QStringLiteral("motion"));
    QVERIFY(box.value(QStringLiteral("ok")).toBool());
}

void McpTest::addLottieReportsDocument()
{
    AssetLibrary library;
    AppController state(&library);
    if (!state.vectorSupportAvailable())
        QSKIP("built without Skia");
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject added = dispatcher.applyOne(
        QStringLiteral("add_lottie"),
        {{QStringLiteral("json"), lottieFixture()}, {QStringLiteral("at"), 1.0},
         {QStringLiteral("loop"), QStringLiteral("loop")},
         {QStringLiteral("slots"), QJsonObject{{QStringLiteral("accent"), QStringLiteral("#0000ff")}}}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(added).toJson(QJsonDocument::Compact)));
    const QString id = added.value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());
    QCOMPARE(added.value(QStringLiteral("durationSec")).toDouble(), 2.0);
    QCOMPARE(added.value(QStringLiteral("width")).toInt(), 200);
    QCOMPARE(added.value(QStringLiteral("height")).toInt(), 100);
    QCOMPARE(added.value(QStringLiteral("fps")).toDouble(), 30.0);
    QCOMPARE(added.value(QStringLiteral("slots")).toArray().size(), 1);
    QCOMPARE(added.value(QStringLiteral("slots")).toArray().at(0).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("accent"));
    QVERIFY(added.value(QStringLiteral("unsupported")).toArray().isEmpty());
    QVERIFY(!added.contains(QStringLiteral("slotErrors")));
    QVERIFY(!added.contains(QStringLiteral("ignored")));

    // The clip is on a graphic track, runs the animation's own length, and carries the override.
    const QPair<int, int> loc = state.mcp()->locateClip(id);
    QVERIFY(loc.first >= 0);
    const ClipView clip = state.clipAt(loc.first, loc.second);
    QCOMPARE(clip.kind, QStringLiteral("vector"));
    QCOMPARE(clip.duration, 2.0);
    const QVariantMap vector = drift::appdetail::vectorSourceViewToVariant(clip.vector);
    QCOMPARE(vector.value(QStringLiteral("loop")).toString(), QStringLiteral("loop"));
    QVERIFY(vector.value(QStringLiteral("inline")).toBool());
    QCOMPARE(vector.value(QStringLiteral("slots")).toMap().value(QStringLiteral("accent")).toString(), QStringLiteral("#ff0000ff"));

    const QJsonObject listed = dispatcher.applyOne(QStringLiteral("list_lottie_slots"), {{QStringLiteral("clip"), id}});
    QVERIFY(listed.value(QStringLiteral("ok")).toBool());
    QCOMPARE(listed.value(QStringLiteral("n")).toInt(), 1);
    QCOMPARE(listed.value(QStringLiteral("slots")).toArray().at(0).toObject().value(QStringLiteral("value")).toString(), QStringLiteral("#ff0000ff"));

    const QJsonObject source = dispatcher.applyOne(QStringLiteral("get_lottie_source"), {{QStringLiteral("clip"), id}});
    QVERIFY(source.value(QStringLiteral("ok")).toBool());
    QVERIFY(source.value(QStringLiteral("source")).toString().contains(QStringLiteral("\"nm\": \"Slide\"")));
    QCOMPARE(source.value(QStringLiteral("hash")).toString().size(), 64);

    // Options patch, then an inspect through the clip reference.
    const QJsonObject opts = dispatcher.applyOne(QStringLiteral("set_lottie_options"),
                                                 {{QStringLiteral("clip"), id}, {QStringLiteral("fit"), QStringLiteral("cover")}, {QStringLiteral("offset"), 0.5}});
    QVERIFY2(opts.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(opts).toJson(QJsonDocument::Compact)));
    const QVariantMap after = drift::appdetail::vectorSourceViewToVariant(state.clipAt(loc.first, loc.second).vector);
    QCOMPARE(after.value(QStringLiteral("fit")).toString(), QStringLiteral("cover"));
    QCOMPARE(after.value(QStringLiteral("offset")).toDouble(), 0.5);
    const QJsonObject inspected = dispatcher.applyOne(QStringLiteral("inspect_lottie"), {{QStringLiteral("clip"), id}});
    QVERIFY(inspected.value(QStringLiteral("ok")).toBool());
    QCOMPARE(inspected.value(QStringLiteral("layers")).toArray().size(), 1);

    // Garbage is refused up front, not placed.
    const int before = totalClips(state);
    const QJsonObject bad = dispatcher.applyOne(QStringLiteral("add_lottie"), {{QStringLiteral("json"), QStringLiteral("{\"nope\":1}")}});
    QVERIFY(!bad.value(QStringLiteral("ok")).toBool());
    QCOMPARE(totalClips(state), before);
}

void McpTest::setLottieSlotValidatesTypes()
{
    AssetLibrary library;
    AppController state(&library);
    if (!state.vectorSupportAvailable())
        QSKIP("built without Skia");
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject added = dispatcher.applyOne(QStringLiteral("add_lottie"),
                                                  {{QStringLiteral("json"), lottieFixture()}, {QStringLiteral("at"), 0.0}});
    QVERIFY(added.value(QStringLiteral("ok")).toBool());
    const QString id = added.value(QStringLiteral("id")).toString();

    QJsonObject r = dispatcher.applyOne(QStringLiteral("set_lottie_slot"),
                                        {{QStringLiteral("clip"), id}, {QStringLiteral("name"), QStringLiteral("accent")}, {QStringLiteral("value"), 3.5}});
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QVERIFY(r.value(QStringLiteral("detail")).toString().contains(QStringLiteral("color")));

    r = dispatcher.applyOne(QStringLiteral("set_lottie_slot"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("name"), QStringLiteral("nosuch")}, {QStringLiteral("value"), QStringLiteral("#ff0000")}});
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QVERIFY(r.value(QStringLiteral("detail")).toString().contains(QStringLiteral("accent")));

    r = dispatcher.applyOne(QStringLiteral("set_lottie_slot"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("name"), QStringLiteral("accent")},
                             {QStringLiteral("value"), QJsonArray{0.0, 1.0, 0.0}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const QPair<int, int> loc = state.mcp()->locateClip(id);
    QCOMPARE(drift::appdetail::vectorSourceViewToVariant(state.clipAt(loc.first, loc.second).vector)
                 .value(QStringLiteral("slots")).toMap().value(QStringLiteral("accent")).toString(),
             QStringLiteral("#ff00ff00"));

    r = dispatcher.applyOne(QStringLiteral("set_lottie_slot"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("name"), QStringLiteral("accent")}, {QStringLiteral("value"), QJsonValue::Null}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QVERIFY(r.value(QStringLiteral("cleared")).toBool());
    QVERIFY(drift::appdetail::vectorSourceViewToVariant(state.clipAt(loc.first, loc.second).vector)
                .value(QStringLiteral("slots")).toMap().isEmpty());
}

void McpTest::inspectLottieAddsNothing()
{
    AssetLibrary library;
    AppController state(&library);
    if (!state.vectorSupportAvailable())
        QSKIP("built without Skia");
    drift::mcp::McpDispatcher dispatcher(&state);
    const int before = totalClips(state);
    const bool undoBefore = state.undoAvailable();

    const QJsonObject report = dispatcher.applyOne(QStringLiteral("inspect_lottie"), {{QStringLiteral("json"), lottieFixture()}});
    QVERIFY2(report.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(report).toJson(QJsonDocument::Compact)));
    QCOMPARE(report.value(QStringLiteral("durationSec")).toDouble(), 2.0);
    QCOMPARE(report.value(QStringLiteral("markers")).toArray().size(), 2);
    QCOMPARE(totalClips(state), before);
    QCOMPARE(state.undoAvailable(), undoBefore);

    const QJsonObject svg = dispatcher.applyOne(
        QStringLiteral("inspect_lottie"),
        {{QStringLiteral("svg"), QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 10 5\"><rect width=\"5\" height=\"5\"><animate attributeName=\"x\" to=\"5\" dur=\"1s\"/></rect></svg>")}});
    QVERIFY(svg.value(QStringLiteral("ok")).toBool());
    QCOMPARE(svg.value(QStringLiteral("kind")).toString(), QStringLiteral("svg"));
    QCOMPARE(svg.value(QStringLiteral("unsupported")).toArray().size(), 1);

    const QJsonObject bad = dispatcher.applyOne(QStringLiteral("inspect_lottie"), {{QStringLiteral("json"), QStringLiteral("nonsense")}});
    QVERIFY(!bad.value(QStringLiteral("ok")).toBool());
}

void McpTest::addSvgShowsInCapture()
{
    AssetLibrary library;
    AppController state(&library);
    if (!state.vectorSupportAvailable())
        QSKIP("built without Skia");
    state.projectFile()->setProjectResolution(160, 90);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject added = dispatcher.applyOne(
        QStringLiteral("add_svg"),
        {{QStringLiteral("svg"), QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"160\" height=\"90\"><rect width=\"160\" height=\"90\" fill=\"#00ff00\"/></svg>")},
         {QStringLiteral("at"), 0.0}, {QStringLiteral("fit"), QStringLiteral("stretch")}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(added).toJson(QJsonDocument::Compact)));
    QCOMPARE(added.value(QStringLiteral("kind")).toString(), QStringLiteral("svg"));
    QCOMPARE(added.value(QStringLiteral("width")).toInt(), 160);

    const QJsonObject capture = state.mcp()->captureFrame(0.5, false);
    if (capture.value(QStringLiteral("isError")).toBool())
        QSKIP("Compositor could not produce a frame in this environment");
    QByteArray jpeg;
    for (const QJsonValue &part : capture.value(QStringLiteral("content")).toArray()) {
        if (part.toObject().value(QStringLiteral("type")).toString() == QLatin1String("image"))
            jpeg = QByteArray::fromBase64(part.toObject().value(QStringLiteral("data")).toString().toLatin1());
    }
    QImage frame;
    QVERIFY(frame.loadFromData(jpeg, "JPEG"));
    const QRgb centre = frame.pixel(frame.width() / 2, frame.height() / 2);
    QVERIFY2(qGreen(centre) > 180 && qRed(centre) < 80 && qBlue(centre) < 80,
             qPrintable(QString::number(centre, 16)));
}

// add_svg takes slots, inspect_lottie lists the elements they address, set_lottie_slot validates
// the key against them, and the scalar/colour overrides keyframe through set_keyframe.
void McpTest::svgOverridesThroughMcp()
{
    AssetLibrary library;
    AppController state(&library);
    if (!state.vectorSupportAvailable())
        QSKIP("built without Skia");
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString svg = QStringLiteral(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"200\" height=\"100\">"
        "<rect id=\"box\" width=\"100\" height=\"100\" fill=\"#00ff00\"/>"
        "<circle cx=\"150\" cy=\"50\" r=\"40\" fill=\"#0000ff\"/></svg>");
    const QJsonObject added = dispatcher.applyOne(
        QStringLiteral("add_svg"),
        {{QStringLiteral("svg"), svg}, {QStringLiteral("at"), 0.0},
         {QStringLiteral("slots"), QJsonObject{{QStringLiteral("svg.box.fill"), QStringLiteral("#ff0000")},
                                               {QStringLiteral("svg.nope.fill"), QStringLiteral("#ff0000")}}}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(added).toJson(QJsonDocument::Compact)));
    const QString id = added.value(QStringLiteral("id")).toString();
    const QJsonArray elements = added.value(QStringLiteral("elements")).toArray();
    QCOMPARE(elements.size(), 1);
    QCOMPARE(elements.at(0).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("box"));
    QCOMPARE(elements.at(0).toObject().value(QStringLiteral("fill")).toString(), QStringLiteral("#00ff00"));
    QCOMPARE(added.value(QStringLiteral("slotErrors")).toArray().size(), 1);
    const QPair<int, int> loc = state.mcp()->locateClip(id);
    const QVariantMap overrides = drift::appdetail::vectorSourceViewToVariant(state.clipAt(loc.first, loc.second).vector)
                                      .value(QStringLiteral("slots")).toMap();
    QCOMPARE(overrides.size(), 1);
    QCOMPARE(overrides.value(QStringLiteral("svg.box.fill")).toString(), QStringLiteral("#ffff0000"));

    const QJsonObject inspected = dispatcher.applyOne(QStringLiteral("inspect_lottie"), {{QStringLiteral("clip"), id}});
    QCOMPARE(inspected.value(QStringLiteral("elements")).toArray().size(), 1);

    QJsonObject r = dispatcher.applyOne(QStringLiteral("set_lottie_slot"),
                                        {{QStringLiteral("clip"), id}, {QStringLiteral("name"), QStringLiteral("svg.nope.fill")},
                                         {QStringLiteral("value"), QStringLiteral("#ff0000")}});
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    r = dispatcher.applyOne(QStringLiteral("set_lottie_slot"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("name"), QStringLiteral("svg.fill")},
                             {QStringLiteral("value"), QStringLiteral("not-a-colour")}});
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    r = dispatcher.applyOne(QStringLiteral("set_lottie_slot"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("name"), QStringLiteral("svg.opacity")},
                             {QStringLiteral("value"), 0.5}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const QJsonObject listed = dispatcher.applyOne(QStringLiteral("list_lottie_slots"), {{QStringLiteral("clip"), id}});
    // The four whole-drawing keys plus the one element override.
    QCOMPARE(listed.value(QStringLiteral("slots")).toArray().size(), 5);

    r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("vector.svg.box.fill.g")},
                             {QStringLiteral("at"), 1.0}, {QStringLiteral("value"), 1.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QVERIFY(state.clipAnimatedProperties(loc.first, loc.second).contains(QStringLiteral("vector.svg.box.fill.g")));
    QCOMPARE(state.keyframePropertyLabel(loc.first, loc.second, QStringLiteral("vector.svg.box.fill.g")),
             QStringLiteral("#box · Fill · Green"));
    state.setClipColorKeyframe(loc.first, loc.second, QStringLiteral("vector.svg.fill"), 0.5, QColor(0, 0, 255));
    QCOMPARE(state.propertyValueAt(loc.first, loc.second, QStringLiteral("vector.svg.fill.b"), 0.5, 0.0), 1.0);
    // Ids keep their case through the prop pipeline (element existence is the renderer's
    // business: an unknown id draws nothing different).
    r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("vector.svg.Box.opacity")},
                             {QStringLiteral("at"), 1.0}, {QStringLiteral("value"), 1.0}});
    QVERIFY(state.clipAnimatedProperties(loc.first, loc.second).contains(QStringLiteral("vector.svg.Box.opacity")));
    QVERIFY(!state.clipAnimatedProperties(loc.first, loc.second).contains(QStringLiteral("vector.svg.box.opacity")));
    // visible and a bare colour key are not scalars.
    for (const char *bad : {"vector.svg.box.visible", "vector.svg.box.fill", "vector.svg.box.nope"}) {
        dispatcher.applyOne(QStringLiteral("set_keyframe"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QLatin1String(bad)},
                             {QStringLiteral("at"), 1.0}, {QStringLiteral("value"), 1.0}});
        QVERIFY2(!state.clipAnimatedProperties(loc.first, loc.second).contains(QLatin1String(bad)), bad);
    }

    // Clearing the slot drops its keyframes too.
    r = dispatcher.applyOne(QStringLiteral("set_lottie_slot"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("name"), QStringLiteral("svg.box.fill")},
                             {QStringLiteral("value"), QJsonValue::Null}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QVERIFY(!state.clipAnimatedProperties(loc.first, loc.second).contains(QStringLiteral("vector.svg.box.fill.g")));
}

// A .svg dropped into the bin is a vector asset now, and places as a vector clip.
void McpTest::importSvgBecomesVectorAsset()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    AssetLibrary library;
    AppController state(&library);
    if (!state.vectorSupportAvailable())
        QSKIP("built without Skia");
    drift::mcp::McpDispatcher dispatcher(&state);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("logo.svg");
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"120\" height=\"80\"><rect width=\"120\" height=\"80\" fill=\"#ff0000\"/></svg>");
    file.close();
    const QJsonObject imported = dispatcher.applyOne(QStringLiteral("import_media"),
                                                     {{QStringLiteral("paths"), QJsonArray{path}}});
    QVERIFY2(imported.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(imported).toJson(QJsonDocument::Compact)));
    const QJsonArray rows = dispatcher.applyOne(QStringLiteral("list_assets"), {}).value(QStringLiteral("assets")).toArray();
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.at(0).toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("vector"));

    const QJsonObject placed = dispatcher.applyOne(QStringLiteral("place_clip"),
                                                   {{QStringLiteral("asset"), rows.at(0).toObject().value(QStringLiteral("id")).toString()},
                                                    {QStringLiteral("at"), 0.0}});
    QVERIFY2(placed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(placed).toJson(QJsonDocument::Compact)));
    const QPair<int, int> loc = state.mcp()->locateClip(placed.value(QStringLiteral("id")).toString());
    const ClipView clip = state.clipAt(loc.first, loc.second);
    QCOMPARE(clip.kind, QStringLiteral("vector"));
    QCOMPARE(clip.vector.kind, QStringLiteral("svg"));
    QCOMPARE(clip.vector.width, 120);
    QCOMPARE(clip.duration, drift::usToSeconds(drift::imageClipDurationUs()));
}

void McpTest::model3dToolboxIsCatalogued()
{
    QVERIFY(drift::mcp::toolboxNames().contains(QStringLiteral("model3d")));
    for (const char *op : {"add_model3d", "inspect_model3d", "set_model3d_source", "set_model3d_options"}) {
        QVERIFY2(drift::mcp::isKnownOp(QLatin1String(op)), op);
        QCOMPARE(drift::mcp::toolboxForOp(QLatin1String(op)), QStringLiteral("model3d"));
    }
    QVERIFY(drift::mcp::isReadOnlyOp(QStringLiteral("inspect_model3d")));
    QVERIFY(!drift::mcp::isReadOnlyOp(QStringLiteral("add_model3d")));
    const QJsonObject box = drift::mcp::toolboxPayload(QStringLiteral("model3d"));
    QVERIFY(box.value(QStringLiteral("ok")).toBool());
}

void McpTest::importGlbBecomesModel3dAsset()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/cube.glb");
    QVERIFY(QFileInfo::exists(path));
    const QJsonObject imported = dispatcher.applyOne(QStringLiteral("import_media"),
                                                     {{QStringLiteral("paths"), QJsonArray{path}}});
    QVERIFY2(imported.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(imported).toJson(QJsonDocument::Compact)));
    const QJsonArray rows = dispatcher.applyOne(QStringLiteral("list_assets"), {}).value(QStringLiteral("assets")).toArray();
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.at(0).toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("model3d"));

    const QJsonObject placed = dispatcher.applyOne(QStringLiteral("place_clip"),
                                                   {{QStringLiteral("asset"), rows.at(0).toObject().value(QStringLiteral("id")).toString()},
                                                    {QStringLiteral("at"), 0.0}});
    QVERIFY2(placed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(placed).toJson(QJsonDocument::Compact)));
    const QPair<int, int> loc = state.mcp()->locateClip(placed.value(QStringLiteral("id")).toString());
    const ClipView clip = state.clipAt(loc.first, loc.second);
    QCOMPARE(clip.kind, QStringLiteral("model3d"));
    const QVariantMap model = drift::appdetail::model3dSourceViewToVariant(clip.model3d);
    QCOMPARE(model.value(QStringLiteral("path")).toString(), path);
    QVERIFY(!model.contains(QStringLiteral("scale")));
    QVERIFY(clip.layer3d);
    QCOMPARE(model.value(QStringLiteral("loop")).toString(), QStringLiteral("loop"));
    QVERIFY(model.value(QStringLiteral("animations")).toList().isEmpty());
    QCOMPARE(clip.duration, drift::usToSeconds(drift::imageClipDurationUs()));
    // The overlay box is the model's bounding-box front face, centred on the canvas.
    bool found = false;
    for (const drift::PreviewBox &m : state.preview()->clipsAtPlayhead()) {
        if (m.kind != QLatin1String("model3d"))
            continue;
        found = true;
        const double cx = m.x + m.width / 2.0;
        const double cy = m.y + m.height / 2.0;
        QVERIFY(std::abs(cx - state.projectFile()->projectWidth() / 2.0) < 1.0);
        QVERIFY(std::abs(cy - state.projectFile()->projectHeight() / 2.0) < 1.0);
        QVERIFY(m.height > state.projectFile()->projectHeight() * 0.3);
        QVERIFY(m.height < state.projectFile()->projectHeight() * 0.8);
    }
    QVERIFY(found);

    const QJsonObject inspected = dispatcher.applyOne(QStringLiteral("inspect_model3d"),
                                                      {{QStringLiteral("clip"), placed.value(QStringLiteral("id")).toString()}});
    QVERIFY2(inspected.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(inspected).toJson(QJsonDocument::Compact)));
    QCOMPARE(inspected.value(QStringLiteral("vertexCount")).toInt(), 8);
    QVERIFY(inspected.contains(QStringLiteral("model3d")));
}

void McpTest::pdfClipOptionsAndKeyframes()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    // The smallest document PDFium (when installed) still opens: one empty A4 page. Offsets in the
    // xref are not checked by PDFium's repair pass, so the table is left empty.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("one.pdf"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("%PDF-1.4\n1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj\n"
               "2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj\n"
               "3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]>>endobj\n"
               "trailer<</Root 1 0 R/Size 4>>\n%%EOF\n");
    file.close();

    const QJsonObject imported = dispatcher.applyOne(QStringLiteral("import_media"),
                                                     {{QStringLiteral("paths"), QJsonArray{path}}});
    QVERIFY2(imported.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(imported).toJson(QJsonDocument::Compact)));
    const QJsonArray rows = dispatcher.applyOne(QStringLiteral("list_assets"), {}).value(QStringLiteral("assets")).toArray();
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.at(0).toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("pdf"));
    const QJsonObject placed = dispatcher.applyOne(QStringLiteral("place_clip"),
                                                   {{QStringLiteral("asset"), rows.at(0).toObject().value(QStringLiteral("id")).toString()},
                                                    {QStringLiteral("at"), 0.0}});
    QVERIFY2(placed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(placed).toJson(QJsonDocument::Compact)));
    const QString id = placed.value(QStringLiteral("id")).toString();
    const QPair<int, int> loc = state.mcp()->locateClip(id);
    QCOMPARE(state.clipAt(loc.first, loc.second).kind, QStringLiteral("pdf"));

    for (const char *op : {"inspect_pdf", "set_pdf_options"}) {
        QVERIFY2(drift::mcp::isKnownOp(QLatin1String(op)), op);
        QCOMPARE(drift::mcp::toolboxForOp(QLatin1String(op)), QStringLiteral("media"));
    }
    QVERIFY(drift::mcp::isReadOnlyOp(QStringLiteral("inspect_pdf")));
    QVERIFY(!drift::mcp::isReadOnlyOp(QStringLiteral("set_pdf_options")));

    QJsonObject r = dispatcher.applyOne(QStringLiteral("set_pdf_options"),
                                        {{QStringLiteral("clip"), id}, {QStringLiteral("firstPage"), 1},
                                         {QStringLiteral("layout"), QStringLiteral("grid")},
                                         {QStringLiteral("gridColumns"), 3}, {QStringLiteral("gap"), 20.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QVariantMap pdf = drift::appdetail::pdfSourceViewToVariant(state.clipAt(loc.first, loc.second).pdf);
    QCOMPARE(pdf.value(QStringLiteral("layout")).toString(), QStringLiteral("grid"));
    QCOMPARE(pdf.value(QStringLiteral("gridColumns")).toInt(), 3);
    QCOMPARE(pdf.value(QStringLiteral("gap")).toDouble(), 20.0);

    for (const QJsonObject &bad : {QJsonObject{{QStringLiteral("clip"), id}, {QStringLiteral("gridColumns"), 21}},
                                   QJsonObject{{QStringLiteral("clip"), id}, {QStringLiteral("gap"), 201.0}},
                                   QJsonObject{{QStringLiteral("clip"), id}, {QStringLiteral("firstPage"), 0}},
                                   QJsonObject{{QStringLiteral("clip"), id}, {QStringLiteral("layout"), QStringLiteral("spiral")}},
                                   QJsonObject{{QStringLiteral("clip"), id}}}) {
        r = dispatcher.applyOne(QStringLiteral("set_pdf_options"), bad);
        QVERIFY(!r.value(QStringLiteral("ok")).toBool());
        QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    }

    r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("pdf.scrollY")},
                             {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 0.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("pdf.scrollY")},
                             {QStringLiteral("at"), 2.0}, {QStringLiteral("value"), 4.0}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QVERIFY(state.clipAnimatedProperties(loc.first, loc.second).contains(QStringLiteral("pdf.scrollY")));
    QCOMPARE(state.propertyValueAt(loc.first, loc.second, QStringLiteral("pdf.scrollY"), 1.0, 0.0), 2.0);
    r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("pdf.nope")},
                             {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 1.0}});
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    const bool addon = drift::pdfium::available();
    r = dispatcher.applyOne(QStringLiteral("inspect_pdf"), {{QStringLiteral("path"), path}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QCOMPARE(r.value(QStringLiteral("addonAvailable")).toBool(), addon);
    QCOMPARE(r.value(QStringLiteral("addonId")).toString(), QStringLiteral("pdfium"));
    if (addon)
        QCOMPARE(r.value(QStringLiteral("pageCount")).toInt(), 1);
    else
        QCOMPARE(r.value(QStringLiteral("pageCount")).toInt(), 0);
    r = dispatcher.applyOne(QStringLiteral("inspect_pdf"), {{QStringLiteral("clip"), id}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QCOMPARE(r.value(QStringLiteral("layout")).toString(), QStringLiteral("grid"));
    QVERIFY(r.contains(QStringLiteral("scrollY")) && r.contains(QStringLiteral("zoom")));
    QVERIFY(r.value(QStringLiteral("keyframes")).toObject().contains(QStringLiteral("scrollY")));
    QVERIFY(!dispatcher.applyOne(QStringLiteral("inspect_pdf"), {{QStringLiteral("path"), QStringLiteral("/nope.pdf")}})
                 .value(QStringLiteral("ok")).toBool());
    QVERIFY(!dispatcher.applyOne(QStringLiteral("inspect_pdf"), {}).value(QStringLiteral("ok")).toBool());
}

void McpTest::model3dKeyframesAndOptions()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/cube.glb");
    const QJsonObject missing = dispatcher.applyOne(QStringLiteral("add_model3d"),
                                                    {{QStringLiteral("path"), QStringLiteral("/nope/none.glb")}});
    QVERIFY(!missing.value(QStringLiteral("ok")).toBool());

    const QJsonObject added = dispatcher.applyOne(QStringLiteral("add_model3d"),
                                                  {{QStringLiteral("path"), path}, {QStringLiteral("at"), 0.0},
                                                   {QStringLiteral("rotY"), 30.0}, {QStringLiteral("loop"), QStringLiteral("hold")},
                                                   {QStringLiteral("duration"), 4.0}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(added).toJson(QJsonDocument::Compact)));
    const QString id = added.value(QStringLiteral("id")).toString();
    const QPair<int, int> loc = state.mcp()->locateClip(id);
    const int track = loc.first;
    const int clip = loc.second;
    // A model is a 3D layer: the old rotY shorthand lands on the clip's own rotation, turned the
    // other way because the world's z points away from the viewer.
    QVariantMap model = drift::appdetail::model3dSourceViewToVariant(state.clipAt(track, clip).model3d);
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("rotationY"), 0.0, 0.0), -30.0);
    QVERIFY(state.clipAt(track, clip).layer3d);
    QCOMPARE(model.value(QStringLiteral("loop")).toString(), QStringLiteral("hold"));
    QCOMPARE(state.clipAt(track, clip).duration, 4.0);
    const auto boxSpan = [&]() {
        const ClipView data = state.clipAt(track, clip);
        return std::max(data.frameW
                            * state.propertyValueAt(track, clip, QStringLiteral("scaleX"), 0.0, 1.0),
                        data.frameH
                            * state.propertyValueAt(track, clip, QStringLiteral("scaleY"), 0.0, 1.0));
    };
    // Its largest extent starts at half the canvas height.
    QCOMPARE(boxSpan(), state.projectFile()->projectHeight() * 0.5);

    QJsonObject r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                                        {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("model3d.rotY")},
                                         {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 0.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("model3d.rotY")},
                             {QStringLiteral("at"), 2.0}, {QStringLiteral("value"), 180.0}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    // The legacy key keyframes the clip's rotationY.
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("rotationY"), 1.0, 0.0), -90.0);
    QVERIFY(state.clipAnimatedProperties(track, clip).contains(QStringLiteral("rotationY")));
    // And the light keys still live on the model.
    r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("model3d.light1_x")},
                             {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 0.25}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QVERIFY(state.clipAnimatedProperties(track, clip).contains(QStringLiteral("model3d.light1_x")));
    QCOMPARE(state.keyframePropertyLabel(track, clip, QStringLiteral("model3d.light1_x")), QStringLiteral("Light 1 left / right"));

    const QJsonObject nope = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                                                 {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("model3d.nope")},
                                                  {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 1.0}});
    QVERIFY(!nope.value(QStringLiteral("ok")).toBool());
    QCOMPARE(nope.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    // Options: the schema bounds depth before the clamp ever sees it.
    r = dispatcher.applyOne(QStringLiteral("set_model3d_options"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("depth"), 3.0}});
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    // The scale shorthand resizes the box about its centre, and the animation index clamps on a
    // static file.
    const double centreX = state.propertyValueAt(track, clip, QStringLiteral("positionX"), 0.0, 0.0);
    r = dispatcher.applyOne(QStringLiteral("set_model3d_options"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("scale"), 0.8}, {QStringLiteral("animation"), 5}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QCOMPARE(boxSpan(), state.projectFile()->projectHeight() * 0.8);
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("positionX"), 0.0, 0.0), centreX);
    model = drift::appdetail::model3dSourceViewToVariant(state.clipAt(track, clip).model3d);
    QCOMPARE(model.value(QStringLiteral("animation")).toInt(), 0);
    // modelScale / modelScaleZ are plain options too, default 1, and clamp.
    QCOMPARE(model.value(QStringLiteral("modelScale")).toDouble(), 1.0);
    QCOMPARE(model.value(QStringLiteral("modelScaleZ")).toDouble(), 1.0);
    r = dispatcher.applyOne(QStringLiteral("set_model3d_options"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("modelScale"), 2.0},
                             {QStringLiteral("modelScaleZ"), 0.5}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    model = drift::appdetail::model3dSourceViewToVariant(state.clipAt(track, clip).model3d);
    QCOMPARE(model.value(QStringLiteral("modelScale")).toDouble(), 2.0);
    QCOMPARE(model.value(QStringLiteral("modelScaleZ")).toDouble(), 0.5);
    state.undo();
    // depth clamps to the old 0..1 and becomes the eye distance.
    QCOMPARE(state.setModel3dOptions(track, clip, {{QStringLiteral("depth"), QVariant(3.0)}}), QString());
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("perspective"), 0.0, 0.0),
             state.projectFile()->projectHeight() / 2.0);
    QVERIFY(!state.setModel3dOptions(track, clip, {{QStringLiteral("nope"), QVariant(1.0)}}).isEmpty());
    state.undo();
    state.undo();
    QCOMPARE(boxSpan(), state.projectFile()->projectHeight() * 0.5);

    // The canvas grips size and spin a model like any clip.
    const ClipView frame = state.clipAt(track, clip);
    const double frameW = frame.frameW;
    const double frameH = frame.frameH;
    state.previewSetClipPlacement(track, clip, 160.0, 120.0, 300.0 / frameW, 200.0 / frameH);
    state.previewSetClipRotation(track, clip, 45.0);
    state.commitPreviewDrag();
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("rotation"), 0.0, 0.0), 45.0);
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("scaleX"), 0.0, 1.0) * frameW, 300.0);
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("scaleY"), 0.0, 1.0) * frameH, 200.0);
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("positionX"), 0.0, 0.0), 160.0);

    // The overlay box is the clip's rect, as for any 3D layer.
    bool found = false;
    for (const drift::PreviewBox &m : state.preview()->clipsAtPlayhead()) {
        if (m.track != track || m.clip != clip)
            continue;
        found = true;
        QCOMPARE(m.width, 300.0);
        QVERIFY(m.layer3d);
    }
    QVERIFY(found);
}

void McpTest::sceneCameraTools()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Subject"), 0.0);
    const QString subject = state.mcp()->compactClip(state.selectedTrack(), state.selectedClip()).value(QStringLiteral("id")).toString();
    drift::mcp::McpDispatcher dispatcher(&state);
    auto call = [&](const char *tool, const QJsonObject &args) {
        return dispatcher.applyOne(QString::fromLatin1(tool), args);
    };

    QCOMPARE(call("reset_camera", {}).value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QCOMPARE(call("camera_move", {{QStringLiteral("move"), QStringLiteral("pan_left")},
                                  {QStringLiteral("start"), 0.5}, {QStringLiteral("end"), 1.5}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QCOMPARE(call("camera_look_at", {{QStringLiteral("target"), QJsonObject{{QStringLiteral("x"), 1}, {QStringLiteral("y"), 1}}}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QVERIFY(!call("get_camera_state", {}).value(QStringLiteral("active")).toBool());

    const QJsonObject added = call("add_camera", {});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(added).toJson(QJsonDocument::Compact)));
    const QString camera = added.value(QStringLiteral("clip")).toString();

    QJsonObject cs = call("get_camera_state", {{QStringLiteral("at"), 0.5}});
    QVERIFY(cs.value(QStringLiteral("active")).toBool());
    QCOMPARE(cs.value(QStringLiteral("clip")).toString(), camera);
    QCOMPARE(cs.value(QStringLiteral("rotationY")).toDouble(), 0.0);
    QCOMPARE(cs.value(QStringLiteral("eye")).toArray().size(), 3);
    // The eye is in the 3D world: in front of the canvas centre, z away from the viewer.
    QCOMPARE(cs.value(QStringLiteral("eye")).toArray().at(2).toDouble(), -cs.value(QStringLiteral("zoom")).toDouble());
    const double halfWidth = state.project()->width() / 2.0;
    const double halfHeight = state.project()->height() / 2.0;
    QCOMPARE(cs.value(QStringLiteral("eye")).toArray().at(0).toDouble(), halfWidth);
    QCOMPARE(cs.value(QStringLiteral("eye")).toArray().at(1).toDouble(), halfHeight);
    // The same value in the other lens units: the default is a 50 mm lens.
    QVERIFY(qAbs(cs.value(QStringLiteral("focalLength")).toDouble() - 50.0) < 1e-6);
    QVERIFY(qAbs(cs.value(QStringLiteral("fov")).toDouble() - 26.99) < 0.01);
    QVERIFY(!cs.value(QStringLiteral("aimAtTarget")).toBool());

    // Off-centre point to the right and above: yaws right (positive), pitches up (positive), no roll.
    QJsonObject look = call("camera_look_at", {{QStringLiteral("target"), QJsonObject{{QStringLiteral("x"), halfWidth + 400}, {QStringLiteral("y"), halfHeight - 200}}}});
    QVERIFY2(look.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(look).toJson(QJsonDocument::Compact)));
    cs = call("get_camera_state", {{QStringLiteral("at"), 0.0}});
    QVERIFY(cs.value(QStringLiteral("rotationY")).toDouble() > 1.0);
    QVERIFY(cs.value(QStringLiteral("rotationX")).toDouble() > 1.0);
    QCOMPARE(cs.value(QStringLiteral("rotation")).toDouble(), 0.0);
    QVERIFY(qAbs(cs.value(QStringLiteral("eye")).toArray().at(0).toDouble() - halfWidth) < 0.1);
    // A clip as target works and a camera cannot look at itself.
    QVERIFY(call("camera_look_at", {{QStringLiteral("target"), subject}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!call("camera_look_at", {{QStringLiteral("target"), camera}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!call("camera_look_at", {{QStringLiteral("target"), QJsonObject{{QStringLiteral("x"), 1}}}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!call("camera_look_at", {}).value(QStringLiteral("ok")).toBool());

    // Locking on the target writes the point of interest and leaves the rotation offset at zero.
    QVERIFY(call("camera_look_at", {{QStringLiteral("target"), QJsonObject{{QStringLiteral("x"), halfWidth + 400}, {QStringLiteral("y"), halfHeight}}},
                                    {QStringLiteral("aimAtTarget"), true}}).value(QStringLiteral("ok")).toBool());
    cs = call("get_camera_state", {{QStringLiteral("at"), 0.0}});
    QVERIFY(cs.value(QStringLiteral("aimAtTarget")).toBool());
    QCOMPARE(cs.value(QStringLiteral("poi")).toArray().at(0).toDouble(), halfWidth + 400);
    QCOMPARE(cs.value(QStringLiteral("rotationY")).toDouble(), 0.0);

    // reset clears it, the zoom and the aim included.
    QVERIFY(call("reset_camera", {}).value(QStringLiteral("ok")).toBool());
    cs = call("get_camera_state", {});
    QCOMPARE(cs.value(QStringLiteral("rotationY")).toDouble(), 0.0);
    QCOMPARE(cs.value(QStringLiteral("x")).toDouble(), halfWidth);
    QVERIFY(!cs.value(QStringLiteral("aimAtTarget")).toBool());
    const double restZ = cs.value(QStringLiteral("z")).toDouble();

    // A move writes two keys; the middle sits between them; it is one undo step.
    const QJsonObject move = call("camera_move", {{QStringLiteral("move"), QStringLiteral("dolly_in")},
                                                  {QStringLiteral("start"), 0.0}, {QStringLiteral("end"), 2.0},
                                                  {QStringLiteral("amount"), 400}, {QStringLiteral("easing"), QStringLiteral("linear")}});
    QVERIFY2(move.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(move).toJson(QJsonDocument::Compact)));
    const QJsonObject keys = call("list_keyframes", {{QStringLiteral("clip"), camera}, {QStringLiteral("prop"), QStringLiteral("z")}});
    QCOMPARE(keys.value(QStringLiteral("keys")).toArray().size(), 2);
    const double z0 = call("get_camera_state", {{QStringLiteral("at"), 0.0}}).value(QStringLiteral("z")).toDouble();
    const double zm = call("get_camera_state", {{QStringLiteral("at"), 1.0}}).value(QStringLiteral("z")).toDouble();
    const double z1 = call("get_camera_state", {{QStringLiteral("at"), 2.0}}).value(QStringLiteral("z")).toDouble();
    QCOMPARE(z0, restZ);
    QVERIFY(qAbs(z1 - (restZ + 400.0)) < 1e-6);
    QVERIFY(zm > z0 && zm < z1);
    state.undo();
    QVERIFY(call("list_keyframes", {{QStringLiteral("clip"), camera}, {QStringLiteral("prop"), QStringLiteral("z")}}).value(QStringLiteral("keys")).toArray().isEmpty());
    state.redo();

    // A pan turns in place: the eye stays at the start's eye while rotationY moves.
    const double eyeX = call("get_camera_state", {{QStringLiteral("at"), 3.0}}).value(QStringLiteral("eye")).toArray().at(0).toDouble();
    QVERIFY(call("camera_move", {{QStringLiteral("move"), QStringLiteral("pan_right")}, {QStringLiteral("start"), 3.0}, {QStringLiteral("end"), 4.0}})
                .value(QStringLiteral("ok")).toBool());
    const QJsonObject panned = call("get_camera_state", {{QStringLiteral("at"), 4.0}});
    QVERIFY(panned.value(QStringLiteral("rotationY")).toDouble() > 1.0);
    QVERIFY(qAbs(panned.value(QStringLiteral("eye")).toArray().at(0).toDouble() - eyeX) < 0.1);
    // Orbit around a point moves the eye.
    QVERIFY(call("camera_move", {{QStringLiteral("move"), QStringLiteral("orbit_right")}, {QStringLiteral("start"), 4.2}, {QStringLiteral("end"), 4.9}})
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(call("get_camera_state", {{QStringLiteral("at"), 4.9}}).value(QStringLiteral("eye")).toArray().at(0).toDouble() > halfWidth + 100.0);

    // Bad arguments.
    QVERIFY(!call("camera_move", {{QStringLiteral("move"), QStringLiteral("zoom")}, {QStringLiteral("start"), 0}, {QStringLiteral("end"), 1}}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(call("camera_move", {{QStringLiteral("move"), QStringLiteral("crane_up")}, {QStringLiteral("start"), 2}, {QStringLiteral("end"), 1}}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(call("camera_move", {{QStringLiteral("move"), QStringLiteral("crane_up")}, {QStringLiteral("start"), 0}, {QStringLiteral("end"), 1}, {QStringLiteral("amount"), -5}}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(call("camera_move", {{QStringLiteral("move"), QStringLiteral("crane_up")}, {QStringLiteral("start"), 0}, {QStringLiteral("end"), 9999}}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(!call("camera_move", {{QStringLiteral("move"), QStringLiteral("crane_up")}, {QStringLiteral("start"), 0}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!call("camera_move", {{QStringLiteral("move"), QStringLiteral("crane_up")}, {QStringLiteral("start"), 0}, {QStringLiteral("end"), 1}, {QStringLiteral("easing"), QStringLiteral("bounce")}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!call("get_camera_state", {{QStringLiteral("clip"), subject}}).value(QStringLiteral("ok")).toBool());
}

void McpTest::lottieBatchUndoesAsOneStep()
{
    AssetLibrary library;
    AppController state(&library);
    if (!state.vectorSupportAvailable())
        QSKIP("built without Skia");
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject added = dispatcher.applyOne(QStringLiteral("add_lottie"),
                                                  {{QStringLiteral("json"), lottieFixture()}, {QStringLiteral("at"), 0.0}});
    QVERIFY(added.value(QStringLiteral("ok")).toBool());
    const QString id = added.value(QStringLiteral("id")).toString();
    const QPair<int, int> loc = state.mcp()->locateClip(id);

    const QJsonObject batch = dispatcher.apply(QJsonObject{
        {QStringLiteral("ops"),
         QJsonArray{
             QJsonObject{{QStringLiteral("tool"), QStringLiteral("set_lottie_slot")},
                         {QStringLiteral("args"), QJsonObject{{QStringLiteral("clip"), id}, {QStringLiteral("name"), QStringLiteral("accent")},
                                                              {QStringLiteral("value"), QStringLiteral("#00ff00")}}}},
             QJsonObject{{QStringLiteral("tool"), QStringLiteral("set_lottie_options")},
                         {QStringLiteral("args"), QJsonObject{{QStringLiteral("clip"), id}, {QStringLiteral("loop"), QStringLiteral("pingpong")}}}},
         }},
    });
    QVERIFY2(batch.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(batch).toJson(QJsonDocument::Compact)));
    QVariantMap vector = drift::appdetail::vectorSourceViewToVariant(state.clipAt(loc.first, loc.second).vector);
    QCOMPARE(vector.value(QStringLiteral("loop")).toString(), QStringLiteral("pingpong"));
    QCOMPARE(vector.value(QStringLiteral("slots")).toMap().size(), 1);

    state.undo();
    vector = drift::appdetail::vectorSourceViewToVariant(state.clipAt(loc.first, loc.second).vector);
    QCOMPARE(vector.value(QStringLiteral("loop")).toString(), QStringLiteral("hold"));
    QVERIFY(vector.value(QStringLiteral("slots")).toMap().isEmpty());
}

// The style schema now spells out every key setTextStyle accepts, so an animation patch is
// applied rather than listed under ignored.
void McpTest::setFadeCurveTakesAnEdge()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString id = state.mcp()->compactClip(track, clip).value(QStringLiteral("id")).toString();
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto clipRef = [&](QJsonObject o) {
        o.insert(QStringLiteral("clip"), id);
        return o;
    };
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_fade"), clipRef({{QStringLiteral("in"), 0.5}, {QStringLiteral("out"), 0.5}}))
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_fade_curve"),
                                clipRef({{QStringLiteral("curve"), QStringLiteral("linear")}, {QStringLiteral("edge"), QStringLiteral("out")}}))
                .value(QStringLiteral("ok")).toBool());
    const drift::Clip &c = state.project()->tracks().at(track).clips.at(clip);
    QCOMPARE(c.fadeOutCurve, drift::FadeCurve::Linear);
    QCOMPARE(c.fadeInCurve, drift::FadeCurve::Smooth);
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_fade_curve"), clipRef({{QStringLiteral("curve"), QStringLiteral("equalPower")}}))
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.project()->tracks().at(track).clips.at(clip).fadeInCurve, drift::FadeCurve::EqualPower);
    QCOMPARE(state.project()->tracks().at(track).clips.at(clip).fadeOutCurve, drift::FadeCurve::EqualPower);
    QVERIFY(!dispatcher.applyOne(QStringLiteral("set_fade_curve"),
                                 clipRef({{QStringLiteral("curve"), QStringLiteral("linear")}, {QStringLiteral("edge"), QStringLiteral("sideways")}}))
                 .value(QStringLiteral("ok")).toBool());

    // kind "fade" on set_animation lands on the fade layer, not the animation slot.
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_animation"),
                                clipRef({{QStringLiteral("which"), QStringLiteral("animIn")}, {QStringLiteral("kind"), QStringLiteral("fade")},
                                         {QStringLiteral("duration"), 1.0}}))
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(state.project()->tracks().at(track).clips.at(clip).animIn.isNone());
    QCOMPARE(state.project()->tracks().at(track).clips.at(clip).fadeInUs, drift::secondsToUs(1.0));
}

void McpTest::setTextStyleAcceptsAnimation()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString id = state.mcp()->compactClip(track, clip).value(QStringLiteral("id")).toString();
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject r = dispatcher.applyOne(
        QStringLiteral("set_text"),
        {{QStringLiteral("clip"), id},
         {QStringLiteral("style"), QJsonObject{
             {QStringLiteral("animIn"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("slideUp")}, {QStringLiteral("duration"), 0.8},
                                                     {QStringLiteral("unit"), QStringLiteral("word")}}},
             {QStringLiteral("outlineEnabled"), true},
             {QStringLiteral("outlineWidth"), 3.0},
             {QStringLiteral("fillKind"), QStringLiteral("linearGradient")},
             {QStringLiteral("colorSecondary"), QStringLiteral("#0000ff")},
             {QStringLiteral("pathBend"), 25.0},
             {QStringLiteral("accent"), QJsonObject{{QStringLiteral("rule"), QStringLiteral("everyNth")}, {QStringLiteral("n"), 3}}}}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QVERIFY2(!r.contains(QStringLiteral("ignored")), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const QVariantMap style = drift::appcontroller_detail::textStyleViewToVariant(state.clipAt(track, clip).textStyle);
    QCOMPARE(style.value(QStringLiteral("animIn")).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("slideUp"));
    QCOMPARE(style.value(QStringLiteral("animIn")).toMap().value(QStringLiteral("unit")).toString(), QStringLiteral("word"));
    QCOMPARE(style.value(QStringLiteral("outlineWidth")).toDouble(), 3.0);
    QCOMPARE(style.value(QStringLiteral("accent")).toMap().value(QStringLiteral("rule")).toString(), QStringLiteral("everyNth"));
    QCOMPARE(style.value(QStringLiteral("fillKind")).toString(), QStringLiteral("linearGradient"));
    QCOMPARE(style.value(QStringLiteral("colorSecondary")).toString(), QStringLiteral("#ff0000ff"));
    QCOMPARE(style.value(QStringLiteral("pathBend")).toDouble(), 25.0);
}

void McpTest::setTextStyleSolid3dMerges()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Solid"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString id = state.mcp()->compactClip(track, clip).value(QStringLiteral("id")).toString();
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto set = [&](const QJsonObject &solid) {
        return dispatcher.applyOne(QStringLiteral("set_text"),
                                   {{QStringLiteral("clip"), id},
                                    {QStringLiteral("style"), QJsonObject{{QStringLiteral("solid3d"), solid}}}});
    };
    QJsonObject r = set({{QStringLiteral("enabled"), true}, {QStringLiteral("depth"), 0.5},
                         {QStringLiteral("sideColor"), QStringLiteral("#ff0000")}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QVERIFY(!r.contains(QStringLiteral("ignored")));
    r = set({{QStringLiteral("bevelProfile"), QStringLiteral("chamfer")}, {QStringLiteral("metallic"), 0.8}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const drift::TextSolid &solid = state.project()->tracks().at(track).clips.at(clip).textStyle.solid3d;
    QVERIFY(solid.enabled);
    QCOMPARE(solid.depth, 0.5);
    QCOMPARE(solid.sideColor, QColor(QStringLiteral("#ff0000")));
    QCOMPARE(solid.bevelProfile, drift::TextBevelProfile::Chamfer);
    QCOMPARE(solid.metallic, 0.8);
    QVERIFY(state.project()->tracks().at(track).clips.at(clip).layer3d);

    r = set({{QStringLiteral("sideColor"), QString()}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QVERIFY(!state.project()->tracks().at(track).clips.at(clip).textStyle.solid3d.sideColor.isValid());
    const drift::TextSolidView solid3d = state.clipAt(track, clip).textStyle.solid3d;
    QCOMPARE(solid3d.depth, 0.5);
    QVERIFY(solid3d.sideColor.isEmpty());
}

void McpTest::textKeyframesThroughSetKeyframe()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Grow"), 0.0);
    const int track = state.selectedTrack();
    const int clip = state.selectedClip();
    const QString id = state.mcp()->compactClip(track, clip).value(QStringLiteral("id")).toString();
    drift::mcp::McpDispatcher dispatcher(&state);

    QJsonObject r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                                        {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("text.pixelSize")},
                                         {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 30.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    r = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                            {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("text.pixelSize")},
                             {QStringLiteral("at"), 2.0}, {QStringLiteral("value"), 90.0}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    // camelCase survives normalisation: the key lands on the style, not on "text.pixelsize".
    const QJsonObject listed = dispatcher.applyOne(QStringLiteral("list_keyframes"),
                                                   {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("text.pixelSize")}});
    QVERIFY(listed.value(QStringLiteral("ok")).toBool());
    QCOMPARE(listed.value(QStringLiteral("keys")).toArray().size(), 2);
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("text.pixelSize"), 1.0, 0.0), 60.0);
    QVERIFY(state.clipAnimatedProperties(track, clip).contains(QStringLiteral("text.pixelSize")));

    const QVariantMap style = drift::appcontroller_detail::textStyleViewToVariant(state.clipAt(track, clip).textStyle);
    QCOMPARE(style.value(QStringLiteral("keyframes")).toMap().value(QStringLiteral("pixelSize")).toMap()
                 .value(QStringLiteral("points")).toList().size(), 2);
    // The static scalar mirrors the last key written, so a detail row still reads sensibly.
    QCOMPARE(style.value(QStringLiteral("pixelSize")).toInt(), 90);

    // An unknown text key mints no track and is reported, not swallowed.
    const QJsonObject nope = dispatcher.applyOne(QStringLiteral("set_keyframe"),
                                                 {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("text.nope")},
                                                  {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 1.0}});
    QVERIFY(!nope.value(QStringLiteral("ok")).toBool());
    QCOMPARE(nope.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(!state.clipAnimatedProperties(track, clip).contains(QStringLiteral("text.nope")));
    QCOMPARE(drift::appcontroller_detail::textStyleViewToVariant(state.clipAt(track, clip).textStyle)
                 .value(QStringLiteral("keyframes")).toMap().size(), 1);

    // Colour fan-out.
    state.setClipColorKeyframe(track, clip, QStringLiteral("text.color"), 1.0, QColor(0, 128, 255));
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("text.color.b"), 1.0, 0.0), 1.0);
    // The legacy colour key lands on the fill layer's canonical track.
    QVERIFY(state.clipAnimatedProperties(track, clip).contains(QStringLiteral("text.layer.fill.color.r")));
    QCOMPARE(state.propertyValueAt(track, clip, QStringLiteral("text.layer.fill.color.b"), 1.0, 0.0), 1.0);
}

void McpTest::importMediaTakesLottieBundles()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    AssetLibrary library;
    AppController state(&library);
    if (!state.vectorSupportAvailable())
        QSKIP("built without Skia");
    drift::mcp::McpDispatcher dispatcher(&state);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString bundle = dir.filePath("slide.lottie");
    QVERIFY(writeStoredZip(bundle, {
        {QStringLiteral("manifest.json"), "{\"animations\":[{\"id\":\"slide\"}]}"},
        {QStringLiteral("animations/slide.json"), lottieFixture().toUtf8()},
    }));
    const QJsonObject imported = dispatcher.applyOne(QStringLiteral("import_media"),
                                                     {{QStringLiteral("paths"), QJsonArray{bundle}}});
    QVERIFY2(imported.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(imported).toJson(QJsonDocument::Compact)));
    QVERIFY(!imported.contains(QStringLiteral("missing")));

    const QJsonObject assets = dispatcher.applyOne(QStringLiteral("list_assets"), {});
    const QJsonArray rows = assets.value(QStringLiteral("assets")).toArray();
    QCOMPARE(rows.size(), 1);
    const QJsonObject asset = rows.at(0).toObject();
    QCOMPARE(asset.value(QStringLiteral("kind")).toString(), QStringLiteral("vector"));
    QCOMPARE(asset.value(QStringLiteral("name")).toString(), QStringLiteral("Slide"));

    // The bin asset places as a vector clip that runs the animation's own length.
    const QJsonObject placed = dispatcher.applyOne(QStringLiteral("place_clip"),
                                                   {{QStringLiteral("asset"), asset.value(QStringLiteral("id")).toString()}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(placed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(placed).toJson(QJsonDocument::Compact)));
    const QPair<int, int> loc = state.mcp()->locateClip(placed.value(QStringLiteral("id")).toString());
    const ClipView clip = state.clipAt(loc.first, loc.second);
    QCOMPARE(clip.kind, QStringLiteral("vector"));
    QCOMPARE(clip.duration, 2.0);
    QVERIFY(!clip.vector.isInline);
    QCOMPARE(clip.vector.width, 200);
}

void McpTest::historyEntriesHaveHashes()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject empty = dispatcher.applyOne(QStringLiteral("list_history"), {});
    QCOMPARE(empty.value(QStringLiteral("entries")).toArray().size(), 1);
    QCOMPARE(empty.value(QStringLiteral("current")).toInt(), 0);
    QCOMPARE(empty.value(QStringLiteral("hash")).toString().size(), 64);

    QVERIFY(dispatcher.applyOne(QStringLiteral("add_text"),
                                {{QStringLiteral("text"), QStringLiteral("A")},
                                 {QStringLiteral("at"), 0.0}})
                .value(QStringLiteral("ok"))
                .toBool());
    const QJsonObject hist = dispatcher.applyOne(QStringLiteral("list_history"), {});
    const QJsonArray entries = hist.value(QStringLiteral("entries")).toArray();
    QCOMPARE(entries.size(), 2);
    QVERIFY(entries.at(0).toObject().value(QStringLiteral("short")).toString()
            != entries.at(1).toObject().value(QStringLiteral("short")).toString());
    const QString undoHash = dispatcher.inspect({}).value(QStringLiteral("undo")).toObject()
                                 .value(QStringLiteral("hash")).toString();
    QCOMPARE(undoHash.size(), 12);
    QVERIFY(hist.value(QStringLiteral("hash")).toString().startsWith(undoHash));
}

void McpTest::undoToByHash()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    QVERIFY(dispatcher.applyOne(QStringLiteral("add_text"),
                                {{QStringLiteral("text"), QStringLiteral("A")},
                                 {QStringLiteral("at"), 0.0}})
                .value(QStringLiteral("ok"))
                .toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("add_text"),
                                {{QStringLiteral("text"), QStringLiteral("B")},
                                 {QStringLiteral("at"), 0.0}})
                .value(QStringLiteral("ok"))
                .toBool());

    const QJsonObject history = dispatcher.applyOne(QStringLiteral("list_history"), {});
    const QJsonArray entries = history.value(QStringLiteral("entries")).toArray();
    QCOMPARE(entries.size(), 3);
    QCOMPARE(entries.at(1).toObject().value(QStringLiteral("index")).toInt(), 1);
    const QString prefix = entries.at(1).toObject().value(QStringLiteral("short")).toString();
    QCOMPARE(prefix.size(), 12);

    const QJsonObject jumped = dispatcher.applyOne(QStringLiteral("undo_to"),
                                                   {{QStringLiteral("hash"), prefix}});
    QVERIFY2(jumped.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(jumped).toJson(QJsonDocument::Compact)));
    QCOMPARE(jumped.value(QStringLiteral("index")).toInt(), 1);
    QVERIFY(jumped.value(QStringLiteral("hash")).toString().startsWith(prefix));
    QCOMPARE(dispatcher.inspect({}).value(QStringLiteral("clips")).toInt(), 1);
}

void McpTest::snapshotFileHashMatchesHistory()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    QVERIFY(dispatcher.applyOne(QStringLiteral("add_text"),
                                {{QStringLiteral("text"), QStringLiteral("Snap")},
                                 {QStringLiteral("at"), 0.0}})
                .value(QStringLiteral("ok"))
                .toBool());

    const QJsonObject history = dispatcher.applyOne(QStringLiteral("list_history"), {});
    const QString hash = history.value(QStringLiteral("hash")).toString();
    QVERIFY(hash.size() == 64);

    const QJsonObject snap = dispatcher.applyOne(QStringLiteral("take_snapshot"),
                                                 {{QStringLiteral("label"), QStringLiteral("keep")}});
    QVERIFY2(snap.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(snap).toJson(QJsonDocument::Compact)));
    QCOMPARE(snap.value(QStringLiteral("hash")).toString(), hash);
    const QString path = snap.value(QStringLiteral("path")).toString();
    QVERIFY(QFile::exists(path));

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray json = file.readAll();
    QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(json, QCryptographicHash::Sha256).toHex()),
             hash);

    const QJsonObject listed = dispatcher.applyOne(QStringLiteral("list_snapshots"), {});
    QVERIFY(listed.value(QStringLiteral("ok")).toBool());
    QVERIFY(listed.value(QStringLiteral("n")).toInt() >= 1);
}

void McpTest::linearHistoryDropsRedo()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    QVERIFY(dispatcher.applyOne(QStringLiteral("add_text"),
                                {{QStringLiteral("text"), QStringLiteral("A")},
                                 {QStringLiteral("at"), 0.0}})
                .value(QStringLiteral("ok"))
                .toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("add_text"),
                                {{QStringLiteral("text"), QStringLiteral("B")},
                                 {QStringLiteral("at"), 0.0}})
                .value(QStringLiteral("ok"))
                .toBool());

    const QJsonObject before = dispatcher.applyOne(QStringLiteral("list_history"), {});
    QCOMPARE(before.value(QStringLiteral("entries")).toArray().at(0).toObject()
                 .value(QStringLiteral("index")).toInt(), 2);
    const QString dropped = before.value(QStringLiteral("entries")).toArray().at(0).toObject()
                                .value(QStringLiteral("short")).toString();

    QVERIFY(dispatcher.applyOne(QStringLiteral("undo_to"), {{QStringLiteral("index"), 1}})
                .value(QStringLiteral("ok"))
                .toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("add_text"),
                                {{QStringLiteral("text"), QStringLiteral("C")},
                                 {QStringLiteral("at"), 0.0}})
                .value(QStringLiteral("ok"))
                .toBool());

    const QJsonObject after = dispatcher.applyOne(QStringLiteral("list_history"), {});
    QCOMPARE(after.value(QStringLiteral("current")).toInt(), 2);
    QCOMPARE(after.value(QStringLiteral("entries")).toArray().size(), 3);
    QStringList hashes;
    for (const QJsonValue &v : after.value(QStringLiteral("entries")).toArray())
        hashes.append(v.toObject().value(QStringLiteral("short")).toString());
    QVERIFY(!hashes.contains(dropped));
    const QJsonObject missing = dispatcher.applyOne(QStringLiteral("undo_to"),
                                                    {{QStringLiteral("hash"), dropped}});
    QCOMPARE(missing.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(missing.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
}

namespace {

// The framing helpers take a FILE*, so a pipe is not needed: a temporary file seeded
// with the bytes a client would have written reads back identically.
std::FILE *stdioFixture(const QByteArray &input)
{
    std::FILE *f = std::tmpfile();
    if (!f)
        return nullptr;
    std::fwrite(input.constData(), 1, static_cast<size_t>(input.size()), f);
    std::rewind(f);
    return f;
}

QByteArray readAllFrom(std::FILE *f)
{
    std::rewind(f);
    QByteArray out;
    char buf[4096];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
        out.append(buf, static_cast<int>(n));
    return out;
}

} // namespace

// #135: Drift used to answer with LSP-style "Content-Length: N\r\n\r\n{...}". The MCP
// stdio transport is newline-delimited JSON, so the official SDK's reader choked on the
// header line and then stalled forever on a body with no trailing newline.
void McpTest::stdioFramingIsNewlineDelimited()
{
    std::FILE *out = std::tmpfile();
    QVERIFY(out);
    const auto close = qScopeGuard([out] { std::fclose(out); });

    drift::mcp::writeStdioMessage(
        out, QByteArray(R"({"jsonrpc":"2.0","id":1,"result":{"ok":true}})"));

    const QByteArray written = readAllFrom(out);
    QVERIFY(!written.contains("Content-Length"));
    QVERIFY(written.endsWith('\n'));
    QCOMPARE(written.count('\n'), 1);

    const QJsonObject parsed = QJsonDocument::fromJson(written.trimmed()).object();
    QCOMPARE(parsed.value(QStringLiteral("id")).toInt(), 1);
}

void McpTest::stdioWriteEscapesEmbeddedNewlines()
{
    std::FILE *out = std::tmpfile();
    QVERIFY(out);
    const auto close = qScopeGuard([out] { std::fclose(out); });

    const QJsonObject body{{QStringLiteral("text"), QStringLiteral("first\nsecond")}};
    drift::mcp::writeStdioMessage(out, QJsonDocument(body).toJson(QJsonDocument::Indented));

    const QByteArray written = readAllFrom(out);
    // Indented input, one line out: the message must not carry a raw newline.
    QCOMPARE(written.count('\n'), 1);
    QCOMPARE(QJsonDocument::fromJson(written).object().value(QStringLiteral("text")).toString(),
             QStringLiteral("first\nsecond"));
}

void McpTest::stdioReadsNewlineDelimited()
{
    const QByteArray first = R"({"jsonrpc":"2.0","id":1,"method":"initialize"})";
    const QByteArray second = R"({"jsonrpc":"2.0","method":"notifications/initialized"})";
    std::FILE *in = stdioFixture(first + "\n" + second + "\n");
    QVERIFY(in);
    const auto close = qScopeGuard([in] { std::fclose(in); });

    QCOMPARE(drift::mcp::readStdioMessage(in), first);
    QCOMPARE(drift::mcp::readStdioMessage(in), second);
    QVERIFY(drift::mcp::readStdioMessage(in).isEmpty());
}

// A UTF-8 BOM or a leading blank line used to knock the reader into header-block mode,
// where it waited for a blank line a newline-delimited client never sends.
void McpTest::stdioReadsCrlfBomAndBlankLines()
{
    const QByteArray message = R"({"jsonrpc":"2.0","id":7,"method":"tools/list"})";
    std::FILE *in = stdioFixture(QByteArray("\xEF\xBB\xBF") + "\r\n" + message + "\r\n");
    QVERIFY(in);
    const auto close = qScopeGuard([in] { std::fclose(in); });

    QCOMPARE(drift::mcp::readStdioMessage(in), message);
}

void McpTest::stdioReadsLegacyContentLength()
{
    const QByteArray message = R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})";
    std::FILE *in = stdioFixture("Content-Length: " + QByteArray::number(message.size())
                                 + "\r\nContent-Type: application/json\r\n\r\n" + message);
    QVERIFY(in);
    const auto close = qScopeGuard([in] { std::fclose(in); });

    QCOMPARE(drift::mcp::readStdioMessage(in), message);
}

// The old reader gave up at 64 KB, which an apply({ops:[...]}) batch can exceed.
void McpTest::stdioReadsLargeMessage()
{
    const QJsonObject body{{QStringLiteral("id"), 3},
                           {QStringLiteral("blob"), QString(200000, QLatin1Char('x'))}};
    const QByteArray message = QJsonDocument(body).toJson(QJsonDocument::Compact);
    QVERIFY(message.size() > 64 * 1024);

    std::FILE *in = stdioFixture(message + "\n");
    QVERIFY(in);
    const auto close = qScopeGuard([in] { std::fclose(in); });

    QCOMPARE(drift::mcp::readStdioMessage(in), message);
}

void McpTest::stdioReadsEofAndTrailingMessage()
{
    const QByteArray message = R"({"jsonrpc":"2.0","id":4,"method":"tools/list"})";
    std::FILE *unterminated = stdioFixture(message);
    QVERIFY(unterminated);
    const auto closeOne = qScopeGuard([unterminated] { std::fclose(unterminated); });
    // A client that closes without a trailing newline still gets its last message through.
    QCOMPARE(drift::mcp::readStdioMessage(unterminated), message);
    QVERIFY(drift::mcp::readStdioMessage(unterminated).isEmpty());

    std::FILE *empty = stdioFixture({});
    QVERIFY(empty);
    const auto closeTwo = qScopeGuard([empty] { std::fclose(empty); });
    QVERIFY(drift::mcp::readStdioMessage(empty).isEmpty());
}

// --- discoverability, validation and token diet ------------------------------------------

namespace {

QJsonObject firstTextPayload(const QJsonObject &result)
{
    const QJsonArray content = result.value(QStringLiteral("content")).toArray();
    return QJsonDocument::fromJson(content.at(0).toObject().value(QStringLiteral("text")).toString().toUtf8())
        .object();
}

QString addTextClip(drift::mcp::McpDispatcher &dispatcher, const QString &text = QStringLiteral("A"))
{
    return dispatcher.applyOne(QStringLiteral("add_text"),
                               {{QStringLiteral("text"), text}, {QStringLiteral("at"), 0.0}})
        .value(QStringLiteral("id"))
        .toString();
}

} // namespace

// Every op the catalog advertises has a handler — with empty args it may fail bad_args or
// not_found, but never unknown_op.
void McpTest::catalogDispatcherParity()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QStringList names = drift::mcp::opNames();
    QVERIFY(names.size() > 200);
    for (const QString &name : names) {
        const QJsonObject result = dispatcher.applyOne(name, {});
        QVERIFY2(result.value(QStringLiteral("error")).toString() != QLatin1String("unknown_op"), qPrintable(name));
        QVERIFY2(drift::mcp::isKnownOp(name), qPrintable(name));
        QVERIFY2(!drift::mcp::toolboxForOp(name).isEmpty(), qPrintable(name));
    }
    dispatcher.applyOne(QStringLiteral("pause"), {});
}

void McpTest::authoredEffectLifecycle()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const auto restore = qScopeGuard([&] {
        for (const char *sub : {"effects", "transitions", "animations", "audio-effects", "exports"})
            QDir(QDir(appData).filePath(QString::fromLatin1(sub))).removeRecursively();
        reloadEffectCatalog();
        reloadTransitionCatalog();
        reloadAnimationCatalog();
        reloadAudioEffectCatalog();
        QStandardPaths::setTestModeEnabled(false);
    });

    AssetLibrary library;
    AddonManager addons;
    AppController state(&library);
    state.setAddonManager(&addons);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *op, const QJsonObject &args) {
        return dispatcher.applyOne(QString::fromLatin1(op), args);
    };

    const QJsonObject guide = call("effect_authoring_guide", {{QStringLiteral("kind"), QStringLiteral("audio_effect")}});
    QVERIFY(guide.value(QStringLiteral("ok")).toBool());
    QVERIFY(guide.value(QStringLiteral("processors")).toArray().size() > 0);
    const QJsonObject pedals = guide.value(QStringLiteral("pedals")).toObject();
    QVERIFY(pedals.value(QStringLiteral("pedals")).toArray().size() > 26);
    QVERIFY(pedals.value(QStringLiteral("modulators")).toArray().size() == 3);

    const QJsonObject manifest{
        {QStringLiteral("displayName"), QStringLiteral("Test Tint")},
        {QStringLiteral("category"), QStringLiteral("color")},
        {QStringLiteral("parameters"), QJsonArray{QJsonObject{{QStringLiteral("identifier"), QStringLiteral("amount")},
                                                              {QStringLiteral("type"), QStringLiteral("float")},
                                                              {QStringLiteral("defaultValue"), 0.5}}}},
        {QStringLiteral("pipeline"),
         QJsonObject{{QStringLiteral("intermediateBuffers"), QJsonArray{}},
                     {QStringLiteral("passes"),
                      QJsonArray{QJsonObject{{QStringLiteral("passIndex"), 0},
                                             {QStringLiteral("fragmentShader"), QStringLiteral("main.frag")},
                                             {QStringLiteral("inputs"), QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("source_texture")}}}},
                                             {QStringLiteral("output"), QJsonObject{{QStringLiteral("type"), QStringLiteral("canvas")}}}}}}}},
    };
    const QString good = QStringLiteral(
        "#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\nuniform sampler2D u_currentTexture; uniform float amount;\n"
        "void main() { vec4 c = texture(u_currentTexture, v_texCoord); fragColor = vec4(c.rgb * amount, c.a); }\n");
    const auto effectArgs = [&](const QString &frag) {
        return QJsonObject{{QStringLiteral("kind"), QStringLiteral("effect")},
                           {QStringLiteral("slug"), QStringLiteral("test_tint")},
                           {QStringLiteral("manifest"), manifest},
                           {QStringLiteral("files"), QJsonObject{{QStringLiteral("main.frag"), frag}}}};
    };
    const QString target = QDir(appData).filePath(QStringLiteral("effects/test_tint"));

    QJsonObject missing = effectArgs(good);
    missing.insert(QStringLiteral("files"), QJsonObject{});
    QCOMPARE(call("create_effect", missing).value(QStringLiteral("error")).toString(), QStringLiteral("bad_manifest"));
    QVERIFY(!QFileInfo::exists(target));

    if (drift::gl::runtime().available()) {
        const QJsonObject broken = call("create_effect", effectArgs(QStringLiteral("#version 330 core\nvoid main() { nope; }\n")));
        QCOMPARE(broken.value(QStringLiteral("error")).toString(), QStringLiteral("shader_compile_failed"));
        QVERIFY(!broken.value(QStringLiteral("errors")).toArray().isEmpty());
        QVERIFY(!QFileInfo::exists(target));
    }

    const QJsonObject created = call("create_effect", effectArgs(good));
    QVERIFY2(created.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(created).toJson()));
    QCOMPARE(created.value(QStringLiteral("id")).toString(), QStringLiteral("user.test_tint"));
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("user.test_tint"));
    QVERIFY(def);
    QCOMPARE(QDir::cleanPath(def->gpu.packageDir), QDir::cleanPath(target));
    QCOMPARE(call("create_effect", effectArgs(good)).value(QStringLiteral("error")).toString(), QStringLiteral("exists"));

    QJsonObject updateArgs = effectArgs(QString(good).replace(QStringLiteral("c.rgb * amount"), QStringLiteral("c.rgb + amount")));
    updateArgs.remove(QStringLiteral("slug"));
    updateArgs.insert(QStringLiteral("id"), QStringLiteral("user.test_tint"));
    QVERIFY(call("update_effect", updateArgs).value(QStringLiteral("ok")).toBool());
    const QJsonObject src = call("get_effect_source", {{QStringLiteral("kind"), QStringLiteral("effect")},
                                                       {QStringLiteral("id"), QStringLiteral("user.test_tint")}});
    QVERIFY(src.value(QStringLiteral("user")).toBool());
    QCOMPARE(src.value(QStringLiteral("uses")).toInt(), 0);
    QVERIFY(!call("get_effect_source", {{QStringLiteral("kind"), QStringLiteral("effect")},
                                        {QStringLiteral("id"), QStringLiteral("adjust.brightness")}})
                 .contains(QStringLiteral("uses")));
    {
        const QJsonObject listed = call("list_effects", {{QStringLiteral("id"), QStringLiteral("user.test_tint")}});
        QVERIFY(listed.value(QStringLiteral("effects")).toArray().at(0).toObject().value(QStringLiteral("user")).toBool());
        const QJsonObject bundledRow = call("list_effects", {{QStringLiteral("id"), QStringLiteral("adjust.brightness")}});
        QVERIFY(!bundledRow.value(QStringLiteral("effects")).toArray().at(0).toObject().contains(QStringLiteral("user")));
    }
    QVERIFY(src.value(QStringLiteral("files")).toObject().value(QStringLiteral("main.frag")).toString().contains(QStringLiteral("c.rgb + amount")));

    const QJsonObject bundled = call("update_effect", {{QStringLiteral("kind"), QStringLiteral("effect")},
                                                       {QStringLiteral("id"), QStringLiteral("adjust.brightness")},
                                                       {QStringLiteral("manifest"), manifest}});
    QCOMPARE(bundled.value(QStringLiteral("error")).toString(), QStringLiteral("not_user_effect"));

    QTemporaryDir tmp;
    const QString out = tmp.filePath(QStringLiteral("tint.driftfx"));
    const QJsonObject exported = call("export_effect", {{QStringLiteral("kind"), QStringLiteral("effect")},
                                                        {QStringLiteral("id"), QStringLiteral("user.test_tint")},
                                                        {QStringLiteral("path"), out}});
    QVERIFY2(exported.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(exported).toJson()));
    const auto info = drift::addon::readManifest(exported.value(QStringLiteral("path")).toString(),
                                                 drift::addon::Container::User);
    QVERIFY2(info.has_value(), qPrintable(info ? QString() : info.error()));
    QCOMPARE(info->provides.first().kind, QStringLiteral("effects"));
    const QString reinstall = tmp.filePath(QStringLiteral("reinstall"));
    const auto reinstalled = drift::addon::install(exported.value(QStringLiteral("path")).toString(), reinstall, {},
                                                   nullptr, drift::addon::Container::User);
    QVERIFY2(reinstalled.has_value(), qPrintable(reinstalled ? QString() : reinstalled.error()));
    QVERIFY(QFile::exists(reinstall + QStringLiteral("/effects/test_tint/main.frag")));

    QVERIFY(call("delete_effect", {{QStringLiteral("kind"), QStringLiteral("effect")},
                                   {QStringLiteral("id"), QStringLiteral("user.test_tint")}})
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(!effectDefForId(QStringLiteral("user.test_tint")));
    QVERIFY(!QFileInfo::exists(target));

    QCOMPARE(call("import_effect", {{QStringLiteral("path"), QStringLiteral("relative.driftfx")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(call("import_effect", {{QStringLiteral("path"), tmp.filePath(QStringLiteral("nope.driftfx"))}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    const QString junk = tmp.filePath(QStringLiteral("junk.driftfx"));
    QFile junkFile(junk);
    QVERIFY(junkFile.open(QIODevice::WriteOnly));
    junkFile.write("not a package");
    junkFile.close();
    QCOMPARE(call("import_effect", {{QStringLiteral("path"), junk}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_package"));

    const QJsonObject imported = call("import_effect", {{QStringLiteral("path"), out}});
    QVERIFY2(imported.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(imported).toJson()));
    QCOMPARE(imported.value(QStringLiteral("ids")).toArray().at(0).toString(), QStringLiteral("user.test_tint"));
    QCOMPARE(imported.value(QStringLiteral("kind")).toString(), QStringLiteral("effect"));
    QVERIFY(effectDefForId(QStringLiteral("user.test_tint")));
    QCOMPARE(call("import_effect", {{QStringLiteral("path"), out}}).value(QStringLiteral("error")).toString(), QStringLiteral("exists"));
    QVERIFY(call("import_effect", {{QStringLiteral("path"), out}, {QStringLiteral("overwrite"), true}}).value(QStringLiteral("ok")).toBool());

    // The imported effect applies to a clip, and the use count follows it.
    const QString holder = addTextClip(dispatcher);
    QVERIFY(!holder.isEmpty());
    const QJsonObject applied = call("add_effect", {{QStringLiteral("clip"), holder}, {QStringLiteral("effect"), QStringLiteral("user.test_tint")}});
    QVERIFY2(applied.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(applied).toJson()));
    {
        const auto [hostTrack, hostClip] = state.mcp()->effectHostOf(holder, false);
        QVERIFY(hostTrack >= 0);
        const drift::Clip &clip = state.project()->tracks().at(hostTrack).clips.at(hostClip);
        QCOMPARE(clip.effects.size(), 1);
        QCOMPARE(clip.effects.first().catalogId, QStringLiteral("user.test_tint"));
    }
    QCOMPARE(call("get_effect_source", {{QStringLiteral("kind"), QStringLiteral("effect")}, {QStringLiteral("id"), QStringLiteral("user.test_tint")}})
                 .value(QStringLiteral("uses")).toInt(), 1);
    QVERIFY(call("delete_effect", {{QStringLiteral("kind"), QStringLiteral("effect")}, {QStringLiteral("id"), QStringLiteral("user.test_tint")},
                                   {QStringLiteral("force"), true}}).value(QStringLiteral("ok")).toBool());

    const QJsonObject audio = call("create_effect", {{QStringLiteral("kind"), QStringLiteral("audio_effect")},
                                                     {QStringLiteral("slug"), QStringLiteral("test_echo")},
                                                     {QStringLiteral("manifest"), QJsonObject{{QStringLiteral("processor"), QStringLiteral("echo")}}}});
    QVERIFY2(audio.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(audio).toJson()));
    QVERIFY(audioEffectDefForId(QStringLiteral("user.test_echo")));
    const QJsonObject badAudio = call("create_effect", {{QStringLiteral("kind"), QStringLiteral("audio_effect")},
                                                        {QStringLiteral("slug"), QStringLiteral("test_nope")},
                                                        {QStringLiteral("manifest"), QJsonObject{{QStringLiteral("processor"), QStringLiteral("nope")}}}});
    QCOMPARE(badAudio.value(QStringLiteral("error")).toString(), QStringLiteral("bad_manifest"));

    // The graph example the guide shows has to be one Drift accepts.
    const QString guideText = call("effect_authoring_guide", {{QStringLiteral("kind"), QStringLiteral("audio_effect")}})
                                  .value(QStringLiteral("guide")).toString();
    const int start = guideText.indexOf(QStringLiteral("{\"displayName\": \"Swirl\""));
    const int end = guideText.indexOf(QStringLiteral("\n\n- chain runs in order"), start);
    QVERIFY(start > 0 && end > start);
    QJsonParseError parseError;
    const QJsonObject example = QJsonDocument::fromJson(guideText.mid(start, end - start).toUtf8(), &parseError).object();
    QVERIFY2(parseError.error == QJsonParseError::NoError, qPrintable(parseError.errorString()));
    const QJsonObject graph = call("create_effect", {{QStringLiteral("kind"), QStringLiteral("audio_effect")},
                                                     {QStringLiteral("slug"), QStringLiteral("test_swirl")},
                                                     {QStringLiteral("manifest"), example}});
    QVERIFY2(graph.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(graph).toJson()));
    QVERIFY(audioEffectDefForId(QStringLiteral("user.test_swirl")));
    QVERIFY(audioEffectDefForId(QStringLiteral("user.test_swirl"))->graph->modulators.size() == 1);

    QJsonObject transition = manifest;
    QJsonObject pipeline = transition.value(QStringLiteral("pipeline")).toObject();
    QJsonArray passes = pipeline.value(QStringLiteral("passes")).toArray();
    QJsonObject pass = passes.at(0).toObject();
    pass.insert(QStringLiteral("inputs"), QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("source_texture")}, {QStringLiteral("index"), 0}},
                                                    QJsonObject{{QStringLiteral("type"), QStringLiteral("source_texture")}, {QStringLiteral("index"), 1}}});
    passes[0] = pass;
    pipeline.insert(QStringLiteral("passes"), passes);
    transition.insert(QStringLiteral("pipeline"), pipeline);
    const QJsonObject made = call("create_effect", {{QStringLiteral("kind"), QStringLiteral("transition")},
                                                    {QStringLiteral("slug"), QStringLiteral("test_mix")},
                                                    {QStringLiteral("manifest"), transition},
                                                    {QStringLiteral("files"), QJsonObject{{QStringLiteral("main.frag"), QStringLiteral(
        "#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\nuniform sampler2D u_fromTexture; uniform sampler2D u_toTexture;\n"
        "uniform float u_progress; uniform float amount;\n"
        "void main() { fragColor = mix(texture(u_fromTexture, v_texCoord), texture(u_toTexture, v_texCoord), u_progress * amount); }\n")}}}});
    QVERIFY2(made.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(made).toJson()));
    QVERIFY(transitionDefForId(QStringLiteral("user.test_mix")));

    // A created transition lands between two clips.
    QVERIFY(call("set_overlap", {{QStringLiteral("enabled"), true}}).value(QStringLiteral("ok")).toBool());
    const QJsonObject first = call("add_text", {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 10.0}});
    const QJsonObject second = call("add_text", {{QStringLiteral("text"), QStringLiteral("B")},
                                                 {QStringLiteral("at"), 10.0 + first.value(QStringLiteral("dur")).toDouble()}});
    QVERIFY(second.value(QStringLiteral("ok")).toBool());
    const QJsonObject placed = call("add_transition", {{QStringLiteral("clip"), first.value(QStringLiteral("id")).toString()},
                                                       {QStringLiteral("kind"), QStringLiteral("user.test_mix")}});
    QVERIFY2(placed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(placed).toJson()));
    QCOMPARE(placed.value(QStringLiteral("kind")).toString(), QStringLiteral("user.test_mix"));
    bool onTrack = false;
    for (const drift::Transition &t : state.project()->tracks().at(placed.value(QStringLiteral("track")).toInt()).transitions)
        onTrack = onTrack || t.kindId == QLatin1String("user.test_mix");
    QVERIFY(onTrack);
    QCOMPARE(call("get_effect_source", {{QStringLiteral("kind"), QStringLiteral("transition")}, {QStringLiteral("id"), QStringLiteral("user.test_mix")}})
                 .value(QStringLiteral("uses")).toInt(), 1);

    const QJsonObject animationGuide = call("effect_authoring_guide", {{QStringLiteral("kind"), QStringLiteral("animation")}});
    QVERIFY(animationGuide.value(QStringLiteral("guide")).toString().contains(QStringLiteral("u_direction")));

    QJsonObject animation = manifest;
    animation.insert(QStringLiteral("directions"), QJsonArray{QStringLiteral("in")});
    animation.insert(QStringLiteral("defaultDurationMs"), 320);
    const QJsonObject animFiles{{QStringLiteral("main.frag"), QStringLiteral(
        "#version 330 core\nin vec2 v_texCoord; out vec4 fragColor;\nuniform sampler2D u_currentTexture;\n"
        "uniform float u_progress; uniform float u_direction; uniform float amount;\n"
        "void main() { float settled = mix(u_progress, 1.0 - u_progress, u_direction);\n"
        "fragColor = texture(u_currentTexture, v_texCoord) * mix(1.0, settled, amount); }\n")}};
    const QJsonObject madeAnim = call("create_effect", {{QStringLiteral("kind"), QStringLiteral("animation")},
                                                        {QStringLiteral("slug"), QStringLiteral("test_pop")},
                                                        {QStringLiteral("manifest"), animation},
                                                        {QStringLiteral("files"), animFiles}});
    QVERIFY2(madeAnim.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(madeAnim).toJson()));
    const AnimationPresetEntry *animDef = animationDefForId(QStringLiteral("user.test_pop"));
    QVERIFY(animDef);
    QCOMPARE(animDef->defaultDurationMs, 320);
    QCOMPARE(call("create_effect", {{QStringLiteral("kind"), QStringLiteral("animation")},
                                    {QStringLiteral("slug"), QStringLiteral("test_pop")},
                                    {QStringLiteral("manifest"), animation},
                                    {QStringLiteral("files"), animFiles}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("exists"));

    const QJsonObject animList = call("list_animations", {{QStringLiteral("id"), QStringLiteral("user.test_pop")}});
    QVERIFY2(animList.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(animList).toJson()));
    const QJsonObject animRow = animList.value(QStringLiteral("animations")).toArray().at(0).toObject();
    QCOMPARE(animRow.value(QStringLiteral("defaultDurationMs")).toInt(), 320);
    QCOMPARE(animRow.value(QStringLiteral("directions")).toArray().size(), 1);

    const QJsonObject animSource = call("get_effect_source", {{QStringLiteral("kind"), QStringLiteral("animation")},
                                                              {QStringLiteral("id"), QStringLiteral("user.test_pop")}});
    QVERIFY2(animSource.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(animSource).toJson()));
    QVERIFY(animSource.value(QStringLiteral("files")).toObject().contains(QStringLiteral("main.frag")));
    QCOMPARE(animSource.value(QStringLiteral("uses")).toInt(), 0);

    const QJsonObject removedAnim = call("delete_effect", {{QStringLiteral("kind"), QStringLiteral("animation")},
                                                                   {QStringLiteral("id"), QStringLiteral("user.test_pop")}});
    QVERIFY2(removedAnim.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(removedAnim).toJson()));
    QVERIFY(!animationDefForId(QStringLiteral("user.test_pop")));
}

void McpTest::authoredEffectTimeHistory()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const auto restore = qScopeGuard([&] {
        QDir(QDir(appData).filePath(QStringLiteral("effects"))).removeRecursively();
        reloadEffectCatalog();
        QStandardPaths::setTestModeEnabled(false);
    });

    AssetLibrary library;
    AddonManager addons;
    AppController state(&library);
    state.setAddonManager(&addons);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *op, const QJsonObject &args) {
        return dispatcher.applyOne(QString::fromLatin1(op), args);
    };
    const auto dump = [](const QJsonObject &o) { return qPrintable(QString::fromUtf8(QJsonDocument(o).toJson())); };

    // 1. The guide.
    const QString guide = call("effect_authoring_guide", {{QStringLiteral("kind"), QStringLiteral("effect")}})
                              .value(QStringLiteral("guide")).toString();
    for (const char *needle : {"## Time effects", "historyFrame(float age, vec2 uv)", "historyCount()", "u_prevOutput",
                               "history:source", "history:previous-output", "u_history*"})
        QVERIFY2(guide.contains(QString::fromLatin1(needle)), needle);
    const QString tguide = call("effect_authoring_guide", {{QStringLiteral("kind"), QStringLiteral("transition")}})
                               .value(QStringLiteral("guide")).toString();
    QVERIFY(tguide.contains(QStringLiteral("u_history*")));
    QVERIFY(!tguide.contains(QStringLiteral("## Time effects")));
    const QString aguide = call("effect_authoring_guide", {{QStringLiteral("kind"), QStringLiteral("audio_effect")}})
                               .value(QStringLiteral("guide")).toString();
    QVERIFY(!aguide.contains(QStringLiteral("## Time effects")));

    // 2. The guide's example installs and compiles.
    const int start = guide.indexOf(QStringLiteral("{\"displayName\": \"Echo Trail\""));
    const int mid = guide.indexOf(QStringLiteral("\n\nfiles: "), start);
    const int end = guide.indexOf(QLatin1Char('\n'), mid + 9);
    QVERIFY(start > 0 && mid > start && end > mid);
    const QJsonObject manifest = QJsonDocument::fromJson(guide.mid(start, mid - start).toUtf8()).object();
    const QJsonObject files = QJsonDocument::fromJson(guide.mid(mid + 9, end - mid - 9).toUtf8()).object();
    QVERIFY(!manifest.isEmpty() && files.contains(QStringLiteral("main.frag")));
    const bool haveGl = drift::gl::runtime().available();
    QDir(QDir(appData).filePath(QStringLiteral("effects/test_echo_trail"))).removeRecursively();
    reloadEffectCatalog();
    const auto effectArgs = [&](const QString &slug, const QJsonObject &m, const QJsonObject &f) {
        return QJsonObject{{QStringLiteral("kind"), QStringLiteral("effect")},
                           {QStringLiteral("slug"), slug},
                           {QStringLiteral("manifest"), m},
                           {QStringLiteral("files"), f}};
    };
    const QJsonObject created = call("create_effect", effectArgs(QStringLiteral("test_echo_trail"), manifest, files));
    QVERIFY2(created.value(QStringLiteral("ok")).toBool(), dump(created));
    if (haveGl) {
        QCOMPARE(created.value(QStringLiteral("shaderCheck")).toString(), QStringLiteral("ok"));
    } else {
        QCOMPARE(created.value(QStringLiteral("shaderCheck")).toString(), QStringLiteral("skipped"));
        qInfo("no GL: the example's shader compile is not verified here; manifest acceptance is");
    }
    const EffectPresetEntry *def = effectDefForId(QStringLiteral("user.test_echo_trail"));
    QVERIFY(def);
    QCOMPARE(def->gpu.historyFrames, 8);
    QVERIFY(def->gpu.needsPrevOutput);

    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("v");
    clip.type = drift::ClipType::Video;
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(2.0);
    clip.srcIn = 0;
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks()[0].clips.append(clip);
    state.project()->ensureTrackIds();
    const QJsonObject added = call("add_effect", {{QStringLiteral("clip"), QStringLiteral("v")},
                                                  {QStringLiteral("effect"), QStringLiteral("user.test_echo_trail")}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(), dump(added));

    // 3. Manifest refusals.
    const auto refused = [&](const QString &slug, const QString &field, const QJsonValue &value, const char *text) {
        QJsonObject m = manifest;
        m.insert(field, value);
        const QJsonObject r = call("create_effect", effectArgs(slug, m, files));
        QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_manifest"));
        QVERIFY2(QString::fromUtf8(QJsonDocument(r).toJson()).contains(QString::fromLatin1(text)), dump(r));
        QVERIFY(!QFileInfo::exists(QDir(appData).filePath(QStringLiteral("effects/") + slug)));
    };
    const char *historyText = "history must be a whole number from 1 to 32";
    refused(QStringLiteral("test_hist_0"), QStringLiteral("history"), 0, historyText);
    refused(QStringLiteral("test_hist_33"), QStringLiteral("history"), 33, historyText);
    refused(QStringLiteral("test_hist_frac"), QStringLiteral("history"), 2.5, historyText);
    refused(QStringLiteral("test_hist_unknown"), QStringLiteral("nextFeatures"),
            QJsonArray{QStringLiteral("history:from-the-future")}, "needs a newer Drift");

    // 4. Name clashes (GL only).
    if (haveGl) {
        QJsonObject bare = manifest;
        bare.remove(QStringLiteral("history"));
        bare.remove(QStringLiteral("previousOutput"));
        bare.remove(QStringLiteral("nextFeatures"));
        QCOMPARE(call("create_effect", effectArgs(QStringLiteral("test_hist_bare"), bare, files))
                     .value(QStringLiteral("error")).toString(),
                 QStringLiteral("shader_compile_failed"));
        QString frag = files.value(QStringLiteral("main.frag")).toString();
        frag.replace(QStringLiteral("uniform sampler2D u_currentTexture;"),
                     QStringLiteral("uniform sampler2D u_prevOutput; uniform sampler2D u_currentTexture;"));
        QCOMPARE(call("create_effect", effectArgs(QStringLiteral("test_hist_redecl"), manifest,
                                                  QJsonObject{{QStringLiteral("main.frag"), frag}}))
                     .value(QStringLiteral("error")).toString(),
                 QStringLiteral("shader_compile_failed"));
    }
}

// The worked example in docs/procedural.md: each "### <file>" heading under "## Worked example" is
// followed by one fenced block. Testing the doc's own text keeps the guide and the tools in step.
static QMap<QString, QString> proceduralDocExample()
{
    QFile doc(QStringLiteral(":/docs/procedural.md"));
    if (!doc.open(QIODevice::ReadOnly))
        return {};
    const QString text = QString::fromUtf8(doc.readAll());
    const qsizetype start = text.indexOf(QStringLiteral("## Worked example"));
    const qsizetype end = text.indexOf(QStringLiteral("\n## MCP workflow"));
    if (start < 0 || end < start)
        return {};
    QMap<QString, QString> files;
    const QRegularExpression re(QStringLiteral("### ([A-Za-z0-9_.]+)\\n\\n```[a-z]*\\n(.*?)\\n```"),
                                QRegularExpression::DotMatchesEverythingOption);
    auto it = re.globalMatch(text.mid(start, end - start));
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        files.insert(m.captured(1), m.captured(2) + QLatin1Char('\n'));
    }
    return files;
}

void McpTest::generatorsAndScriptedText()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *op, const QJsonObject &args = {}) {
        return dispatcher.applyOne(QString::fromLatin1(op), args);
    };
    const auto dump = [](const QJsonObject &o) { return qPrintable(QJsonDocument(o).toJson()); };

    QVERIFY(drift::mcp::toolboxNames().contains(QStringLiteral("generators")));
    const QJsonObject listed = call("list_generators");
    QVERIFY2(listed.value(QStringLiteral("generators")).toArray().size() >= 8, dump(listed));
    QCOMPARE(listed.value(QStringLiteral("presets")).toArray().size(), 8);

    QCOMPARE(call("add_generator", {{QStringLiteral("id"), QStringLiteral("gen.nope")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QCOMPARE(call("add_generator", {{QStringLiteral("id"), QStringLiteral("gen.solid")},
                                    {QStringLiteral("params"), QJsonObject{{QStringLiteral("nope"), 1}}}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    const QJsonObject added = call("add_generator", {{QStringLiteral("id"), QStringLiteral("particles.confetti")},
                                                     {QStringLiteral("at"), 1.0},
                                                     {QStringLiteral("params"), QJsonObject{{QStringLiteral("emitter.x"), 0.25}}}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool() || added.value(QStringLiteral("id")).isString(), dump(added));
    const QString clipId = added.value(QStringLiteral("id")).toString();
    const auto clipRef = [&]() -> const drift::Clip & {
        return state.project()->tracks().at(added.value(QStringLiteral("track")).toInt()).clips.at(added.value(QStringLiteral("index")).toInt());
    };
    QCOMPARE(clipRef().type, drift::ClipType::Generator);
    QCOMPARE(clipRef().procedural.packageId, QStringLiteral("gen.particles"));
    QCOMPARE(clipRef().procedural.parameters.value(QStringLiteral("emitter.x")).toDouble(), 0.25);
    QCOMPARE(clipRef().procedural.parameters.value(QStringLiteral("burst")).toInt(), 160);
    QCOMPARE(clipRef().timelineStart, drift::secondsToUs(1.0));

    QVERIFY2(call("set_generator", {{QStringLiteral("clip"), clipId},
                                    {QStringLiteral("params"), QJsonObject{{QStringLiteral("gravity"), 500.0},
                                                                           {QStringLiteral("rainbow"), false},
                                                                           {QStringLiteral("emitter.y"), 0.4},
                                                                           {QStringLiteral("colorStart"), QStringLiteral("#ff0000")}}}})
                 .value(QStringLiteral("ok")).toBool(), "set_generator");
    QCOMPARE(clipRef().procedural.parameters.value(QStringLiteral("gravity")).toDouble(), 500.0);
    QCOMPARE(clipRef().procedural.parameters.value(QStringLiteral("emitter.y")).toDouble(), 0.4);
    QCOMPARE(clipRef().procedural.parameters.value(QStringLiteral("emitter.x")).toDouble(), 0.25);
    QCOMPARE(clipRef().procedural.parameters.value(QStringLiteral("colorStart")).toString(), QStringLiteral("#ff0000"));
    QCOMPARE(call("set_generator", {{QStringLiteral("clip"), clipId},
                                    {QStringLiteral("params"), QJsonObject{{QStringLiteral("emitter"), 0.5}}}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    // Animating the emitter rides on the ordinary proc.<key> keyframes.
    QVERIFY2(call("set_keyframe", {{QStringLiteral("clip"), clipId}, {QStringLiteral("prop"), QStringLiteral("proc.emitter.x")},
                                   {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 0.1}})
                 .value(QStringLiteral("error")).toString().isEmpty(), "keyframe emitter.x");
    QVERIFY(clipRef().procedural.paramKeyframes.contains(QStringLiteral("emitter.x")));

    // Scripted text.
    QVERIFY(call("list_text_scripts").value(QStringLiteral("presets")).toArray().size() >= 7);
    const QJsonObject text = call("add_text", {{QStringLiteral("text"), QStringLiteral("hello")}, {QStringLiteral("at"), 0.0}});
    const QString textId = text.value(QStringLiteral("id")).toString();
    QVERIFY2(!textId.isEmpty(), dump(text));
    const QJsonObject scripted = call("set_text_script", {{QStringLiteral("clip"), textId}, {QStringLiteral("preset"), QStringLiteral("timecode")}});
    QVERIFY2(scripted.value(QStringLiteral("ok")).toBool(), dump(scripted));
    QCOMPARE(scripted.value(QStringLiteral("text")).toString(), QStringLiteral("00:00:00:00"));
    const QJsonObject broken = call("set_text_script", {{QStringLiteral("clip"), textId}, {QStringLiteral("script"), QStringLiteral("return nope.x")}});
    QVERIFY(!broken.value(QStringLiteral("ok")).toBool());
    QVERIFY2(broken.value(QStringLiteral("error")).toString().contains(QStringLiteral("script:1")), dump(broken));
    QCOMPARE(call("set_text_script", {{QStringLiteral("clip"), clipId}, {QStringLiteral("script"), QStringLiteral("return 1")}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("type_mismatch"));
    QCOMPARE(call("set_text_script", {{QStringLiteral("clip"), textId}, {QStringLiteral("preset"), QStringLiteral("nope")}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QVERIFY(call("set_text_script", {{QStringLiteral("clip"), textId}, {QStringLiteral("script"), QString()}}).value(QStringLiteral("ok")).toBool());
}

void McpTest::proceduralAuthoringLifecycle()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const auto restore = qScopeGuard([&] {
        QDir(QDir(appData).filePath(QStringLiteral("procedurals"))).removeRecursively();
        reloadProceduralCatalog();
        QStandardPaths::setTestModeEnabled(false);
    });
    QDir(QDir(appData).filePath(QStringLiteral("procedurals"))).removeRecursively();
    reloadProceduralCatalog();

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *op, const QJsonObject &args = {}) {
        return dispatcher.applyOne(QString::fromLatin1(op), args);
    };
    const auto dump = [](const QJsonObject &o) { return qPrintable(QJsonDocument(o).toJson()); };

    QMap<QString, QString> example = proceduralDocExample();
    QVERIFY2(example.size() == 4, "docs/procedural.md worked example must have 4 files");
    const QJsonObject manifest = QJsonDocument::fromJson(example.take(QStringLiteral("procedural.json")).toUtf8()).object();
    QVERIFY(!manifest.isEmpty());
    const auto filesJson = [](const QMap<QString, QString> &files) {
        QJsonObject o;
        for (auto it = files.cbegin(); it != files.cend(); ++it)
            o.insert(it.key(), it.value());
        return o;
    };
    const auto createArgs = [&](const QString &slug, const QMap<QString, QString> &files) {
        return QJsonObject{{QStringLiteral("slug"), slug},
                           {QStringLiteral("manifest"), manifest},
                           {QStringLiteral("files"), filesJson(files)}};
    };
    const QString target = QDir(appData).filePath(QStringLiteral("procedurals/orbs"));

    // The guide is the docs file itself.
    const QJsonObject guide = call("procedural_authoring_guide");
    QVERIFY(guide.value(QStringLiteral("ok")).toBool());
    QFile docFile(QStringLiteral(":/docs/procedural.md"));
    QVERIFY(docFile.open(QIODevice::ReadOnly));
    QCOMPARE(guide.value(QStringLiteral("guide")).toString(), QString::fromUtf8(docFile.readAll()));

    // Invalid packages install nothing.
    QMap<QString, QString> noPartner = example;
    noPartner.remove(QStringLiteral("lit.frag"));
    QCOMPARE(call("create_procedural", createArgs(QStringLiteral("orbs"), noPartner)).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_manifest"));
    QMap<QString, QString> syntax = example;
    syntax.insert(QStringLiteral("main.lua"), QStringLiteral("local = = 1\n"));
    const QJsonObject syntaxReply = call("create_procedural", createArgs(QStringLiteral("orbs"), syntax));
    QCOMPARE(syntaxReply.value(QStringLiteral("error")).toString(), QStringLiteral("lua_error"));
    QVERIFY(!syntaxReply.value(QStringLiteral("errors")).toArray().isEmpty());
    QMap<QString, QString> wrongShader = example;
    wrongShader.insert(QStringLiteral("main.lua"), example.value(QStringLiteral("main.lua")).replace(QStringLiteral("\"lit\""), QStringLiteral("\"missing\"")));
    const QJsonObject wrongReply = call("create_procedural", createArgs(QStringLiteral("orbs"), wrongShader));
    QCOMPARE(wrongReply.value(QStringLiteral("error")).toString(), QStringLiteral("lua_error"));
    QVERIFY(wrongReply.value(QStringLiteral("errors")).toArray().at(0).toString().contains(QStringLiteral("missing")));
    QCOMPARE(call("create_procedural", createArgs(QStringLiteral("Bad Slug!"), example)).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    const bool haveGl = drift::gl::runtime().available();
    if (haveGl) {
        QMap<QString, QString> brokenGlsl = example;
        brokenGlsl.insert(QStringLiteral("lit.frag"), QStringLiteral("#version 330 core\nvoid main() { nope; }\n"));
        const QJsonObject broken = call("create_procedural", createArgs(QStringLiteral("orbs"), brokenGlsl));
        QCOMPARE(broken.value(QStringLiteral("error")).toString(), QStringLiteral("shader_compile_failed"));
        QVERIFY(broken.value(QStringLiteral("errors")).toArray().at(0).toString().startsWith(QStringLiteral("lit:")));
        QVERIFY(!broken.value(QStringLiteral("shaders")).toObject().value(QStringLiteral("lit")).toObject().value(QStringLiteral("ok")).toBool());
    }
    QVERIFY(!QFileInfo::exists(target));
    QVERIFY(!hasProcedural(QStringLiteral("user.orbs")));

    // The doc's example validates and installs.
    const QJsonObject created = call("create_procedural", createArgs(QStringLiteral("orbs"), example));
    QVERIFY2(created.value(QStringLiteral("ok")).toBool(), dump(created));
    QCOMPARE(created.value(QStringLiteral("id")).toString(), QStringLiteral("user.orbs"));
    QCOMPARE(created.value(QStringLiteral("shaderCheck")).toString(), haveGl ? QStringLiteral("ok") : QStringLiteral("skipped"));
    QCOMPARE(created.value(QStringLiteral("stats")).toObject().value(QStringLiteral("instanceCount")).toInt(), 36);
    QVERIFY(hasProcedural(QStringLiteral("user.orbs")));
    QCOMPARE(call("create_procedural", createArgs(QStringLiteral("orbs"), example)).value(QStringLiteral("error")).toString(),
             QStringLiteral("exists"));

    bool listed = false;
    for (const QJsonValue &v : call("list_procedurals").value(QStringLiteral("procedurals")).toArray()) {
        const QJsonObject row = v.toObject();
        if (row.value(QStringLiteral("id")).toString() != QLatin1String("user.orbs"))
            continue;
        listed = true;
        QVERIFY(row.value(QStringLiteral("user")).toBool());
        QCOMPARE(row.value(QStringLiteral("params")).toArray().size(), 6);
        QCOMPARE(row.value(QStringLiteral("shaders")).toArray().at(0).toString(), QStringLiteral("lit"));
    }
    QVERIFY(listed);

    const QJsonObject source = call("get_procedural_source", {{QStringLiteral("id"), QStringLiteral("user.orbs")}});
    QVERIFY2(source.value(QStringLiteral("ok")).toBool(), dump(source));
    QVERIFY(source.value(QStringLiteral("user")).toBool());
    QCOMPARE(source.value(QStringLiteral("uses")).toInt(), 0);
    QCOMPARE(source.value(QStringLiteral("files")).toObject().value(QStringLiteral("lit.vert")).toString(), example.value(QStringLiteral("lit.vert")));
    QCOMPARE(source.value(QStringLiteral("manifest")).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("user.orbs"));
    QCOMPARE(call("get_procedural_source", {{QStringLiteral("id"), QStringLiteral("user.nope")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));

    // evaluate by id: counts, bounds, lights, camera mode.
    const QJsonObject eval = call("evaluate_procedural", {{QStringLiteral("id"), QStringLiteral("user.orbs")},
                                                          {QStringLiteral("t"), 1.5},
                                                          {QStringLiteral("params"), QJsonObject{{QStringLiteral("count"), 3}}}});
    QVERIFY2(eval.value(QStringLiteral("ok")).toBool(), dump(eval));
    QCOMPARE(eval.value(QStringLiteral("stats")).toObject().value(QStringLiteral("instanceCount")).toInt(), 9);
    QCOMPARE(eval.value(QStringLiteral("cameraMode")).toString(), QStringLiteral("world"));
    QVERIFY(!eval.value(QStringLiteral("cameraRead")).toBool());
    QCOMPARE(eval.value(QStringLiteral("lights")).toArray().size(), 2);
    QCOMPARE(eval.value(QStringLiteral("meshes")).toArray().at(0).toObject().value(QStringLiteral("shader")).toString(), QStringLiteral("lit"));
    const QJsonObject bounds = eval.value(QStringLiteral("bounds")).toObject();
    QVERIFY(bounds.value(QStringLiteral("max")).toArray().at(0).toDouble() > bounds.value(QStringLiteral("min")).toArray().at(0).toDouble());
    QCOMPARE(call("evaluate_procedural", {{QStringLiteral("id"), QStringLiteral("user.orbs")},
                                          {QStringLiteral("params"), QJsonObject{{QStringLiteral("nope"), 1}}}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    // update: partial files, then a camera of its own flips the mode.
    QString ownCamera = example.value(QStringLiteral("main.lua"));
    ownCamera += QStringLiteral("scene:camera{eye = {cx, cy, -900}, target = {cx, cy, 0}, fov = 0.8}\nprint('own camera')\n");
    const QJsonObject updated = call("update_procedural", {{QStringLiteral("id"), QStringLiteral("user.orbs")},
                                                           {QStringLiteral("files"), QJsonObject{{QStringLiteral("main.lua"), ownCamera}}}});
    QVERIFY2(updated.value(QStringLiteral("ok")).toBool(), dump(updated));
    QCOMPARE(updated.value(QStringLiteral("log")).toArray().at(0).toString(), QStringLiteral("own camera"));
    const QJsonObject own = call("evaluate_procedural", {{QStringLiteral("id"), QStringLiteral("user.orbs")}});
    QCOMPARE(own.value(QStringLiteral("cameraMode")).toString(), QStringLiteral("own"));
    QVERIFY(own.value(QStringLiteral("camera")).toObject().contains(QStringLiteral("eye")));
    QVERIFY(call("get_procedural_source", {{QStringLiteral("id"), QStringLiteral("user.orbs")}})
                .value(QStringLiteral("files")).toObject().value(QStringLiteral("lit.frag")).toString()
            == example.value(QStringLiteral("lit.frag")));
    const QJsonObject badUpdate = call("update_procedural", {{QStringLiteral("id"), QStringLiteral("user.orbs")},
                                                             {QStringLiteral("files"), QJsonObject{{QStringLiteral("main.lua"), QStringLiteral("error('boom')")}}}});
    QCOMPARE(badUpdate.value(QStringLiteral("error")).toString(), QStringLiteral("lua_error"));
    QVERIFY(badUpdate.value(QStringLiteral("errors")).toArray().at(0).toString().contains(QStringLiteral("boom")));
    QVERIFY(call("get_procedural_source", {{QStringLiteral("id"), QStringLiteral("user.orbs")}})
                .value(QStringLiteral("files")).toObject().value(QStringLiteral("main.lua")).toString().contains(QStringLiteral("own camera")));
    QCOMPARE(call("update_procedural", {{QStringLiteral("id"), QStringLiteral("user.orbs")},
                                        {QStringLiteral("remove_files"), QJsonArray{QStringLiteral("lit.frag")}}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_manifest"));

    // edits: exact-once replacements applied before validation; a miss writes nothing.
    const QJsonObject edited = call("update_procedural",
                                    {{QStringLiteral("id"), QStringLiteral("user.orbs")},
                                     {QStringLiteral("edits"), QJsonArray{QJsonObject{{QStringLiteral("file"), QStringLiteral("main.lua")},
                                                                                       {QStringLiteral("old"), QStringLiteral("print('own camera')")},
                                                                                       {QStringLiteral("new"), QStringLiteral("print('edited')")}}}}});
    QVERIFY2(edited.value(QStringLiteral("ok")).toBool(), dump(edited));
    QCOMPARE(edited.value(QStringLiteral("log")).toArray().at(0).toString(), QStringLiteral("edited"));
    const QString mainAfter = call("get_procedural_source", {{QStringLiteral("id"), QStringLiteral("user.orbs")}})
                                  .value(QStringLiteral("files")).toObject().value(QStringLiteral("main.lua")).toString();
    QVERIFY(mainAfter.contains(QStringLiteral("print('edited')")) && !mainAfter.contains(QStringLiteral("own camera')")));
    for (const QString &old : {QStringLiteral("no such text"), QStringLiteral("local")}) {
        const QJsonObject missed = call("update_procedural",
                                        {{QStringLiteral("id"), QStringLiteral("user.orbs")},
                                         {QStringLiteral("edits"), QJsonArray{QJsonObject{{QStringLiteral("file"), QStringLiteral("main.lua")},
                                                                                           {QStringLiteral("old"), QStringLiteral("print('edited')")},
                                                                                           {QStringLiteral("new"), QStringLiteral("print('again')")}},
                                                                              QJsonObject{{QStringLiteral("file"), QStringLiteral("main.lua")},
                                                                                           {QStringLiteral("old"), old},
                                                                                           {QStringLiteral("new"), QStringLiteral("x")}}}}});
        QCOMPARE(missed.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QVERIFY2(missed.value(QStringLiteral("detail")).toString().contains(QStringLiteral("edits[1] (main.lua)")),
                 dump(missed));
    }
    QCOMPARE(call("get_procedural_source", {{QStringLiteral("id"), QStringLiteral("user.orbs")}})
                 .value(QStringLiteral("files")).toObject().value(QStringLiteral("main.lua")).toString(),
             mainAfter);

    // Back to the world camera for the clip.
    QVERIFY(call("update_procedural", {{QStringLiteral("id"), QStringLiteral("user.orbs")},
                                       {QStringLiteral("files"), filesJson({{QStringLiteral("main.lua"), example.value(QStringLiteral("main.lua"))}})}})
                .value(QStringLiteral("ok")).toBool());

    // Placing, keyframing and evaluating a clip.
    QCOMPARE(call("add_procedural", {{QStringLiteral("id"), QStringLiteral("user.nope")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QCOMPARE(call("add_procedural", {{QStringLiteral("id"), QStringLiteral("user.orbs")},
                                     {QStringLiteral("params"), QJsonObject{{QStringLiteral("nope"), 1}}}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    const int tracksBefore = state.project()->tracks().size();
    const QJsonObject added = call("add_procedural", {{QStringLiteral("id"), QStringLiteral("user.orbs")},
                                                      {QStringLiteral("at"), 0.0},
                                                      {QStringLiteral("duration"), 4.0},
                                                      {QStringLiteral("params"), QJsonObject{{QStringLiteral("count"), 3}}}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(), dump(added));
    QVERIFY(state.project()->tracks().size() >= tracksBefore);
    const QString clipId = added.value(QStringLiteral("id")).toString();
    const auto clipRef = [&]() -> const drift::Clip & {
        return state.project()->tracks().at(added.value(QStringLiteral("track")).toInt()).clips.at(added.value(QStringLiteral("index")).toInt());
    };
    QCOMPARE(clipRef().type, drift::ClipType::Procedural);
    QCOMPARE(clipRef().procedural.parameters.value(QStringLiteral("count")).toInt(), 3);
    QCOMPARE(call("get_procedural_source", {{QStringLiteral("id"), QStringLiteral("user.orbs")}}).value(QStringLiteral("uses")).toInt(), 1);

    QCOMPARE(call("set_keyframe", {{QStringLiteral("clip"), clipId}, {QStringLiteral("prop"), QStringLiteral("proc.bogus")},
                                   {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 1.0}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(call("set_keyframe", {{QStringLiteral("clip"), clipId}, {QStringLiteral("prop"), QStringLiteral("proc.tint")},
                                   {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 1.0}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    for (const auto &[at, value] : {std::pair{0.0, 1.0}, std::pair{2.0, 5.0}}) {
        const QJsonObject keyed = call("set_keyframe", {{QStringLiteral("clip"), clipId}, {QStringLiteral("prop"), QStringLiteral("proc.speed")},
                                                        {QStringLiteral("at"), at}, {QStringLiteral("value"), value}});
        QVERIFY2(keyed.value(QStringLiteral("ok")).toBool(), dump(keyed));
    }
    QVERIFY(call("set_keyframe", {{QStringLiteral("clip"), clipId}, {QStringLiteral("prop"), QStringLiteral("proc.tint.r")},
                                  {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 0.25}})
                .value(QStringLiteral("ok")).toBool());
    const QJsonObject keys = call("list_keyframes", {{QStringLiteral("clip"), clipId}, {QStringLiteral("prop"), QStringLiteral("proc.speed")}});
    QCOMPARE(keys.value(QStringLiteral("keys")).toArray().size(), 2);
    QCOMPARE(keys.value(QStringLiteral("keys")).toArray().at(1).toObject().value(QStringLiteral("value")).toDouble(), 5.0);
    QCOMPARE(clipRef().procedural.paramKeyframes.value(QStringLiteral("speed")).keyframes().size(), 2);
    const QJsonArray animated = call("list_animated_properties", {{QStringLiteral("clip"), clipId}}).value(QStringLiteral("props")).toArray();
    QVERIFY(animated.contains(QStringLiteral("proc.speed")));
    QVERIFY(animated.contains(QStringLiteral("proc.tint.r")));

    // Undo takes the second key back out.
    QVERIFY(call("undo").value(QStringLiteral("ok")).toBool());
    QVERIFY(call("undo").value(QStringLiteral("ok")).toBool());
    QCOMPARE(call("list_keyframes", {{QStringLiteral("clip"), clipId}, {QStringLiteral("prop"), QStringLiteral("proc.speed")}})
                 .value(QStringLiteral("keys")).toArray().size(), 1);
    QVERIFY(call("redo").value(QStringLiteral("ok")).toBool());
    QCOMPARE(call("list_keyframes", {{QStringLiteral("clip"), clipId}, {QStringLiteral("prop"), QStringLiteral("proc.speed")}})
                 .value(QStringLiteral("keys")).toArray().size(), 2);

    const QJsonObject clipEval = call("evaluate_procedural", {{QStringLiteral("clip"), clipId}, {QStringLiteral("t"), 1.0}});
    QVERIFY2(clipEval.value(QStringLiteral("ok")).toBool(), dump(clipEval));
    QCOMPARE(clipEval.value(QStringLiteral("stats")).toObject().value(QStringLiteral("instanceCount")).toInt(), 9);
    QCOMPARE(clipEval.value(QStringLiteral("id")).toString(), QStringLiteral("user.orbs"));
    QCOMPARE(call("evaluate_procedural", {{QStringLiteral("clip"), addTextClip(dispatcher)}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("type_mismatch"));

    // Delete refuses while a clip uses it.
    const QJsonObject inUse = call("delete_procedural", {{QStringLiteral("id"), QStringLiteral("user.orbs")}});
    QCOMPARE(inUse.value(QStringLiteral("error")).toString(), QStringLiteral("in_use"));
    QVERIFY(QFileInfo::exists(target));
    QCOMPARE(call("delete_procedural", {{QStringLiteral("id"), QStringLiteral("adjust.brightness")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    const QJsonObject deleted = call("delete_procedural", {{QStringLiteral("id"), QStringLiteral("user.orbs")}, {QStringLiteral("force"), true}});
    QVERIFY2(deleted.value(QStringLiteral("ok")).toBool(), dump(deleted));
    QVERIFY(!QFileInfo::exists(target));
    QVERIFY(!hasProcedural(QStringLiteral("user.orbs")));
}

void McpTest::effectPresetHousekeeping()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] {
        QFile::remove(drift::EffectStackStore::storePath());
        drift::EffectStackStore::instance().reload();
        QStandardPaths::setTestModeEnabled(false);
    });
    QFile::remove(drift::EffectStackStore::storePath());
    drift::EffectStackStore::instance().reload();

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *op, const QJsonObject &args) {
        return dispatcher.applyOne(QString::fromLatin1(op), args);
    };
    const QString clip = addTextClip(dispatcher);
    QVERIFY(call("add_effect", {{QStringLiteral("clip"), clip}, {QStringLiteral("effect"), QStringLiteral("adjust.brightness")}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(call("add_effect", {{QStringLiteral("clip"), clip}, {QStringLiteral("effect"), QStringLiteral("adjust.contrast")}}).value(QStringLiteral("ok")).toBool());

    const auto presetCount = [&](const QString &id, const char *key) {
        for (const QJsonValue &v : call("list_user_effect_presets", {}).value(QStringLiteral("presets")).toArray()) {
            if (v.toObject().value(QStringLiteral("id")).toString() == id)
                return v.toObject().value(QLatin1String(key)).toInt();
        }
        return -1;
    };

    const QJsonObject whole = call("save_effect_preset", {{QStringLiteral("clip"), clip}, {QStringLiteral("label"), QStringLiteral("Both")}});
    QVERIFY2(whole.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(whole).toJson()));
    QCOMPARE(presetCount(whole.value(QStringLiteral("id")).toString(), "effectCount"), 2);

    const QJsonObject one = call("save_effect_preset", {{QStringLiteral("clip"), clip}, {QStringLiteral("label"), QStringLiteral("Second")},
                                                        {QStringLiteral("effect_index"), 1}});
    QVERIFY2(one.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(one).toJson()));
    const QString presetId = one.value(QStringLiteral("id")).toString();
    QCOMPARE(presetCount(presetId, "effectCount"), 1);
    QCOMPARE(call("save_effect_preset", {{QStringLiteral("clip"), clip}, {QStringLiteral("label"), QStringLiteral("x")},
                                         {QStringLiteral("effect_index"), 9}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(call("save_effect_preset", {{QStringLiteral("clip"), clip}, {QStringLiteral("label"), QStringLiteral("x")},
                                         {QStringLiteral("effect_index"), 0}, {QStringLiteral("audio"), true}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    QVERIFY(call("rename_effect_preset", {{QStringLiteral("preset"), presetId}, {QStringLiteral("label"), QStringLiteral("Renamed")}}).value(QStringLiteral("ok")).toBool());
    bool renamed = false;
    for (const QJsonValue &v : call("list_user_effect_presets", {}).value(QStringLiteral("presets")).toArray())
        renamed = renamed || (v.toObject().value(QStringLiteral("id")).toString() == presetId
                              && v.toObject().value(QStringLiteral("label")).toString() == QLatin1String("Renamed"));
    QVERIFY(renamed);
    QCOMPARE(call("rename_effect_preset", {{QStringLiteral("preset"), QStringLiteral("nope")}, {QStringLiteral("label"), QStringLiteral("x")}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));

    QTemporaryDir dir;
    const QString file = dir.filePath(QStringLiteral("stack.json"));
    QVERIFY(call("export_effect_preset", {{QStringLiteral("preset"), presetId}, {QStringLiteral("path"), file}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(QFile::exists(file));
    QVERIFY(call("delete_effect_preset", {{QStringLiteral("preset"), presetId}}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(presetCount(presetId, "effectCount"), -1);
    QCOMPARE(call("delete_effect_preset", {{QStringLiteral("preset"), presetId}}).value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));

    QCOMPARE(call("import_effect_preset", {{QStringLiteral("path"), dir.filePath(QStringLiteral("none.json"))}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    const QJsonObject imported = call("import_effect_preset", {{QStringLiteral("path"), file}});
    QVERIFY2(imported.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(imported).toJson()));
    QCOMPARE(presetCount(imported.value(QStringLiteral("id")).toString(), "effectCount"), 1);
}

void McpTest::textResultRoundsNumbers()
{
    const QJsonObject payload{
        {QStringLiteral("ok"), true},
        {QStringLiteral("score"), 0.2154654667582434},
        {QStringLiteral("fps"), 29.97002997},
        {QStringLiteral("n"), 3},
        {QStringLiteral("list"), QJsonArray{1.23456, 2.0}},
        {QStringLiteral("nested"), QJsonObject{{QStringLiteral("pos"), 0.123456789}, {QStringLiteral("t"), 1.00049}}},
    };
    const QJsonObject result = drift::mcp::textResult(payload);
    const QString text = result.value(QStringLiteral("content")).toArray().at(0).toObject()
                             .value(QStringLiteral("text")).toString();
    QVERIFY(!text.contains(QStringLiteral("0.2154654667582434")));
    const QJsonObject parsed = QJsonDocument::fromJson(text.toUtf8()).object();
    QCOMPARE(parsed.value(QStringLiteral("score")).toDouble(), 0.215);
    QCOMPARE(parsed.value(QStringLiteral("fps")).toDouble(), 29.97003);
    QCOMPARE(parsed.value(QStringLiteral("n")).toInt(), 3);
    QCOMPARE(parsed.value(QStringLiteral("list")).toArray().at(0).toDouble(), 1.235);
    QCOMPARE(parsed.value(QStringLiteral("list")).toArray().at(1).toDouble(), 2.0);
    const QJsonObject nested = parsed.value(QStringLiteral("nested")).toObject();
    QCOMPARE(nested.value(QStringLiteral("pos")).toDouble(), 0.123457);
    QCOMPARE(nested.value(QStringLiteral("t")).toDouble(), 1.0);
    QCOMPARE(result.value(QStringLiteral("isError")).toBool(), false);
}

static QJsonObject inspectRow(drift::mcp::McpDispatcher &dispatcher, const QString &clip)
{
    return dispatcher.inspect({{QStringLiteral("clip"), clip}}).value(QStringLiteral("tracks")).toArray().at(0).toObject()
        .value(QStringLiteral("items")).toArray().at(0).toObject();
}

void McpTest::setClipCropFitsStraighten()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const auto addClip = [&](const QString &id, int width, int height) {
        drift::MediaAsset asset;
        asset.id = id + QStringLiteral("-asset");
        asset.kind = drift::MediaKind::Video;
        asset.path = QStringLiteral("/nonexistent/") + id + QStringLiteral(".mp4");
        asset.width = width;
        asset.height = height;
        state.project()->addAsset(asset);
        drift::Clip clip;
        clip.id = id;
        clip.type = drift::ClipType::Video;
        clip.assetId = asset.id;
        clip.path = asset.path;
        clip.timelineDuration = drift::secondsToUs(5.0);
        clip.srcOut = drift::secondsToUs(5.0);
        return clip;
    };
    drift::Track track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    track.clips.append(addClip(QStringLiteral("fit-clip"), 1920, 1080));
    track.clips.append(addClip(QStringLiteral("nosize-clip"), 0, 0));
    state.project()->tracks().clear();
    state.project()->tracks().append(track);
    const QJsonObject clipRef{{QStringLiteral("clip"), QStringLiteral("fit-clip")}};
    const auto cropOf = [](const QJsonObject &r) { return r.value(QStringLiteral("crop")).toObject(); };
    const auto num = [](const QJsonObject &c, const char *k) { return c.value(QLatin1String(k)).toDouble(); };
    const auto call = [&](QJsonObject args) {
        const QJsonObject r = dispatcher.applyOne(QStringLiteral("set_clip_crop"), args);
        [&] { QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact))); }();
        return r;
    };

    QJsonObject turn = clipRef;
    turn.insert(QStringLiteral("angle"), 5);
    const QJsonObject fitted = call(turn);
    QVERIFY(cropOf(fitted).value(QStringLiteral("covered")).toBool());
    QVERIFY(num(cropOf(fitted), "w") < 1.0);
    QCOMPARE(num(cropOf(fitted), "w"), num(cropOf(fitted), "h"));
    QVERIFY(qAbs(num(cropOf(fitted), "x") + num(cropOf(fitted), "w") / 2 - 0.5) < 1e-9);
    QVERIFY(qAbs(num(cropOf(fitted), "y") + num(cropOf(fitted), "h") / 2 - 0.5) < 1e-9);
    const QJsonObject got = dispatcher.applyOne(QStringLiteral("get_clip_crop"), clipRef);
    QVERIFY(cropOf(got).value(QStringLiteral("covered")).toBool());

    // One undo step restores box and angle together.
    state.undo();
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).sourceFrame, QRectF(0, 0, 1, 1));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).sourceFrameAngle, 0.0);

    // fit:false keeps the box and leaves transparent corners.
    QJsonObject off = turn;
    off.insert(QStringLiteral("fit"), false);
    const QJsonObject kept = call(off);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).sourceFrame, QRectF(0, 0, 1, 1));
    QVERIFY(!cropOf(kept).value(QStringLiteral("covered")).toBool());

    // An explicit window wins; fit:true fits it.
    QJsonObject full = turn;
    full.insert(QStringLiteral("x"), 0);
    full.insert(QStringLiteral("y"), 0);
    full.insert(QStringLiteral("w"), 1);
    full.insert(QStringLiteral("h"), 1);
    const QJsonObject explicitBox = call(full);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).sourceFrame, QRectF(0, 0, 1, 1));
    QVERIFY(!cropOf(explicitBox).value(QStringLiteral("covered")).toBool());
    full.insert(QStringLiteral("fit"), true);
    const QJsonObject explicitFit = call(full);
    QVERIFY(cropOf(explicitFit).value(QStringLiteral("covered")).toBool());
    QVERIFY(num(cropOf(explicitFit), "w") < 1.0);

    // A null box field is not an explicit box: the angle alone still fits.
    {
        QJsonObject withNull = turn;
        withNull.insert(QStringLiteral("x"), QJsonValue::Null);
        const QJsonObject r = call(withNull);
        QVERIFY(cropOf(r).value(QStringLiteral("covered")).toBool());
        QVERIFY(num(cropOf(r), "w") < 1.0);
    }

    // fit:null counts as absent, like a null box field: the angle alone still fits.
    {
        QJsonObject nullFit = turn;
        nullFit.insert(QStringLiteral("fit"), QJsonValue::Null);
        const QJsonObject r = call(nullFit);
        QVERIFY(cropOf(r).value(QStringLiteral("covered")).toBool());
        QVERIFY(num(cropOf(r), "w") < 1.0);
    }

    // A quarter-turned clip fits against the displayed (swapped) size.
    {
        QJsonObject orient{{QStringLiteral("clip"), QStringLiteral("fit-clip")}, {QStringLiteral("degrees"), 90}};
        QVERIFY(dispatcher.applyOne(QStringLiteral("set_clip_orientation"), orient).value(QStringLiteral("ok")).toBool());
        QJsonObject strip = turn;
        strip.insert(QStringLiteral("angle"), 10);
        strip.insert(QStringLiteral("x"), 0);
        strip.insert(QStringLiteral("y"), 0.35);
        strip.insert(QStringLiteral("w"), 1);
        strip.insert(QStringLiteral("h"), 0.3);
        strip.insert(QStringLiteral("fit"), true);
        const QJsonObject r = call(strip);
        QVERIFY(cropOf(r).value(QStringLiteral("covered")).toBool());
        QVERIFY(qAbs(num(cropOf(r), "w") - 0.93) < 0.02);
        orient.insert(QStringLiteral("degrees"), 0);
        dispatcher.applyOne(QStringLiteral("set_clip_orientation"), orient);
    }

    // reset ignores fit.
    QJsonObject reset = clipRef;
    reset.insert(QStringLiteral("reset"), true);
    reset.insert(QStringLiteral("fit"), true);
    call(reset);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).sourceFrame, QRectF(0, 0, 1, 1));

    // Unknown source size: the angle is set, the box is not fitted, and a warning says so.
    QJsonObject unknown{{QStringLiteral("clip"), QStringLiteral("nosize-clip")}, {QStringLiteral("angle"), 5}};
    const QJsonObject noSize = call(unknown);
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).sourceFrame, QRectF(0, 0, 1, 1));
    QCOMPARE(state.project()->tracks().at(0).clips.at(1).sourceFrameAngle, 5.0);
    QVERIFY(noSize.contains(QStringLiteral("warning")));
    QVERIFY(!cropOf(noSize).contains(QStringLiteral("covered")));
}

void McpTest::clipCropRoundTrip()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    drift::MediaAsset asset;
    asset.id = QStringLiteral("crop-asset");
    asset.kind = drift::MediaKind::Video;
    asset.path = QStringLiteral("/nonexistent/crop.mp4");
    asset.width = 1920;
    asset.height = 1080;
    state.project()->addAsset(asset);

    drift::Track track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    drift::Clip video;
    video.id = QStringLiteral("crop-clip");
    video.type = drift::ClipType::Video;
    video.assetId = asset.id;
    video.path = asset.path;
    video.timelineDuration = drift::secondsToUs(5.0);
    video.srcOut = drift::secondsToUs(5.0);
    track.clips.append(video);
    state.project()->tracks().clear();
    state.project()->tracks().append(track);
    const QJsonObject clipRef{{QStringLiteral("clip"), video.id}};

    const QJsonObject initial = dispatcher.applyOne(QStringLiteral("get_clip_crop"), clipRef);
    QVERIFY2(initial.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(initial).toJson(QJsonDocument::Compact)));
    QVERIFY(!initial.value(QStringLiteral("crop")).toObject().value(QStringLiteral("cropped")).toBool());
    QCOMPARE(initial.value(QStringLiteral("crop")).toObject().value(QStringLiteral("w")).toDouble(), 1.0);
    QCOMPARE(initial.value(QStringLiteral("crop")).toObject().value(QStringLiteral("sourceWidth")).toInt(), 1920);

    QJsonObject pixels = clipRef;
    pixels.insert(QStringLiteral("units"), QStringLiteral("pixels"));
    pixels.insert(QStringLiteral("x"), 480);
    pixels.insert(QStringLiteral("y"), 270);
    pixels.insert(QStringLiteral("w"), 960);
    pixels.insert(QStringLiteral("h"), 540);
    const QJsonObject set = dispatcher.applyOne(QStringLiteral("set_clip_crop"), pixels);
    QVERIFY2(set.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(set).toJson(QJsonDocument::Compact)));
    QVERIFY(set.value(QStringLiteral("crop")).toObject().value(QStringLiteral("cropped")).toBool());
    QCOMPARE(set.value(QStringLiteral("crop")).toObject().value(QStringLiteral("x")).toDouble(), 0.25);
    QCOMPARE(set.value(QStringLiteral("crop")).toObject().value(QStringLiteral("h")).toDouble(), 0.5);
    QCOMPARE(set.value(QStringLiteral("crop")).toObject().value(QStringLiteral("pixels")).toObject().value(QStringLiteral("width")).toInt(), 960);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).sourceFrame, QRectF(0.25, 0.25, 0.5, 0.5));
    QCOMPARE(inspectRow(dispatcher, video.id).value(QStringLiteral("crop")).toArray().size(), 4);

    // Omitted fields keep their value; the window stays inside the source.
    QJsonObject nudge = clipRef;
    nudge.insert(QStringLiteral("x"), 0.9);
    const QJsonObject nudged = dispatcher.applyOne(QStringLiteral("set_clip_crop"), nudge);
    QVERIFY(nudged.value(QStringLiteral("ok")).toBool());
    QCOMPARE(nudged.value(QStringLiteral("crop")).toObject().value(QStringLiteral("x")).toDouble(), 0.5);
    QCOMPARE(nudged.value(QStringLiteral("crop")).toObject().value(QStringLiteral("w")).toDouble(), 0.5);

    // Straighten: set, kept when a later call omits it, saved with the project, cleared by reset.
    QJsonObject level = clipRef;
    level.insert(QStringLiteral("angle"), -3.5);
    const QJsonObject levelled = dispatcher.applyOne(QStringLiteral("set_clip_crop"), level);
    QVERIFY2(levelled.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(levelled).toJson(QJsonDocument::Compact)));
    QCOMPARE(levelled.value(QStringLiteral("crop")).toObject().value(QStringLiteral("angle")).toDouble(), -3.5);
    {
        // A bare angle refits the window: still covered, same pixel aspect, never larger.
        const QJsonObject c = levelled.value(QStringLiteral("crop")).toObject();
        QVERIFY(c.value(QStringLiteral("covered")).toBool());
        QVERIFY(c.value(QStringLiteral("w")).toDouble() <= 0.5);
        QCOMPARE(c.value(QStringLiteral("w")).toDouble() / c.value(QStringLiteral("h")).toDouble(), 1.0);
    }
    QJsonObject widen = clipRef;
    widen.insert(QStringLiteral("x"), 0.0);
    const QJsonObject widened = dispatcher.applyOne(QStringLiteral("set_clip_crop"), widen);
    QCOMPARE(widened.value(QStringLiteral("crop")).toObject().value(QStringLiteral("angle")).toDouble(), -3.5);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).sourceFrameAngle, -3.5);
    QCOMPARE(inspectRow(dispatcher, video.id).value(QStringLiteral("cropAngle")).toDouble(), -3.5);
    {
        const drift::Project reloaded = drift::Project::fromJson(state.project()->toJson()).value();
        QCOMPARE(reloaded.tracks().at(0).clips.at(0).sourceFrameAngle, -3.5);
    }

    QJsonObject bad = clipRef;
    bad.insert(QStringLiteral("w"), 0);
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_clip_crop"), bad).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    QJsonObject reset = clipRef;
    reset.insert(QStringLiteral("reset"), true);
    const QJsonObject cleared = dispatcher.applyOne(QStringLiteral("set_clip_crop"), reset);
    QVERIFY(cleared.value(QStringLiteral("ok")).toBool());
    QVERIFY(!cleared.value(QStringLiteral("crop")).toObject().value(QStringLiteral("cropped")).toBool());
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).sourceFrameAngle, 0.0);
    QVERIFY(!inspectRow(dispatcher, video.id).contains(QStringLiteral("crop")));
    QVERIFY(!inspectRow(dispatcher, video.id).contains(QStringLiteral("cropAngle")));
    QVERIFY(!inspectRow(dispatcher, video.id).contains(QStringLiteral("sourceFrameAngle")));

    // Pixels follow the clip's own orientation correction, not the bin asset's.
    state.project()->tracks()[0].clips[0].rotationCorrection = 90;
    const QJsonObject turned = dispatcher.applyOne(QStringLiteral("get_clip_crop"), clipRef)
                                   .value(QStringLiteral("crop")).toObject();
    QCOMPARE(turned.value(QStringLiteral("sourceWidth")).toInt(), 1080);
    QCOMPARE(turned.value(QStringLiteral("sourceHeight")).toInt(), 1920);

    // The clip's frame follows that orientation too: a portrait 1080x1920 view fitted to a 1920x1080
    // canvas is 607.5x1080; cropping it to half height makes it twice as wide, not half as tall.
    state.project()->setResolution(1920, 1080);
    drift::Clip &turnedClip = state.project()->tracks()[0].clips[0];
    turnedClip.frameW = 607.5;
    turnedClip.frameH = 1080.0;
    QJsonObject halfHeight = clipRef;
    halfHeight.insert(QStringLiteral("h"), 0.5);
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_clip_crop"), halfHeight).value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.clipAt(0, 0).frameW, 1215.0);
    QCOMPARE(state.clipAt(0, 0).frameH, 1080.0);
    QVERIFY(drift::mcp::isReadOnlyOp(QStringLiteral("get_clip_crop")));
    QVERIFY(!drift::mcp::isReadOnlyOp(QStringLiteral("set_clip_crop")));

    const QString text = addTextClip(dispatcher);
    QCOMPARE(dispatcher.applyOne(QStringLiteral("get_clip_crop"), {{QStringLiteral("clip"), text}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("type_mismatch"));
}

void McpTest::setTransformIgnoreCamera()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = addTextClip(dispatcher);
    QVERIFY(!clip.isEmpty());
    const auto flag = [&]() {
        const QPair<int, int> loc = state.mcp()->locateClip(clip);
        return state.project()->tracks().at(loc.first).clips.at(loc.second).ignoreCamera;
    };

    // A flat clip can ignore the camera; off by default and unreported.
    QVERIFY(!flag());
    const QJsonObject on = dispatcher.applyOne(
        QStringLiteral("set_transform"), {{QStringLiteral("clip"), clip}, {QStringLiteral("ignore_camera"), true}});
    QVERIFY2(on.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(on).toJson(QJsonDocument::Compact)));
    QVERIFY(on.value(QStringLiteral("ignore_camera")).toBool());
    QVERIFY(!on.value(QStringLiteral("layer3d")).toBool());
    QVERIFY(flag());
    const QPair<int, int> loc = state.mcp()->locateClip(clip);
    QVERIFY(state.clipAt(loc.first, loc.second).ignoreCamera);
    const QJsonObject detail = dispatcher.inspect({{QStringLiteral("clips"), true}, {QStringLiteral("detail"), true}});
    QVERIFY2(QJsonDocument(detail).toJson(QJsonDocument::Compact).contains("\"ignoreCamera\":true"),
             qPrintable(QJsonDocument(detail).toJson(QJsonDocument::Compact)));

    // Same value again changes nothing, so there is nothing to refuse or undo.
    const qsizetype depth = state.undoHistory().size();
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_transform"), {{QStringLiteral("clip"), clip}, {QStringLiteral("ignore_camera"), true}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.undoHistory().size(), depth);

    state.undo();
    QVERIFY(!flag());
    state.redo();
    QVERIFY(flag());

    const QJsonObject off = dispatcher.applyOne(
        QStringLiteral("set_transform"), {{QStringLiteral("clip"), clip}, {QStringLiteral("ignore_camera"), false}});
    QVERIFY(off.value(QStringLiteral("ok")).toBool());
    QVERIFY(!off.contains(QStringLiteral("ignore_camera")));
    QVERIFY(!flag());

    // The setter is one undo step and refuses nothing a visual clip has.
    state.setClipIgnoreCamera(loc.first, loc.second, true);
    QVERIFY(flag());
    state.undo();
    QVERIFY(!flag());

    // Adjustment clips draw no pixels of their own, camera clips included.
    const QJsonObject camera = dispatcher.applyOne(QStringLiteral("add_camera"), {});
    QVERIFY(camera.value(QStringLiteral("ok")).toBool());
    const QJsonObject refused = dispatcher.applyOne(
        QStringLiteral("set_transform"),
        {{QStringLiteral("clip"), camera.value(QStringLiteral("clip")).toString()}, {QStringLiteral("ignore_camera"), true}});
    QVERIFY(!refused.value(QStringLiteral("ok")).toBool());
    QVERIFY(QJsonDocument(refused).toJson(QJsonDocument::Compact).contains("ignore_camera is not available"));
}

void McpTest::setTransformLayer3dOnAlways3dClips()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = addTextClip(dispatcher);
    QVERIFY(!clip.isEmpty());
    const QPair<int, int> loc = state.mcp()->locateClip(clip);
    // Stands in for a procedural clip: the refusal depends only on the clip type.
    state.project()->tracks()[loc.first].clips[loc.second].type = drift::ClipType::Procedural;
    state.project()->tracks()[loc.first].clips[loc.second].layer3d = true;
    const auto &stored = state.project()->tracks().at(loc.first).clips.at(loc.second);

    const QJsonObject rejected = dispatcher.applyOne(
        QStringLiteral("set_transform"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("layer3d"), false}, {QStringLiteral("ignore_camera"), true}});
    QVERIFY(!rejected.value(QStringLiteral("ok")).toBool());
    QVERIFY2(QJsonDocument(rejected).toJson(QJsonDocument::Compact).contains("model and procedural clips are always 3D layers"),
             qPrintable(QJsonDocument(rejected).toJson(QJsonDocument::Compact)));
    QVERIFY(!stored.ignoreCamera);
    QVERIFY(stored.layer3d);

    const qsizetype depth = state.undoHistory().size();
    const QJsonObject noop = dispatcher.applyOne(
        QStringLiteral("set_transform"), {{QStringLiteral("clip"), clip}, {QStringLiteral("layer3d"), true}});
    QVERIFY2(noop.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(noop).toJson(QJsonDocument::Compact)));
    QCOMPARE(state.undoHistory().size(), depth);
}

void McpTest::setTransformWrites3dPose()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = addTextClip(dispatcher);
    QVERIFY(!clip.isEmpty());

    const QJsonObject r = dispatcher.applyOne(
        QStringLiteral("set_transform"), {{QStringLiteral("clip"), clip}, {QStringLiteral("rotationY"), -30.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    // Writing a 3D value makes the clip a 3D layer, or the write would render nothing.
    QVERIFY(r.value(QStringLiteral("layer3d")).toBool());
    QCOMPARE(r.value(QStringLiteral("rotationY")).toDouble(), -30.0);
    QCOMPARE(r.value(QStringLiteral("z")).toDouble(), 0.0);
    QCOMPARE(r.value(QStringLiteral("perspective")).toDouble(), drift::defaultClipPerspective(state.project()->height()));

    const QPair<int, int> loc = state.mcp()->locateClip(clip);
    drift::PreviewBox box;
    for (const drift::PreviewBox &m : state.preview()->clipsAtPlayhead()) {
        if (m.track == loc.first && m.clip == loc.second)
            box = m;
    }
    QCOMPARE(box.rotationY, -30.0);

    // Hit-testing goes through the projection (a negative Y rotation swings the right edge away): the flat box's own edge is outside the tilted quad.
    const double cx = box.x + box.width / 2;
    const double cy = box.y + box.height / 2;
    QCOMPARE(state.preview()->clipAtCanvasPoint(cx, cy).clip, loc.second);
    const double flatRight = box.x + box.width - 1;
    QCOMPARE(state.preview()->clipAtCanvasPoint(flatRight, cy).track, -1);

    // depth_occlude: off by default, on for a 3D layer, refused for a flat one.
    QVERIFY(!r.contains(QStringLiteral("depth_occlude")));
    const QJsonObject occl = dispatcher.applyOne(
        QStringLiteral("set_transform"), {{QStringLiteral("clip"), clip}, {QStringLiteral("depth_occlude"), true}});
    QVERIFY2(occl.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(occl).toJson(QJsonDocument::Compact)));
    QVERIFY(occl.value(QStringLiteral("depth_occlude")).toBool());
    QVERIFY(state.project()->tracks().at(state.mcp()->locateClip(clip).first).clips
                .at(state.mcp()->locateClip(clip).second).depthOcclude);
    state.undo();
    QVERIFY(!state.project()->tracks().at(state.mcp()->locateClip(clip).first).clips
                 .at(state.mcp()->locateClip(clip).second).depthOcclude);
    const QJsonObject flatOccl = dispatcher.applyOne(
        QStringLiteral("set_transform"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("layer3d"), false}, {QStringLiteral("depth_occlude"), true}});
    QVERIFY(!flatOccl.value(QStringLiteral("ok")).toBool());

    // The anchor point is the pivot: unset until written, then reported with the other 3D fields.
    QVERIFY(!r.contains(QStringLiteral("anchorX")));
    const QJsonObject anchored = dispatcher.applyOne(
        QStringLiteral("set_transform"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("anchorX"), 12.0}, {QStringLiteral("anchorY"), 34.0},
         {QStringLiteral("anchorZ"), -5.0}});
    QVERIFY2(anchored.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(anchored).toJson(QJsonDocument::Compact)));
    QCOMPARE(anchored.value(QStringLiteral("anchorX")).toDouble(), 12.0);
    QCOMPARE(anchored.value(QStringLiteral("anchorY")).toDouble(), 34.0);
    QCOMPARE(anchored.value(QStringLiteral("anchorZ")).toDouble(), -5.0);
    QCOMPARE(state.propertyValueAt(loc.first, loc.second, QStringLiteral("anchorX"), 0.0, 0.0), 12.0);
    state.undo();
    QVERIFY(state.clipAt(loc.first, loc.second).keyframes.anchorX.points.isEmpty());
    state.redo();

    const QJsonObject pushed = dispatcher.applyOne(
        QStringLiteral("set_transform"), {{QStringLiteral("clip"), clip}, {QStringLiteral("z"), 500.0}});
    QCOMPARE(pushed.value(QStringLiteral("z")).toDouble(), 500.0);

    // Switching 3D off flattens the clip: the pose goes back to zero.
    const QJsonObject flat = dispatcher.applyOne(
        QStringLiteral("set_transform"), {{QStringLiteral("clip"), clip}, {QStringLiteral("layer3d"), false}});
    QVERIFY(flat.value(QStringLiteral("ok")).toBool());
    QVERIFY(!flat.contains(QStringLiteral("rotationY")));
    QVERIFY(state.preview()->clipAtCanvasPoint(flatRight, cy).track >= 0);
    QCOMPARE(state.propertyValueAt(loc.first, loc.second, QStringLiteral("rotationY"), 0.0, 0.0), 0.0);
    QCOMPARE(state.propertyValueAt(loc.first, loc.second, QStringLiteral("z"), 0.0, 0.0), 0.0);

    // The inspector switch: on with nothing set yet, off clears what was set since.
    state.setClipLayer3d(loc.first, loc.second, true);
    QVERIFY(state.clipAt(loc.first, loc.second).layer3d);
    state.setClipKeyframe(loc.first, loc.second, QStringLiteral("rotationX"), 0.0, 20.0);
    state.setClipLayer3d(loc.first, loc.second, false);
    QVERIFY(!state.clipAt(loc.first, loc.second).layer3d);
    QCOMPARE(state.propertyValueAt(loc.first, loc.second, QStringLiteral("rotationX"), 0.0, 0.0), 0.0);
    state.undo();
    QCOMPARE(state.propertyValueAt(loc.first, loc.second, QStringLiteral("rotationX"), 0.0, 0.0), 20.0);

    // A quarter turn on the gizmo's screen-plane ring writes the spin to the clip.
    box.rotationY = 0.0;
    box.z = 0.0;
    state.preview()->setGizmoTool(QStringLiteral("rotate"));
    state.preview()->setGizmoOrientation(QStringLiteral("global"));
    const drift::GizmoGeometryView rings = state.preview()->gizmoGeometry(box, 1.0, 1.0);
    const QPointF origin = rings.origin;
    QPointF ringStart;
    for (const drift::GizmoHandleView &handle : rings.handles) {
        if (handle.id == QLatin1String("z"))
            ringStart = handle.front.first().points.first();
    }
    const double radius = QLineF(origin, ringStart).length();
    QVERIFY(radius > 10);
    state.previewSetClipKeyframe(loc.first, loc.second, QStringLiteral("rotationY"), 0.0, 0.0);
    drift::GizmoDragOptions snap;
    snap.snap = true;
    const drift::PreviewBox turned = state.preview()->applyGizmoDrag(box, QStringLiteral("z"), origin.x() + radius,
                                                                     origin.y(), origin.x(), origin.y() + radius,
                                                                     snap, 1.0);
    state.commitPreviewDrag();
    QCOMPARE(turned.rotation, 90.0);
    QCOMPARE(state.propertyValueAt(loc.first, loc.second, QStringLiteral("rotation"), 0.0, 0.0), 90.0);

    const QJsonObject reset = dispatcher.applyOne(QStringLiteral("reset_transform"), {{QStringLiteral("clip"), clip}});
    QVERIFY(reset.value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.propertyValueAt(loc.first, loc.second, QStringLiteral("rotationY"), 0.0, 0.0), 0.0);
    QCOMPARE(state.propertyValueAt(loc.first, loc.second, QStringLiteral("perspective"), 0.0, 0.0),
             drift::defaultClipPerspective(state.project()->height()));
}

void McpTest::validateRejectsWrongType()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = addTextClip(dispatcher);
    QVERIFY(!clip.isEmpty());

    const QJsonObject wrong = dispatcher.applyOne(
        QStringLiteral("set_transform"), {{QStringLiteral("clip"), clip}, {QStringLiteral("positionX"), QStringLiteral("abc")}});
    QCOMPARE(wrong.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(wrong.value(QStringLiteral("detail")).toString(),
             QStringLiteral("bad value for \"positionX\" (parse_number_failure); expected number"));

    // Numeric strings are not coerced.
    const QJsonObject strict = dispatcher.applyOne(
        QStringLiteral("set_transform"), {{QStringLiteral("clip"), clip}, {QStringLiteral("positionX"), QStringLiteral("10")}});
    QCOMPARE(strict.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    const QJsonObject missing = dispatcher.applyOne(
        QStringLiteral("set_volume"), {{QStringLiteral("clip"), clip}, {QStringLiteral("volume"), 0.5}});
    QCOMPARE(missing.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(missing.value(QStringLiteral("detail")).toString(),
             QStringLiteral("unknown key \"volume\"; set_volume takes at, clip, index, track, value"));

    const QJsonObject notAnArray = dispatcher.applyOne(
        QStringLiteral("import_media"), {{QStringLiteral("paths"), QStringLiteral("/tmp/x.mp4")}});
    QCOMPARE(notAnArray.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    // Nothing passed at all is a bad request, not a missing clip.
    const QJsonObject noRef = dispatcher.applyOne(QStringLiteral("reset_transform"), {});
    QCOMPARE(noRef.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(noRef.value(QStringLiteral("detail")).toString().contains(QStringLiteral("track+index")));
    const QJsonObject badId = dispatcher.applyOne(QStringLiteral("reset_transform"),
                                                  {{QStringLiteral("clip"), QStringLiteral("nope")}});
    QCOMPARE(badId.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QVERIFY(badId.value(QStringLiteral("detail")).toString().contains(QStringLiteral("clip nope not found")));
    const QJsonObject badIndex = dispatcher.applyOne(
        QStringLiteral("reset_transform"), {{QStringLiteral("track"), 7}, {QStringLiteral("index"), 3}});
    QCOMPARE(badIndex.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QCOMPARE(badIndex.value(QStringLiteral("detail")).toString(), QStringLiteral("no clip at track 7 index 3"));
}

void McpTest::registryOpsParseStrictly()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = addTextClip(dispatcher);
    const auto detailOf = [&](const QString &op, const QJsonObject &args) {
        const QJsonObject reply = dispatcher.applyOne(op, args);
        if (reply.value(QStringLiteral("error")).toString() != QLatin1String("bad_args"))
            return QStringLiteral("not bad_args: ") + QString::fromUtf8(QJsonDocument(reply).toJson(QJsonDocument::Compact));
        return reply.value(QStringLiteral("detail")).toString();
    };

    // The schema is Glaze's: non-optional members are required, optional ones are not.
    const QJsonObject schema = drift::mcp::opInputSchema(QStringLiteral("set_duration"));
    QCOMPARE(schema.value(QStringLiteral("required")).toArray(), QJsonArray{QStringLiteral("duration")});
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(true), false);
    const QJsonObject format = drift::mcp::opInputSchema(QStringLiteral("export_chapters"))
                                   .value(QStringLiteral("properties")).toObject()
                                   .value(QStringLiteral("format")).toObject();
    QCOMPARE(format.value(QStringLiteral("default")).toString(), QStringLiteral("txt"));
    QCOMPARE(format.value(QStringLiteral("type")).toString(), QStringLiteral("string"));
    QCOMPARE(format.value(QStringLiteral("enum")).toArray(),
             (QJsonArray{QStringLiteral("txt"), QStringLiteral("csv"), QStringLiteral("json")}));
    // Compacted: no $defs, $ref or anyOf-with-null, and no C++ type ranges.
    QVERIFY(!schema.contains(QStringLiteral("$defs")));
    const QJsonObject track = schema.value(QStringLiteral("properties")).toObject().value(QStringLiteral("track")).toObject();
    QCOMPARE(track.value(QStringLiteral("type")).toString(), QStringLiteral("integer"));
    QVERIFY(!track.contains(QStringLiteral("anyOf")) && !track.contains(QStringLiteral("maximum")));

    QCOMPARE(detailOf(QStringLiteral("set_duration"), {{QStringLiteral("clip"), clip}}),
             QStringLiteral("missing required key \"duration\""));
    QCOMPARE(detailOf(QStringLiteral("set_duration"),
                      {{QStringLiteral("clip"), clip}, {QStringLiteral("duration"), 2.0}, {QStringLiteral("bogus"), 1}}),
             QStringLiteral("unknown key \"bogus\"; set_duration takes clip, duration, index, track"));
    // No numeric-string leniency.
    QCOMPARE(detailOf(QStringLiteral("set_duration"), {{QStringLiteral("clip"), clip}, {QStringLiteral("duration"), QStringLiteral("2")}}),
             QStringLiteral("bad value for \"duration\" (parse_number_failure); expected number"));
    QCOMPARE(detailOf(QStringLiteral("set_duration"), {{QStringLiteral("track"), 0.5}, {QStringLiteral("duration"), 2.0}}),
             QStringLiteral("bad value for \"track\" (parse_number_failure); expected integer"));
    QCOMPARE(detailOf(QStringLiteral("export_chapters"), {{QStringLiteral("format"), QStringLiteral("TXT")}}),
             QStringLiteral("bad value for \"format\" (unexpected_enum); expected one of txt, csv, json"));

    // dry_run reports the same error without running anything.
    const QJsonObject dry = dispatcher.apply(
        {{QStringLiteral("dry_run"), true},
         {QStringLiteral("ops"), QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("set_duration")},
                                                        {QStringLiteral("args"), QJsonObject{{QStringLiteral("clip"), clip}}}}}}});
    QCOMPARE(dry.value(QStringLiteral("error")).toString(), QStringLiteral("dry_run_failed"));
    QCOMPARE(dry.value(QStringLiteral("problems")).toArray().first().toObject().value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    const QJsonObject done = dispatcher.applyOne(QStringLiteral("set_duration"),
                                                 {{QStringLiteral("clip"), clip}, {QStringLiteral("duration"), 2}});
    QVERIFY2(done.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(done).toJson(QJsonDocument::Compact)));
    QCOMPARE(done.value(QStringLiteral("dur")).toDouble(), 2.0);
}

void McpTest::validateEnumAndRange()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = addTextClip(dispatcher);

    const QJsonObject badEnum = dispatcher.applyOne(QStringLiteral("list_scenes"),
                                                    {{QStringLiteral("sort"), QStringLiteral("weird")}});
    QCOMPARE(badEnum.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(badEnum.value(QStringLiteral("detail")).toString(),
             QStringLiteral("bad value for \"sort\" (unexpected_enum); expected one of time, score"));

    // Enum names are case-sensitive.
    const QJsonObject upper = dispatcher.applyOne(QStringLiteral("list_scenes"),
                                                  {{QStringLiteral("sort"), QStringLiteral("SCORE")}});
    QCOMPARE(upper.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    const QJsonObject tooLoud = dispatcher.applyOne(
        QStringLiteral("set_volume"), {{QStringLiteral("clip"), clip}, {QStringLiteral("value"), 3.0}});
    QCOMPARE(tooLoud.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(tooLoud.value(QStringLiteral("detail")).toString(), QStringLiteral("value must be 0..2"));

    const QJsonObject huge = dispatcher.applyOne(
        QStringLiteral("get_waveform"), {{QStringLiteral("clip"), clip}, {QStringLiteral("buckets"), 99999999}});
    QCOMPARE(huge.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(huge.value(QStringLiteral("detail")).toString().contains(QStringLiteral("1..4096")));

    // Unknown keys are rejected, naming the key.
    const QJsonObject extra = dispatcher.applyOne(
        QStringLiteral("set_transform"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("opacity"), 0.5}, {QStringLiteral("bogus"), 1}});
    QCOMPARE(extra.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(extra.value(QStringLiteral("detail")).toString().contains(QStringLiteral("bogus")));

    // Nested schemas are checked too.
    const QJsonObject badMask = dispatcher.applyOne(
        QStringLiteral("set_mask"),
        {{QStringLiteral("clip"), clip},
         {QStringLiteral("mask"), QJsonObject{{QStringLiteral("shape"), QStringLiteral("ellipse")},
                                              {QStringLiteral("x"), 5}}}});
    QCOMPARE(badMask.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(badMask.value(QStringLiteral("detail")).toString(), QStringLiteral("mask.x must be 0..1"));

    // split_clip names the clip range it was aiming at.
    const QJsonObject outside = dispatcher.applyOne(
        QStringLiteral("split_clip"), {{QStringLiteral("clip"), clip}, {QStringLiteral("at"), 500.0}});
    QCOMPARE(outside.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY2(outside.value(QStringLiteral("detail")).toString().startsWith(QStringLiteral("at=500 is outside clip [0, ")),
             qPrintable(outside.value(QStringLiteral("detail")).toString()));
}

// set_transform moves a lone key rather than minting a second one, so a static clip stays static;
// only an animated property, or auto-key, gets a key at the playhead.
void McpTest::setTransformKeysOnlyAnimatedOrAutoKeyed()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto clip = [&state]() -> const drift::Clip & { return state.project()->tracks().at(0).clips.at(0); };
    const auto setX = [&](double x) {
        const QJsonObject r = dispatcher.applyOne(
            QStringLiteral("set_transform"),
            {{QStringLiteral("track"), 0}, {QStringLiteral("index"), 0}, {QStringLiteral("positionX"), x}});
        QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    };

    state.setAutoKeyEnabled(false);
    state.setPlayheadSeconds(2.0);
    setX(100.0);
    QCOMPARE(clip().positionX.keyframes().size(), 1);
    QCOMPARE(clip().positionX.evaluateAt(0), 100.0);

    state.setAutoKeyEnabled(true);
    state.setPlayheadSeconds(3.0);
    setX(200.0);
    QCOMPARE(clip().positionX.keyframes().size(), 2);

    state.setAutoKeyEnabled(false);
    state.setPlayheadSeconds(1.0);
    setX(50.0);
    QCOMPARE(clip().positionX.keyframes().size(), 3);
    QCOMPARE(clip().positionX.evaluateAt(drift::secondsToUs(1.0) - clip().timelineStart), 50.0);
}

// The anchor model: scaling resizes about the anchor, so position stays and only the derived box moves.
void McpTest::setTransformScaleKeepsPosition()
{
    AssetLibrary library;
    AppController state(&library);
    state.setAutoKeyEnabled(false);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto set = [&](QJsonObject args) -> QJsonObject {
        args.insert(QStringLiteral("track"), 0);
        args.insert(QStringLiteral("index"), 0);
        const QJsonObject r = dispatcher.applyOne(QStringLiteral("set_transform"), args);
        if (!r.value(QStringLiteral("ok")).toBool())
            qWarning() << QJsonDocument(r).toJson(QJsonDocument::Compact);
        return r;
    };

    QJsonObject r = set({{QStringLiteral("positionX"), 300.0}, {QStringLiteral("positionY"), 200.0}});
    QCOMPARE(r.value(QStringLiteral("positionX")).toDouble(), 300.0);
    QCOMPARE(r.value(QStringLiteral("positionY")).toDouble(), 200.0);
    const double frameW = r.value(QStringLiteral("frameW")).toDouble();
    QVERIFY(frameW > 0.0);

    r = set({{QStringLiteral("scale"), 2.0}});
    QCOMPARE(r.value(QStringLiteral("positionX")).toDouble(), 300.0);
    QCOMPARE(r.value(QStringLiteral("positionY")).toDouble(), 200.0);
    QCOMPARE(r.value(QStringLiteral("scaleX")).toDouble(), 2.0);
    QCOMPARE(r.value(QStringLiteral("scaleY")).toDouble(), 2.0);
    QCOMPARE(r.value(QStringLiteral("frameW")).toDouble(), frameW);
    const QJsonObject box = r.value(QStringLiteral("box")).toObject();
    QCOMPARE(box.value(QStringLiteral("w")).toDouble(), frameW * 2.0);
    QCOMPARE(box.value(QStringLiteral("x")).toDouble() + box.value(QStringLiteral("w")).toDouble() / 2.0, 300.0);

    r = set({{QStringLiteral("scaleX"), 0.5}});
    QCOMPARE(r.value(QStringLiteral("scaleX")).toDouble(), 0.5);
    QCOMPARE(r.value(QStringLiteral("scaleY")).toDouble(), 2.0);
    QCOMPARE(r.value(QStringLiteral("positionX")).toDouble(), 300.0);
    QCOMPARE(r.value(QStringLiteral("positionY")).toDouble(), 200.0);

    const QJsonObject legacy = dispatcher.applyOne(QStringLiteral("set_transform"),
                                                   {{QStringLiteral("track"), 0}, {QStringLiteral("index"), 0},
                                                    {QStringLiteral("x"), 10.0}});
    QCOMPARE(legacy.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
}

void McpTest::transformLayerTools()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    state.project()->tracks().clear();
    for (const QString &name : {QStringLiteral("top"), QStringLiteral("bottom")}) {
        drift::Track track{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        drift::Clip clip;
        clip.id = name;
        clip.name = name;
        clip.type = drift::ClipType::Text;
        clip.timelineDuration = drift::secondsToUs(3.0);
        clip.srcOut = clip.timelineDuration;
        track.clips.append(clip);
        state.project()->tracks().append(track);
    }
    state.project()->ensureTrackIds();
    const auto dump = [](const QJsonObject &r) { return QJsonDocument(r).toJson(QJsonDocument::Compact); };
    const QString top = QStringLiteral("top");
    const QString bottom = QStringLiteral("bottom");
    const int trackCount = state.project()->tracks().size();

    QJsonObject r = dispatcher.applyOne(QStringLiteral("make_transform_layer"),
                                        {{QStringLiteral("clips"), QJsonArray{top, bottom}},
                                         {QStringLiteral("name"), QStringLiteral("Group")}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), dump(r).constData());
    QCOMPARE(r.value(QStringLiteral("track")).toInt(), 0);
    QCOMPARE(r.value(QStringLiteral("span")).toObject().value(QStringLiteral("covers")).toArray(),
             (QJsonArray{1, 2}));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).name, QStringLiteral("Group"));
    const QString layerClip = r.value(QStringLiteral("clip")).toString();
    // A fresh transform clip has no scale keys; its box is the canvas it fills, not 0x0.
    const QVariantMap compact = state.mcp()->compactClip(0, 0, true);
    const QVariantMap compactBox = compact.value(QStringLiteral("box")).toMap();
    QCOMPARE(compactBox.value(QStringLiteral("w")).toDouble(), double(state.project()->width()));
    QCOMPARE(compactBox.value(QStringLiteral("h")).toDouble(), double(state.project()->height()));

    // Moving the layer reports what it parents; a child's own set_transform says it is parented.
    r = dispatcher.applyOne(QStringLiteral("set_transform"),
                            {{QStringLiteral("clip"), layerClip}, {QStringLiteral("positionX"), 100.0},
                             {QStringLiteral("scaleX"), 0.5}, {QStringLiteral("scaleY"), 0.5}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), dump(r).constData());
    r = dispatcher.applyOne(QStringLiteral("set_transform"),
                            {{QStringLiteral("clip"), top}, {QStringLiteral("opacity"), 0.5}});
    QCOMPARE(r.value(QStringLiteral("parented")).toArray(), QJsonArray{0});

    // inspect: the layer's scope and span, the covered tracks' parent, the clip's kind.
    const QJsonObject inspect = state.mcp()->inspect({true, false, false, false, -1, -1, QString(), {}, {}});
    const QJsonArray rows = inspect.value(QStringLiteral("tracks")).toArray();
    const QJsonObject layerRow = rows.at(0).toObject();
    QCOMPARE(layerRow.value(QStringLiteral("scope")).toString(), QStringLiteral("range"));
    QCOMPARE(layerRow.value(QStringLiteral("span_end")).toInt(), 2);
    QCOMPARE(layerRow.value(QStringLiteral("items")).toArray().at(0).toObject()
                 .value(QStringLiteral("adjustmentKind")).toString(),
             QStringLiteral("transform"));
    QCOMPARE(rows.at(2).toObject().value(QStringLiteral("transformedBy")).toArray(), QJsonArray{0});

    // Narrow the span, by index and by clip; a bad end names the valid ones.
    r = dispatcher.applyOne(QStringLiteral("set_transform_span"),
                            {{QStringLiteral("track"), 0}, {QStringLiteral("end"), 1}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), dump(r).constData());
    QCOMPARE(r.value(QStringLiteral("span")).toObject().value(QStringLiteral("covers")).toArray(), QJsonArray{1});
    r = dispatcher.applyOne(QStringLiteral("set_transform_span"),
                            {{QStringLiteral("track"), 0}, {QStringLiteral("end_clip"), bottom}});
    QCOMPARE(r.value(QStringLiteral("span")).toObject().value(QStringLiteral("end")).toInt(), 2);
    r = dispatcher.applyOne(QStringLiteral("set_transform_span"),
                            {{QStringLiteral("track"), 0}, {QStringLiteral("end"), 0}});
    QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(r.value(QStringLiteral("detail")).toString().contains(QStringLiteral("valid: [1, 2]")));

    // add_track transform, spanning to the track named (numbered before the add). Ending on "top"
    // would cut through the first layer's span, so that is refused; "bottom" nests it.
    r = dispatcher.applyOne(QStringLiteral("add_track"),
                            {{QStringLiteral("type"), QStringLiteral("transform")},
                             {QStringLiteral("span_end"), 1}});
    QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(state.project()->tracks().size(), trackCount + 1);
    r = dispatcher.applyOne(QStringLiteral("add_track"),
                            {{QStringLiteral("type"), QStringLiteral("transform")},
                             {QStringLiteral("span_end"), 2}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), dump(r).constData());
    QVERIFY(!r.value(QStringLiteral("clip")).toString().isEmpty());
    QCOMPARE(r.value(QStringLiteral("span")).toObject().value(QStringLiteral("covers")).toArray(),
             (QJsonArray{2, 3}));
    QCOMPARE(state.project()->tracks().size(), trackCount + 2);
}

// A standalone adjustment grades the canvas, which has no face landmarks or depth map, so these
// effects used to be accepted there and then do nothing.
void McpTest::faceAndDepthEffectsStayOffAdjustmentLayers()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    state.addAdjustmentClip(0.0, 2.0);
    const int adjustmentTrack = state.selectedTrack();
    QVERIFY(state.project()->tracks().at(adjustmentTrack).isAdjustment());
    drift::mcp::McpDispatcher dispatcher(&state);

    QJsonObject r = dispatcher.applyOne(QStringLiteral("add_effect"),
                                        {{QStringLiteral("track"), adjustmentTrack}, {QStringLiteral("index"), 0},
                                         {QStringLiteral("effect"), QStringLiteral("depth.fog")}});
    QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(r.value(QStringLiteral("detail")).toString().contains(QStringLiteral("clip")));
    r = dispatcher.applyOne(QStringLiteral("add_effect"),
                            {{QStringLiteral("track"), adjustmentTrack}, {QStringLiteral("index"), 0},
                             {QStringLiteral("effect"), QStringLiteral("adjust.contrast")}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());

    // On a clip it is still welcome, and a gap drop refuses it instead of making a dud layer.
    const int textTrack = adjustmentTrack == 0 ? 1 : 0;
    QVERIFY(state.effectFitsTrack(textTrack, QStringLiteral("depth.fog")));
    QVERIFY(!state.effectFitsTrack(-1, QStringLiteral("depth.fog")));
}

// These writes used to return ok whatever you sent them: a misspelt key was stored in the project
// as a stray parameter the renderer ignored, so a build could drift for an hour before anyone
// noticed a setting had never taken.
void McpTest::effectParamWritesRejectUnknownKeys()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject added = dispatcher.applyOne(
        QStringLiteral("add_effect"),
        {{QStringLiteral("track"), 0}, {QStringLiteral("index"), 0},
         {QStringLiteral("effect"), QStringLiteral("adjust.contrast")}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(added).toJson(QJsonDocument::Compact)));
    // Effect ops address the clip by id: their index is the effect's stack position.
    const QString clipId = added.value(QStringLiteral("id")).toString();

    // A real parameter still works.
    const QJsonObject good = dispatcher.applyOne(
        QStringLiteral("set_effect_param"),
        {{QStringLiteral("clip"), clipId}, {QStringLiteral("index"), 0},
         {QStringLiteral("key"), QStringLiteral("contrast")}, {QStringLiteral("value"), 1.4}});
    QVERIFY2(good.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(good).toJson(QJsonDocument::Compact)));

    // A misspelt one does not.
    const QJsonObject typo = dispatcher.applyOne(
        QStringLiteral("set_effect_param"),
        {{QStringLiteral("clip"), clipId}, {QStringLiteral("index"), 0},
         {QStringLiteral("key"), QStringLiteral("contrastt")}, {QStringLiteral("value"), 1.4}});
    QCOMPARE(typo.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QVERIFY2(typo.value(QStringLiteral("detail")).toString().contains(QStringLiteral("contrastt")),
             qPrintable(typo.value(QStringLiteral("detail")).toString()));

    // Neither does a stack index that is not there.
    const QJsonObject badIndex = dispatcher.applyOne(
        QStringLiteral("set_effect_param"),
        {{QStringLiteral("clip"), clipId}, {QStringLiteral("index"), 7},
         {QStringLiteral("key"), QStringLiteral("contrast")}, {QStringLiteral("value"), 1.4}});
    QCOMPARE(badIndex.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));

    // And the typo was not left behind in the project.
    const QJsonObject row = state.mcp()->inspect({true, true, false, false, 0, 0, QString(), {}, {}});
    QVERIFY2(!QJsonDocument(row).toJson(QJsonDocument::Compact).contains("contrastt"),
             "the rejected key was stored anyway");
}

void McpTest::unknownOpSuggests()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject typo = dispatcher.applyOne(QStringLiteral("set_transformx"), {});
    QCOMPARE(typo.value(QStringLiteral("error")).toString(), QStringLiteral("unknown_op"));
    QVERIFY2(typo.value(QStringLiteral("detail")).toString().contains(QStringLiteral("set_transform (canvas)")),
             qPrintable(typo.value(QStringLiteral("detail")).toString()));

    const QJsonObject homepage = dispatcher.applyOne(QStringLiteral("inspect"), {});
    QCOMPARE(homepage.value(QStringLiteral("error")).toString(), QStringLiteral("unknown_op"));
    QVERIFY(homepage.value(QStringLiteral("detail")).toString().contains(QStringLiteral("homepage tool")));

    const QJsonObject nothing = dispatcher.applyOne(QStringLiteral("zzzzqqq"), {});
    QCOMPARE(nothing.value(QStringLiteral("error")).toString(), QStringLiteral("unknown_op"));
    QVERIFY(nothing.value(QStringLiteral("detail")).toString().contains(QStringLiteral("search")));

    QCOMPARE(drift::mcp::nearestOps(QStringLiteral("split-clip")).value(0), QStringLiteral("split_clip"));

    // Same shape from the protocol layer, which rejects unknown names before the handler runs.
    const QJsonValue reply = drift::mcp::handleJsonRpc(
        rpc(QStringLiteral("tools/call"),
            {{QStringLiteral("name"), QStringLiteral("set_transformx")}, {QStringLiteral("arguments"), QJsonObject{}}}),
        {}, [](const QString &, const QJsonObject &) { return QJsonObject{}; });
    const QJsonObject payload = firstTextPayload(reply.toObject().value(QStringLiteral("result")).toObject());
    QCOMPARE(payload.value(QStringLiteral("error")).toString(), QStringLiteral("unknown_op"));
    QVERIFY(payload.value(QStringLiteral("detail")).toString().contains(QStringLiteral("set_transform")));
}

void McpTest::listEffectsCompactAndById()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject compact = dispatcher.applyOne(QStringLiteral("list_effects"), {});
    QVERIFY(compact.value(QStringLiteral("ok")).toBool());
    const QJsonObject cats = compact.value(QStringLiteral("cats")).toObject();
    QVERIFY(!cats.isEmpty());
    QVERIFY(compact.value(QStringLiteral("n")).toInt() > 0);
    const QByteArray text = QJsonDocument(compact).toJson(QJsonDocument::Compact);
    QVERIFY2(text.size() < 8000, QByteArray::number(text.size()).constData());
    QVERIFY(!text.contains("\"params\""));

    QStringList ids;
    for (auto it = cats.begin(); it != cats.end(); ++it) {
        for (const QJsonValue &row : it.value().toArray())
            ids.append(row.toObject().value(QStringLiteral("id")).toString());
    }
    QVERIFY(!ids.isEmpty());

    const QJsonObject byId = dispatcher.applyOne(QStringLiteral("list_effects"), {{QStringLiteral("id"), ids.first()}});
    QVERIFY(byId.value(QStringLiteral("ok")).toBool());
    QCOMPARE(byId.value(QStringLiteral("effects")).toArray().size(), 1);
    QCOMPARE(byId.value(QStringLiteral("effects")).toArray().at(0).toObject().value(QStringLiteral("id")).toString(),
             ids.first());

    const QJsonObject byCat = dispatcher.applyOne(QStringLiteral("list_effects"), {{QStringLiteral("cat"), cats.begin().key()}});
    QVERIFY(byCat.value(QStringLiteral("ok")).toBool());
    QCOMPARE(byCat.value(QStringLiteral("effects")).toArray().size(), cats.begin().value().toArray().size());

    const QJsonObject byQ = dispatcher.applyOne(QStringLiteral("list_effects"), {{QStringLiteral("q"), ids.first().left(4)}});
    QVERIFY(byQ.value(QStringLiteral("ok")).toBool());
    QVERIFY(byQ.value(QStringLiteral("n")).toInt() >= 1);

    // Aliases: '.' and '_' are interchangeable and case does not matter.
    QString dotted;
    for (const QString &id : ids) {
        if (id.contains(QLatin1Char('.'))) {
            dotted = id;
            break;
        }
    }
    if (!dotted.isEmpty()) {
        QString alias = dotted;
        alias.replace(QLatin1Char('.'), QLatin1Char('_'));
        const QJsonObject resolved = dispatcher.applyOne(QStringLiteral("list_effects"),
                                                         {{QStringLiteral("id"), alias.toUpper()}});
        QVERIFY2(resolved.value(QStringLiteral("ok")).toBool(), qPrintable(alias));
        QCOMPARE(resolved.value(QStringLiteral("effects")).toArray().at(0).toObject().value(QStringLiteral("id")).toString(),
                 dotted);
    }

    const QString clip = addTextClip(dispatcher);
    const QString typo = ids.first() + QLatin1Char('x');
    const QJsonObject added = dispatcher.applyOne(
        QStringLiteral("add_effect"), {{QStringLiteral("clip"), clip}, {QStringLiteral("effect"), typo}});
    QCOMPARE(added.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    const QString detail = added.value(QStringLiteral("detail")).toString();
    QVERIFY2(detail.contains(QStringLiteral("did you mean")) && detail.contains(ids.first()), qPrintable(detail));
    QVERIFY2(detail.contains(QStringLiteral("list_effects({q:")), qPrintable(detail));

    const QJsonObject unknown = dispatcher.applyOne(QStringLiteral("list_effects"),
                                                    {{QStringLiteral("id"), QStringLiteral("zzzzz")}});
    QCOMPARE(unknown.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));

    // The same modes exist for the other two catalogs.
    QVERIFY(dispatcher.applyOne(QStringLiteral("list_transitions"), {}).contains(QStringLiteral("cats")));
    QVERIFY(dispatcher.applyOne(QStringLiteral("list_audio_effects"), {}).contains(QStringLiteral("cats")));
}

void McpTest::listEmojiHasIds()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject unfiltered = dispatcher.applyOne(QStringLiteral("list_emoji"), {});
    QCOMPARE(unfiltered.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    const QJsonObject smiles = dispatcher.applyOne(QStringLiteral("list_emoji"), {{QStringLiteral("q"), QStringLiteral("smil")}});
    QVERIFY(smiles.value(QStringLiteral("ok")).toBool());
    QVERIFY(smiles.contains(QStringLiteral("groups")));
    const QJsonArray rows = smiles.value(QStringLiteral("emoji")).toArray();
    QVERIFY(rows.size() <= 50);
    for (const QJsonValue &v : rows) {
        const QJsonObject row = v.toObject();
        QVERIFY(!row.value(QStringLiteral("id")).toString().isEmpty());
        QVERIFY(!row.value(QStringLiteral("label")).toString().isEmpty());
        QVERIFY(!row.contains(QStringLiteral("emoji")));
    }

    const QJsonObject fonts = dispatcher.applyOne(QStringLiteral("list_fonts"), {});
    QVERIFY(fonts.value(QStringLiteral("ok")).toBool());
    const QJsonArray fontRows = fonts.value(QStringLiteral("fonts")).toArray();
    QVERIFY(fontRows.size() <= 100);
    for (const QJsonValue &v : fontRows)
        QVERIFY(!v.toObject().value(QStringLiteral("label")).toString().isEmpty());

    const QJsonObject shapes = dispatcher.applyOne(QStringLiteral("list_shapes"), {{QStringLiteral("q"), QStringLiteral("zzzz-none")}});
    QVERIFY(shapes.value(QStringLiteral("ok")).toBool());
    QCOMPARE(shapes.value(QStringLiteral("n")).toInt(), 0);
}

void McpTest::listHistoryLimitAndShort()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    for (const char *text : {"A", "B", "C"})
        QVERIFY(!addTextClip(dispatcher, QLatin1String(text)).isEmpty());

    const QJsonObject all = dispatcher.applyOne(QStringLiteral("list_history"), {});
    QVERIFY(all.value(QStringLiteral("ok")).toBool());
    const QJsonArray entries = all.value(QStringLiteral("entries")).toArray();
    QCOMPARE(entries.size(), 4);
    QCOMPARE(all.value(QStringLiteral("total")).toInt(), 4);
    QCOMPARE(entries.at(0).toObject().value(QStringLiteral("index")).toInt(), 3);
    QCOMPARE(entries.at(3).toObject().value(QStringLiteral("label")).toString(), QStringLiteral("Origin"));
    const QJsonObject newest = entries.at(0).toObject();
    QCOMPARE(newest.value(QStringLiteral("short")).toString().size(), 12);
    QVERIFY(!newest.contains(QStringLiteral("hash")));
    QVERIFY(!newest.contains(QStringLiteral("snapshot")));
    QCOMPARE(all.value(QStringLiteral("hash")).toString().size(), 64);
    QCOMPARE(all.value(QStringLiteral("short")).toString(), all.value(QStringLiteral("hash")).toString().left(12));

    const QJsonObject two = dispatcher.applyOne(QStringLiteral("list_history"), {{QStringLiteral("limit"), 2}});
    QCOMPARE(two.value(QStringLiteral("entries")).toArray().size(), 2);
    QCOMPARE(two.value(QStringLiteral("total")).toInt(), 4);
    QCOMPARE(two.value(QStringLiteral("entries")).toArray().at(1).toObject().value(QStringLiteral("index")).toInt(), 2);
}

void McpTest::applyFailureNotDuplicated()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject batch = dispatcher.apply(QJsonObject{
        {QStringLiteral("ops"),
         QJsonArray{
             QJsonObject{{QStringLiteral("tool"), QStringLiteral("add_text")},
                         {QStringLiteral("args"), QJsonObject{{QStringLiteral("text"), QStringLiteral("A")}}}},
             QJsonObject{{QStringLiteral("tool"), QStringLiteral("not_real")}},
             QJsonObject{{QStringLiteral("tool"), QStringLiteral("add_text")},
                         {QStringLiteral("args"), QJsonObject{{QStringLiteral("text"), QStringLiteral("B")}}}},
         }},
    });
    QCOMPARE(batch.value(QStringLiteral("error")).toString(), QStringLiteral("apply_failed"));
    QCOMPARE(batch.value(QStringLiteral("stopped")).toInt(), 1);
    QCOMPARE(batch.value(QStringLiteral("tool")).toString(), QStringLiteral("not_real"));
    QCOMPARE(batch.value(QStringLiteral("done")).toArray().size(), 1);
    QCOMPARE(batch.value(QStringLiteral("failed")).toObject().value(QStringLiteral("error")).toString(),
             QStringLiteral("unknown_op"));
    QCOMPARE(dispatcher.inspect({}).value(QStringLiteral("clips")).toInt(), 1);
}

void McpTest::searchFindsOps()
{
    const QJsonObject fade = drift::mcp::searchOps(QStringLiteral("fade"));
    QVERIFY(fade.value(QStringLiteral("ok")).toBool());
    const QJsonArray hits = fade.value(QStringLiteral("hits")).toArray();
    QVERIFY(!hits.isEmpty() && hits.size() <= 8);
    QStringList names;
    for (const QJsonValue &v : hits)
        names.append(v.toObject().value(QStringLiteral("name")).toString());
    QVERIFY2(names.contains(QStringLiteral("set_fade")), qPrintable(names.join(QLatin1Char(' '))));
    QVERIFY(hits.at(0).toObject().value(QStringLiteral("name")).toString().contains(QStringLiteral("fade")));
    QVERIFY(hits.at(0).toObject().contains(QStringLiteral("args")));
    QVERIFY(!hits.at(0).toObject().contains(QStringLiteral("inputSchema")));

    const QJsonObject exact = drift::mcp::searchOps(QStringLiteral("split_clip"), 8, true);
    const QJsonObject first = exact.value(QStringLiteral("hits")).toArray().at(0).toObject();
    QCOMPARE(first.value(QStringLiteral("name")).toString(), QStringLiteral("split_clip"));
    QCOMPARE(first.value(QStringLiteral("toolbox")).toString(), QStringLiteral("timeline"));

    const QJsonObject withSchema = drift::mcp::searchOps(QStringLiteral("snap_clips_to_beats"), 1, true);
    QCOMPARE(withSchema.value(QStringLiteral("hits")).toArray().size(), 1);
    if (withSchema.value(QStringLiteral("n")).toInt() <= 3)
        QVERIFY(withSchema.value(QStringLiteral("hits")).toArray().at(0).toObject().contains(QStringLiteral("inputSchema")));

    QCOMPARE(drift::mcp::searchOps(QStringLiteral("   ")).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    // toolbox({ops}) reaches across toolboxes.
    const QJsonObject picked = drift::mcp::toolboxPayload({}, {QStringLiteral("set_fade"), QStringLiteral("detect_beats"), QStringLiteral("nope")});
    QVERIFY(picked.value(QStringLiteral("ok")).toBool());
    QCOMPARE(picked.value(QStringLiteral("tools")).toArray().size(), 2);
    QCOMPARE(picked.value(QStringLiteral("unknown")).toArray(), QJsonArray{QStringLiteral("nope")});
    QCOMPARE(drift::mcp::toolboxPayload({}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
}

void McpTest::captureBeyondEndFlags()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    const double dur = state.durationSeconds();
    QVERIFY(dur > 0.0);

    const QJsonObject result = state.mcp()->captureFrame(dur + 100.0, false);
    if (result.value(QStringLiteral("isError")).toBool())
        QSKIP("Compositor could not produce a frame in this environment");
    const QJsonObject meta = firstTextPayload(result);
    QCOMPARE(meta.value(QStringLiteral("beyond_end")).toBool(), true);
    QCOMPARE(meta.value(QStringLiteral("dur")).toDouble(), dur);

    const QJsonObject inside = state.mcp()->captureFrame(0.0, false);
    QVERIFY(!firstTextPayload(inside).contains(QStringLiteral("beyond_end")));
}

void McpTest::previewViewTools()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    auto call = [&](const QJsonObject &args) {
        return dispatcher.applyOne(QStringLiteral("set_preview_view"), args);
    };

    QCOMPARE(state.mcp()->inspect(false).value(QStringLiteral("preview_mode")).toString(), QStringLiteral("2d"));

    const QJsonObject on = call({{QStringLiteral("mode"), QStringLiteral("3d")}});
    QVERIFY(on.value(QStringLiteral("ok")).toBool());
    QCOMPARE(on.value(QStringLiteral("mode")).toString(), QStringLiteral("3d"));
    QVERIFY(state.preview()->viewport3dOpen());
    QCOMPARE(state.mcp()->inspect(false).value(QStringLiteral("preview_mode")).toString(), QStringLiteral("3d"));

    const QJsonObject moved = call({{QStringLiteral("axis"), QStringLiteral("top")},
                                    {QStringLiteral("orbit"), QJsonArray{30, 0}},
                                    {QStringLiteral("dolly"), 2}});
    QVERIFY(moved.value(QStringLiteral("ok")).toBool());
    QVERIFY(moved.value(QStringLiteral("pitch")).toDouble() > 80.0);
    QVERIFY(moved.value(QStringLiteral("yaw")).toDouble() != 0.0);

    const QJsonObject lt = call({{QStringLiteral("look_through"), true}});
    QCOMPARE(lt.value(QStringLiteral("look_through")).toBool(), true);
    QCOMPARE(state.mcp()->inspect(false).value(QStringLiteral("look_through")).toBool(), true);

    const QJsonObject back = call({{QStringLiteral("mode"), QStringLiteral("2d")}, {QStringLiteral("reset"), true}});
    QCOMPARE(back.value(QStringLiteral("mode")).toString(), QStringLiteral("3d"));
    QCOMPARE(back.value(QStringLiteral("look_through")).toBool(), false);

    for (const QJsonObject &bad : {QJsonObject{{QStringLiteral("mode"), QStringLiteral("4d")}},
                                   QJsonObject{{QStringLiteral("axis"), QStringLiteral("up")}},
                                   QJsonObject{{QStringLiteral("orbit"), QJsonArray{1}}},
                                   QJsonObject{{QStringLiteral("pan"), QJsonArray{1, 2, 3}}}})
        QCOMPARE(call(bad).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(state.preview()->viewport3dOpen());

    QCOMPARE(dispatcher.capture({{QStringLiteral("view"), QStringLiteral("sideways")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    state.addTextClip(QStringLiteral("Hello"), 0.0);
    const QJsonObject shot = state.mcp()->captureFrame(0.0, false, true);
    if (shot.value(QStringLiteral("isError")).toBool())
        QSKIP("Compositor could not produce a frame in this environment");
    QCOMPARE(firstTextPayload(shot).value(QStringLiteral("view")).toString(), QStringLiteral("editor3d"));
}

namespace {

// Four visually distinct shots of three seconds each: moving test pattern, colour bars, a
// Mandelbrot zoom, then flat blue. Scene changes at 3, 6 and 9 s.
bool writeFourShotClip(const QString &path)
{
    return runFfmpeg({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("testsrc2=size=320x180:rate=30:duration=3"),
                      QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("smptebars=size=320x180:rate=30:duration=3"),
                      QStringLiteral("-t"), QStringLiteral("3"), QStringLiteral("-f"),
                      QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("mandelbrot=size=320x180:rate=30"),
                      QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("color=c=blue:size=320x180:rate=30:duration=3"),
                      QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("sine=frequency=440:beep_factor=4:sample_rate=48000:duration=12"),
                      QStringLiteral("-filter_complex"),
                      QStringLiteral("[0:v][1:v][2:v][3:v]concat=n=4:v=1:a=0[v]"),
                      QStringLiteral("-map"), QStringLiteral("[v]"), QStringLiteral("-map"),
                      QStringLiteral("4:a"), QStringLiteral("-c:v"), QStringLiteral("libx264"),
                      QStringLiteral("-preset"), QStringLiteral("ultrafast"),
                      QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), QStringLiteral("-c:a"),
                      QStringLiteral("aac"), QStringLiteral("-shortest"), path});
}

QJsonObject firstText(const QJsonObject &raw)
{
    const QJsonArray content = raw.value(QStringLiteral("content")).toArray();
    for (const QJsonValue &v : content) {
        const QJsonObject block = v.toObject();
        if (block.value(QStringLiteral("type")).toString() == QLatin1String("text"))
            return QJsonDocument::fromJson(block.value(QStringLiteral("text")).toString().toUtf8()).object();
    }
    return raw;
}

QJsonObject imageBlock(const QJsonObject &raw)
{
    for (const QJsonValue &v : raw.value(QStringLiteral("content")).toArray()) {
        const QJsonObject block = v.toObject();
        if (block.value(QStringLiteral("type")).toString() == QLatin1String("image"))
            return block;
    }
    return {};
}

bool nearAny(const QJsonArray &frames, double target, double tolerance)
{
    for (const QJsonValue &v : frames) {
        if (qAbs(v.toObject().value(QStringLiteral("t")).toDouble() - target) <= tolerance)
            return true;
    }
    return false;
}

} // namespace

// #52: import_media({previews:false}) probes but builds no thumbnail or filmstrip until something
// shows the asset (ensurePreview, as the bin's cards call it) or places it.
void McpTest::importWithoutPreviewsDefersThumbnails()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    // Video: a still gets its thumbnail inline in its probe, which is cheap.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString shown = dir.filePath(QStringLiteral("shown.mp4"));
    const QString placed = dir.filePath(QStringLiteral("placed.mp4"));
    const QString eager = dir.filePath(QStringLiteral("eager.mp4"));
    QVERIFY(writeFourShotClip(shown));
    QVERIFY(writeFourShotClip(placed));
    QVERIFY(writeFourShotClip(eager));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto importOne = [&](const QString &path, bool previews) {
        const QJsonObject reply = dispatcher.applyOne(QStringLiteral("import_media"),
                                                      {{QStringLiteral("paths"), QJsonArray{path}}, {QStringLiteral("previews"), previews}});
        return reply.value(QStringLiteral("assets")).toArray().at(0).toObject().value(QStringLiteral("id")).toString();
    };
    const QString shownId = importOne(shown, false);
    const QString placedId = importOne(placed, false);
    const QString eagerId = importOne(eager, true);

    // Probed either way; only the eager one gets its preview.
    QVERIFY(state.project()->asset(shownId)->durationUs > 0);
    QTRY_VERIFY_WITH_TIMEOUT(!state.project()->asset(eagerId)->thumbnailPath.isEmpty(), 10000);
    QVERIFY(state.project()->asset(shownId)->thumbnailPath.isEmpty());
    QVERIFY(!library.thumbnailJobPending(shownId));

    // Shown (a bin card asks): built then.
    library.ensurePreview(library.indexOfId(shownId));
    QTRY_VERIFY_WITH_TIMEOUT(!state.project()->asset(shownId)->thumbnailPath.isEmpty(), 10000);

    // Placed before it had one: the clip gets the filmstrip when it lands.
    const QJsonObject place = dispatcher.applyOne(QStringLiteral("place_clip"),
                                                  {{QStringLiteral("asset"), library.indexOfId(placedId)}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(place.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(place).toJson()));
    const QString clipId = place.value(QStringLiteral("id")).toString();
    QTRY_VERIFY_WITH_TIMEOUT(!state.project()->asset(placedId)->filmstripPath.isEmpty(), 10000);
    const QPair<int, int> loc = state.mcp()->locateClip(clipId);
    QCOMPARE(state.project()->tracks().at(loc.first).clips.at(loc.second).filmstripPath,
             state.project()->asset(placedId)->filmstripPath);
}

void McpTest::framesUniformReturnsN()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject raw = dispatcher.frames({{QStringLiteral("sample"), QStringLiteral("uniform")},
                                               {QStringLiteral("n"), 6},
                                               {QStringLiteral("start"), 0},
                                               {QStringLiteral("end"), 3}});
    if (raw.value(QStringLiteral("isError")).toBool())
        QSKIP("Compositor could not produce a frame in this environment");
    const QJsonObject meta = firstText(raw);
    const QJsonArray frames = meta.value(QStringLiteral("frames")).toArray();
    QCOMPARE(frames.size(), 6);
    QCOMPARE(meta.value(QStringLiteral("grid")).toString(), QStringLiteral("3x2"));
    QCOMPARE(imageBlock(raw).value(QStringLiteral("mimeType")).toString(), QStringLiteral("image/jpeg"));
    QCOMPARE(frames.at(0).toObject().value(QStringLiteral("t")).toDouble(), 0.0);
    double last = -1.0;
    for (const QJsonValue &v : frames) {
        const double t = v.toObject().value(QStringLiteral("t")).toDouble();
        QVERIFY(t > last);
        last = t;
    }
    QVERIFY(meta.value(QStringLiteral("w")).toInt() <= 1456);
}

void McpTest::framesChangesDedupesFourShotClip()
{
    // The isError guard below is not enough here: a compositor that cannot draw still answers,
    // with the same blank frame at every sample, and the changes sampler dedupes those down to
    // the single frame this used to fail on. Nothing about dedupe is observable without one.
    if (!GpuCompositor::isAvailable())
        QSKIP("No GPU compositor available");
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("shots.mp4"));
    QVERIFY(writeFourShotClip(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(!importAndPlace(dispatcher, source, 0.0).isEmpty());

    const QJsonObject raw = dispatcher.frames({{QStringLiteral("sample"), QStringLiteral("changes")},
                                               {QStringLiteral("n"), 12}});
    if (raw.value(QStringLiteral("isError")).toBool())
        QSKIP("Compositor could not produce a frame in this environment");
    const QJsonObject meta = firstText(raw);
    const QJsonArray frames = meta.value(QStringLiteral("frames")).toArray();
    QVERIFY2(frames.size() >= 4 && frames.size() <= 8,
             qPrintable(QJsonDocument(frames).toJson(QJsonDocument::Compact)));
    QVERIFY(meta.value(QStringLiteral("skipped")).toInt() >= 30);
    QVERIFY(nearAny(frames, 3.0, 0.5));
    QVERIFY(nearAny(frames, 6.0, 0.5));
    QVERIFY(nearAny(frames, 9.0, 0.5));
    QCOMPARE(frames.at(0).toObject().value(QStringLiteral("diff")).toInt(), 0);
}

void McpTest::framesAtRendersExactTimes()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_duration"), {{QStringLiteral("track"), 0}, {QStringLiteral("index"), 0}, {QStringLiteral("duration"), 12}}).value(QStringLiteral("ok")).toBool());

    const QJsonObject raw = dispatcher.frames({{QStringLiteral("at"), QJsonArray{1, 5, 10.5}}});
    if (raw.value(QStringLiteral("isError")).toBool())
        QSKIP("Compositor could not produce a frame in this environment");
    const QJsonObject meta = firstText(raw);
    QCOMPARE(meta.value(QStringLiteral("sample")).toString(), QStringLiteral("at"));
    const QJsonArray frames = meta.value(QStringLiteral("frames")).toArray();
    QCOMPARE(frames.size(), 3);
    QCOMPARE(frames.at(2).toObject().value(QStringLiteral("t")).toDouble(), 10.5);
    // With no footage there, the row names the topmost clip; a title has no source time.
    QCOMPARE(frames.at(0).toObject().value(QStringLiteral("clip")).toString(),
             state.project()->tracks().at(0).clips.at(0).id);
    QCOMPARE(frames.at(0).toObject().value(QStringLiteral("track")).toInt(), 0);
    QVERIFY(!frames.at(0).toObject().contains(QStringLiteral("src")));
    QVERIFY(!frames.at(0).toObject().contains(QStringLiteral("over")));
}

// #42: at:[…] on the timeline says, per frame, which clip shows and from where in its source.
void McpTest::framesAtNamesTheClipShowing()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("shots.mp4"));
    QVERIFY(writeFourShotClip(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 2.0);
    QVERIFY(!clip.isEmpty());
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_trim"),
                                {{QStringLiteral("clip"), clip}, {QStringLiteral("in"), 1.0}, {QStringLiteral("out"), 11.0}})
                .value(QStringLiteral("ok")).toBool());

    // A title over the video: the row still names the video, and the title as over it.
    state.addTextClip(QStringLiteral("Caption"), 2.5);
    QString title;
    int videoTrack = -1;
    for (int t = 0; t < state.project()->tracks().size(); ++t)
        for (const drift::Clip &c : state.project()->tracks().at(t).clips) {
            if (c.type == drift::ClipType::Text)
                title = c.id;
            if (c.id == clip)
                videoTrack = t;
        }
    QVERIFY(!title.isEmpty() && videoTrack > 0);

    const QJsonObject raw = dispatcher.frames({{QStringLiteral("at"), QJsonArray{0.5, 3.0}}});
    QVERIFY2(!raw.value(QStringLiteral("isError")).toBool(),
             qPrintable(QJsonDocument(firstText(raw)).toJson(QJsonDocument::Compact)));
    const QJsonArray frames = firstText(raw).value(QStringLiteral("frames")).toArray();
    QCOMPARE(frames.size(), 2);
    QVERIFY(!frames.at(0).toObject().contains(QStringLiteral("clip"))); // nothing there yet
    const QJsonObject at3 = frames.at(1).toObject();
    QCOMPARE(at3.value(QStringLiteral("clip")).toString(), clip);
    QCOMPARE(at3.value(QStringLiteral("track")).toInt(), videoTrack);
    QCOMPARE(at3.value(QStringLiteral("src")).toDouble(), 2.0); // 1 s into the clip, which starts 1 s in
    QCOMPARE(at3.value(QStringLiteral("over")).toArray(), QJsonArray{title});
    QVERIFY(!at3.contains(QStringLiteral("with")));

    // A cut at 8 s with a 1 s crossfade: inside the window both sides are drawn, and the row
    // names the other one with how far the blend has gone; outside it, no `with`.
    QJsonObject r = dispatcher.applyOne(QStringLiteral("split_clip"), {{QStringLiteral("clip"), clip}, {QStringLiteral("at"), 8.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const QString tail = r.value(QStringLiteral("clips")).toArray().at(1).toString();
    r = dispatcher.applyOne(QStringLiteral("add_transition"), {{QStringLiteral("clip"), clip}, {QStringLiteral("duration"), 1.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const QString transition = r.value(QStringLiteral("id")).toString();
    const QJsonArray around = firstText(dispatcher.frames({{QStringLiteral("at"), QJsonArray{7.0, 7.75, 8.25, 9.0}}}))
                                  .value(QStringLiteral("frames")).toArray();
    QCOMPARE(around.size(), 4);
    QCOMPARE(around.at(0).toObject().value(QStringLiteral("clip")).toString(), clip);
    QVERIFY(!around.at(0).toObject().contains(QStringLiteral("with")));
    const QJsonObject before = around.at(1).toObject();
    QCOMPARE(before.value(QStringLiteral("clip")).toString(), clip);
    QCOMPARE(before.value(QStringLiteral("with")).toObject().value(QStringLiteral("clip")).toString(), tail);
    QCOMPARE(before.value(QStringLiteral("with")).toObject().value(QStringLiteral("transition")).toString(), transition);
    QCOMPARE(before.value(QStringLiteral("with")).toObject().value(QStringLiteral("progress")).toDouble(), 0.25);
    QCOMPARE(before.value(QStringLiteral("with")).toObject().value(QStringLiteral("side")).toString(), QStringLiteral("incoming"));
    const QJsonObject after = around.at(2).toObject();
    QCOMPARE(after.value(QStringLiteral("clip")).toString(), tail);
    QCOMPARE(after.value(QStringLiteral("with")).toObject().value(QStringLiteral("clip")).toString(), clip);
    QCOMPARE(after.value(QStringLiteral("with")).toObject().value(QStringLiteral("progress")).toDouble(), 0.75);
    QCOMPARE(after.value(QStringLiteral("with")).toObject().value(QStringLiteral("side")).toString(), QStringLiteral("outgoing"));
    QCOMPARE(after.value(QStringLiteral("with")).toObject().value(QStringLiteral("transition")).toString(), transition);
    QCOMPARE(around.at(3).toObject().value(QStringLiteral("clip")).toString(), tail);
    QVERIFY(!around.at(3).toObject().contains(QStringLiteral("with")));

    // The same names in the other timeline modes.
    const QJsonArray uniform = firstText(dispatcher.frames({{QStringLiteral("sample"), QStringLiteral("uniform")},
                                                            {QStringLiteral("start"), 3.0}, {QStringLiteral("end"), 6.0},
                                                            {QStringLiteral("n"), 2}}))
                                   .value(QStringLiteral("frames")).toArray();
    QVERIFY(!uniform.isEmpty());
    for (const QJsonValue &v : uniform) {
        QCOMPARE(v.toObject().value(QStringLiteral("clip")).toString(), clip);
        QVERIFY(v.toObject().contains(QStringLiteral("src")));
    }
}

void McpTest::framesClipModeReportsSourceAndTimeline()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("shots.mp4"));
    QVERIFY(writeFourShotClip(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 2.0);
    QVERIFY(!clip.isEmpty());
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_trim"),
                                {{QStringLiteral("clip"), clip}, {QStringLiteral("in"), 1.0},
                                 {QStringLiteral("out"), 11.0}})
                .value(QStringLiteral("ok")).toBool());

    const QJsonObject raw = dispatcher.frames({{QStringLiteral("clip"), clip},
                                               {QStringLiteral("sample"), QStringLiteral("uniform")},
                                               {QStringLiteral("n"), 4}});
    QVERIFY2(!raw.value(QStringLiteral("isError")).toBool(),
             qPrintable(QJsonDocument(firstText(raw)).toJson(QJsonDocument::Compact)));
    const QJsonObject meta = firstText(raw);
    QCOMPARE(meta.value(QStringLiteral("space")).toString(), QStringLiteral("source"));
    const QJsonObject first = meta.value(QStringLiteral("frames")).toArray().at(0).toObject();
    QCOMPARE(first.value(QStringLiteral("t")).toDouble(), 1.0);
    QCOMPARE(first.value(QStringLiteral("tl")).toDouble(), 2.0);
}

void McpTest::framesReturnPathWritesJpeg()
{
    QStandardPaths::setTestModeEnabled(true);
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject raw = dispatcher.frames({{QStringLiteral("sample"), QStringLiteral("uniform")},
                                               {QStringLiteral("n"), 2},
                                               {QStringLiteral("return"), QStringLiteral("path")}});
    if (raw.value(QStringLiteral("isError")).toBool())
        QSKIP("Compositor could not produce a frame in this environment");
    const QJsonObject meta = firstText(raw);
    const QString path = meta.value(QStringLiteral("path")).toString();
    QVERIFY(QFile::exists(path));
    const QImage sheet(path);
    QCOMPARE(sheet.width(), meta.value(QStringLiteral("w")).toInt());
    QCOMPARE(sheet.height(), meta.value(QStringLiteral("h")).toInt());
    QFile::remove(path);
}

void McpTest::activityPeaksLandOnCuts()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("shots.mp4"));
    QVERIFY(writeFourShotClip(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(!importAndPlace(dispatcher, source, 0.0).isEmpty());

    const QJsonObject reply = dispatcher.activity({{QStringLiteral("samples"), 120},
                                                   {QStringLiteral("peaks"), 3}});
    if (!reply.value(QStringLiteral("ok")).toBool()
        && reply.value(QStringLiteral("error")).toString() == QLatin1String("capture_failed"))
        QSKIP("Compositor could not produce a frame in this environment");
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(reply).toJson(QJsonDocument::Compact)));
    QCOMPARE(reply.value(QStringLiteral("content")).toArray().size(), 120);
    QCOMPARE(reply.value(QStringLiteral("audio")).toArray().size(), 120);
    const double step = reply.value(QStringLiteral("step")).toDouble();
    const QJsonArray peaks = reply.value(QStringLiteral("peaks")).toArray();
    QCOMPARE(peaks.size(), 3);
    for (double cut : {3.0, 6.0, 9.0}) {
        bool found = false;
        for (const QJsonValue &v : peaks)
            found = found || qAbs(v.toObject().value(QStringLiteral("t")).toDouble() - cut) <= step + 0.001;
        QVERIFY2(found, qPrintable(QJsonDocument(peaks).toJson(QJsonDocument::Compact)));
    }
}

void McpTest::activityClipModeSkipsAudioWhenAsked()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("shots.mp4"));
    QVERIFY(writeFourShotClip(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 0.0);
    QVERIFY(!clip.isEmpty());

    const QJsonObject reply = dispatcher.activity({{QStringLiteral("clip"), clip},
                                                   {QStringLiteral("samples"), 24},
                                                   {QStringLiteral("audio"), false}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(reply).toJson(QJsonDocument::Compact)));
    QCOMPARE(reply.value(QStringLiteral("space")).toString(), QStringLiteral("source"));
    QVERIFY(!reply.contains(QStringLiteral("audio")));
    QCOMPARE(reply.value(QStringLiteral("content")).toArray().size(), 24);
}

void McpTest::waveformImageReturnsPngAndSummary()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("tone.wav"));
    QVERIFY(writeHalfSilentTone(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(!importAndPlace(dispatcher, source, 0.0).isEmpty());

    const QJsonObject raw = dispatcher.applyOne(QStringLiteral("get_waveform"),
                                                {{QStringLiteral("start"), 0},
                                                 {QStringLiteral("duration"), 4},
                                                 {QStringLiteral("image"), true},
                                                 {QStringLiteral("spectrogram"), true}});
    QVERIFY2(raw.contains(QStringLiteral("content")),
             qPrintable(QJsonDocument(raw).toJson(QJsonDocument::Compact)));
    QCOMPARE(raw.value(QStringLiteral("content")).toArray().size(), 2);
    QCOMPARE(imageBlock(raw).value(QStringLiteral("mimeType")).toString(), QStringLiteral("image/png"));
    const QJsonObject meta = firstText(raw);
    QCOMPARE(meta.value(QStringLiteral("buckets")).toInt(), 50);
    const QJsonArray silence = meta.value(QStringLiteral("silence")).toArray();
    QCOMPARE(silence.size(), 1);
    const double silentStart = silence.at(0).toObject().value(QStringLiteral("start")).toDouble();
    QVERIFY2(silentStart >= 1.9 && silentStart <= 2.2, qPrintable(QString::number(silentStart)));
    QVERIFY(meta.value(QStringLiteral("image")).toObject().value(QStringLiteral("lanes")).toArray().contains(QStringLiteral("spectrogram")));
}

void McpTest::applyRejectsWaveformImage()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject reply = dispatcher.apply(
        {{QStringLiteral("ops"),
          QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("get_waveform")},
                                 {QStringLiteral("args"), QJsonObject{{QStringLiteral("start"), 0},
                                                                      {QStringLiteral("duration"), 1},
                                                                      {QStringLiteral("image"), true}}}}}}});
    QVERIFY(!reply.value(QStringLiteral("ok")).toBool());
    QCOMPARE(reply.value(QStringLiteral("failed")).toObject().value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
}

void McpTest::toolboxEndpointAllowsFramesAndActivity()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto handler = [&dispatcher](const QString &name, const QJsonObject &args) {
        if (name == QLatin1String("activity"))
            return drift::mcp::textResult(dispatcher.activity(args));
        return drift::mcp::textResult(dispatcher.applyOne(name, args));
    };
    const QJsonObject request{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                              {QStringLiteral("id"), 1},
                              {QStringLiteral("method"), QStringLiteral("tools/call")},
                              {QStringLiteral("params"),
                               QJsonObject{{QStringLiteral("name"), QStringLiteral("activity")},
                                           {QStringLiteral("arguments"), QJsonObject{}}}}};
    const QJsonObject response =
        drift::mcp::handleJsonRpc(request, QStringLiteral("scene"), handler).toObject();
    const QJsonObject result = firstText(response.value(QStringLiteral("result")).toObject());
    QVERIFY(result.value(QStringLiteral("error")).toString() != QLatin1String("wrong_endpoint"));
}

void McpTest::listScenesExposesThumb()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("shots.mp4"));
    QVERIFY(writeFourShotClip(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 0.0);
    QVERIFY(!clip.isEmpty());

    const QJsonObject started = dispatcher.applyOne(QStringLiteral("detect_scenes"),
                                                    {{QStringLiteral("clip"), clip}});
    QVERIFY2(started.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(started).toJson(QJsonDocument::Compact)));
    QTRY_VERIFY_WITH_TIMEOUT(
        !state.mcp()->inspect(false, -1, true, false).value(QStringLiteral("jobs")).toObject()
             .value(QStringLiteral("sceneDetect")).toObject().value(QStringLiteral("active")).toBool()
            && dispatcher.applyOne(QStringLiteral("list_scenes"), {}).value(QStringLiteral("ok")).toBool(),
        30000);

    const QJsonObject scenes = dispatcher.applyOne(QStringLiteral("list_scenes"), {});
    const QJsonArray rows = scenes.value(QStringLiteral("scenes")).toArray();
    QVERIFY(rows.size() >= 3);
    for (const QJsonValue &v : rows) {
        const QJsonObject row = v.toObject();
        const double thumb = row.value(QStringLiteral("thumb")).toDouble();
        QVERIFY(thumb >= row.value(QStringLiteral("start")).toDouble());
        QVERIFY(thumb <= row.value(QStringLiteral("end")).toDouble());
        const double tl = row.value(QStringLiteral("timeline_thumb")).toDouble();
        QVERIFY(tl >= row.value(QStringLiteral("timeline_start")).toDouble() - 0.001);
        QVERIFY(tl <= row.value(QStringLiteral("timeline_end")).toDouble() + 0.001);
    }

    const QJsonObject raw = dispatcher.frames({{QStringLiteral("sample"), QStringLiteral("scenes")}});
    if (raw.value(QStringLiteral("isError")).toBool())
        QSKIP("Compositor could not produce a frame in this environment");
    const QJsonObject meta = firstText(raw);
    const QJsonArray frames = meta.value(QStringLiteral("frames")).toArray();
    QCOMPARE(frames.size(), rows.size());
    QVERIFY(!meta.contains(QStringLiteral("unscanned")));
    for (int i = 0; i < frames.size(); ++i)
        QCOMPARE(frames.at(i).toObject().value(QStringLiteral("scene")).toInt(), i);
}

void McpTest::sceneOpsAcceptClipRef()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("shots.mp4"));
    QVERIFY(writeFourShotClip(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString scanned = importAndPlace(dispatcher, source, 0.0);
    const QString other = importAndPlace(dispatcher, source, 12.0);
    QVERIFY(!scanned.isEmpty() && !other.isEmpty());
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_trim"),
                                {{QStringLiteral("clip"), other}, {QStringLiteral("in"), 6.0},
                                 {QStringLiteral("out"), 12.0}})
                .value(QStringLiteral("ok")).toBool());

    QVERIFY(dispatcher.applyOne(QStringLiteral("detect_scenes"), {{QStringLiteral("clip"), scanned}})
                .value(QStringLiteral("ok")).toBool());
    QTRY_VERIFY_WITH_TIMEOUT(
        dispatcher.applyOne(QStringLiteral("list_scenes"), {}).value(QStringLiteral("ok")).toBool(), 30000);

    const QJsonObject described = dispatcher.applyOne(QStringLiteral("describe_clip"), {{QStringLiteral("clip"), scanned}});
    QVERIFY(described.value(QStringLiteral("ok")).toBool());
    QCOMPARE(described.value(QStringLiteral("clip")).toString(), scanned);
    QVERIFY(!described.contains(QStringLiteral("ignored")));

    const QJsonObject unscanned = dispatcher.applyOne(QStringLiteral("describe_clip"), {{QStringLiteral("clip"), other}});
    QVERIFY(!unscanned.value(QStringLiteral("ok")).toBool());
    QCOMPARE(unscanned.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QVERIFY(unscanned.value(QStringLiteral("detail")).toString().contains(other));

    const QJsonObject listed = dispatcher.applyOne(QStringLiteral("list_scenes"), {{QStringLiteral("clip"), other}});
    QVERIFY(!listed.value(QStringLiteral("ok")).toBool());

    QVERIFY(dispatcher.applyOne(QStringLiteral("detect_scenes"), {{QStringLiteral("clip"), other}})
                .value(QStringLiteral("ok")).toBool());
    QTRY_VERIFY_WITH_TIMEOUT(
        dispatcher.applyOne(QStringLiteral("list_scenes"), {{QStringLiteral("clip"), other}}).value(QStringLiteral("ok")).toBool(), 30000);
    const QJsonObject first = dispatcher.applyOne(QStringLiteral("list_scenes"), {{QStringLiteral("clip"), scanned}});
    QVERIFY2(first.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(first).toJson(QJsonDocument::Compact)));
    QCOMPARE(first.value(QStringLiteral("clip")).toString(), scanned);
    QVERIFY(first.value(QStringLiteral("total")).toInt() >= 3);
}

// Emoji, stickers, shapes, Lottie and 3D models all map onto one track type. Adding two at the
// same moment used to push the second down the timeline to the next free gap, so a graphic quietly
// appeared somewhere other than where it was asked for. They should stack instead.
// The crop window lives in normalised source coordinates, where the two axes are different lengths
// in pixels. Relating them by the target aspect alone treated them as square: the written box came
// out square by arithmetic, the picture was stretched, and a 4K source was blown up about 3x for a
// 9:16 request. The box has to keep the source's own aspect, and the caller has to be told how hard
// the crop is pushing the source.
void McpTest::autoReframeKeepsTheSourceAspectAndReportsItsScale()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("wide.mp4"));
    QVERIFY(runFfmpeg({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                       QStringLiteral("testsrc2=size=3840x2160:rate=30:duration=1"),
                       QStringLiteral("-c:v"), QStringLiteral("libx264"),
                       QStringLiteral("-preset"), QStringLiteral("ultrafast"),
                       QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), source}));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 0.0);
    QVERIFY(!clip.isEmpty());

    const QJsonObject reframed = dispatcher.applyOne(
        QStringLiteral("auto_reframe"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("aspect"), 0.5625},
         {QStringLiteral("mode"), QStringLiteral("center")}});
    QVERIFY2(reframed.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(reframed).toJson(QJsonDocument::Compact)));

    // A 9:16 slice of a 4K frame is still about 730 px wide, which is more than the 608 px the
    // fitted window needs — so this crop is a downscale and the picture stays sharp. (The same
    // crop of a 1080p source genuinely is an upscale, and the reply says so.)
    QVERIFY2(reframed.contains(QStringLiteral("scale")), "the reply should say how far the crop pushes the source");
    QVERIFY2(!reframed.value(QStringLiteral("upscaled")).toBool(),
             qPrintable(QStringLiteral("scale %1").arg(reframed.value(QStringLiteral("scale")).toDouble())));

    const QJsonObject keys = dispatcher.applyOne(
        QStringLiteral("list_keyframes"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("scaleX")}});
    const QJsonObject heights = dispatcher.applyOne(
        QStringLiteral("list_keyframes"),
        {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("scaleY")}});
    QVERIFY(keys.value(QStringLiteral("ok")).toBool() && heights.value(QStringLiteral("ok")).toBool());
    const QJsonArray ws = keys.value(QStringLiteral("keys")).toArray();
    const QJsonArray hs = heights.value(QStringLiteral("keys")).toArray();
    QVERIFY(!ws.isEmpty() && ws.size() == hs.size());

    for (int i = 0; i < ws.size(); ++i) {
        const double w = ws.at(i).toObject().value(QStringLiteral("value")).toDouble();
        const double h = hs.at(i).toObject().value(QStringLiteral("value")).toDouble();
        QVERIFY(w > 0.0 && h > 0.0);
        // The frame is the source's 16:9; unequal scales mean the picture is being stretched.
        QVERIFY2(qAbs(w / h - 1.0) < 0.02,
                 qPrintable(QStringLiteral("scale %1x%2 stretches the picture").arg(w).arg(h)));
    }
}

void McpTest::graphicsAtTheSameTimeStackOnTheirOwnLanes()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject shape = dispatcher.applyOne(
        QStringLiteral("add_shape"),
        {{QStringLiteral("shape"), QStringLiteral("circle")}, {QStringLiteral("at"), 2.0}});
    QVERIFY2(shape.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(shape).toJson(QJsonDocument::Compact)));
    const QJsonObject second = dispatcher.applyOne(
        QStringLiteral("add_shape"),
        {{QStringLiteral("shape"), QStringLiteral("star")}, {QStringLiteral("at"), 2.0}});
    QVERIFY2(second.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(second).toJson(QJsonDocument::Compact)));

    const QJsonObject rows = state.mcp()->inspect(true, -1, true, false);
    QList<double> starts;
    QSet<int> lanes;
    for (const QJsonValue &track : rows.value(QStringLiteral("tracks")).toArray()) {
        const QJsonObject t = track.toObject();
        for (const QJsonValue &item : t.value(QStringLiteral("items")).toArray()) {
            if (item.toObject().value(QStringLiteral("kind")).toString() != QLatin1String("shape"))
                continue;
            starts.append(item.toObject().value(QStringLiteral("start")).toDouble());
            lanes.insert(t.value(QStringLiteral("i")).toInt());
        }
    }
    QCOMPARE(starts.size(), 2);
    for (const double start : starts) {
        QVERIFY2(qAbs(start - 2.0) < 1e-6,
                 qPrintable(QStringLiteral("a shape landed at %1 instead of 2.0").arg(start)));
    }
    QVERIFY2(lanes.size() == 2,
             qPrintable(QStringLiteral("expected two lanes, got %1").arg(lanes.size())));
}

void McpTest::addEffectReportsHost()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject before = state.mcp()->inspect(false, -1, false, false);

    const QJsonObject added = dispatcher.applyOne(
        QStringLiteral("add_effect"),
        {{QStringLiteral("track"), 0}, {QStringLiteral("index"), 0}, {QStringLiteral("effect"), QStringLiteral("stylize_vignette")}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(added).toJson(QJsonDocument::Compact)));
    QCOMPARE(added.value(QStringLiteral("effect")).toString(), QStringLiteral("stylize.vignette"));
    QCOMPARE(added.value(QStringLiteral("index")).toInt(), 0);

    const QJsonObject after = state.mcp()->inspect(false, -1, false, false);
    const bool newLane = after.value(QStringLiteral("tracks")).toArray().size()
                         > before.value(QStringLiteral("tracks")).toArray().size();
    QCOMPARE(added.contains(QStringLiteral("host")), newLane);
    if (newLane) {
        const QJsonObject host = added.value(QStringLiteral("host")).toObject();
        QCOMPARE(host.value(QStringLiteral("kind")).toString(), QStringLiteral("adjustment"));
        QVERIFY(!host.value(QStringLiteral("clip")).toString().isEmpty());
        const QJsonObject row = state.mcp()->inspect({true, true, false, false, -1, -1,
                                                  host.value(QStringLiteral("clip")).toString(), {}, {}});
        QVERIFY(row.value(QStringLiteral("ok")).toBool());
    }
}

// The agent-facing half of the same defect: through MCP a split clip used to come back with the
// grade on the head only, and the caller had no way to see it except by rendering a still.
void McpTest::splitClipKeepsEffectsOnBothHalves()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject added = dispatcher.applyOne(
        QStringLiteral("add_effect"),
        {{QStringLiteral("track"), 0}, {QStringLiteral("index"), 0},
         {QStringLiteral("effect"), QStringLiteral("stylize_vignette")}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(added).toJson(QJsonDocument::Compact)));

    const double splitAt = drift::usToSeconds(state.project()->tracks().at(0).clips.at(0).timelineEnd()) / 2.0;
    const QJsonObject split = dispatcher.applyOne(
        QStringLiteral("split_clip"),
        {{QStringLiteral("track"), 0}, {QStringLiteral("index"), 0}, {QStringLiteral("at"), splitAt}});
    QVERIFY2(split.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(split).toJson(QJsonDocument::Compact)));

    for (const QJsonValue &id : split.value(QStringLiteral("clips")).toArray()) {
        const QJsonObject row = state.mcp()->inspect({true, true, false, false, -1, -1, id.toString(), {}, {}});
        QVERIFY2(row.value(QStringLiteral("ok")).toBool(), qPrintable(id.toString()));
        int effects = 0;
        for (const QJsonValue &track : row.value(QStringLiteral("tracks")).toArray()) {
            for (const QJsonValue &item : track.toObject().value(QStringLiteral("items")).toArray()) {
                if (item.toObject().value(QStringLiteral("id")).toString() == id.toString())
                    effects = item.toObject().value(QStringLiteral("effects")).toArray().size();
            }
        }
        QVERIFY2(effects == 1,
                 qPrintable(QStringLiteral("half %1 reports %2 effects").arg(id.toString()).arg(effects)));
    }
}

void McpTest::framesFlagsBeyondEnd()
{
    AssetLibrary library;
    AppController state(&library);
    state.addTextClip(QStringLiteral("Hello"), 0.0);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject raw = dispatcher.frames({{QStringLiteral("at"), QJsonArray{1, 40}}});
    if (raw.value(QStringLiteral("isError")).toBool())
        QSKIP("Compositor could not produce a frame in this environment");
    const QJsonObject meta = firstText(raw);
    QCOMPARE(meta.value(QStringLiteral("beyond_end")).toInt(), 1);
    QCOMPARE(meta.value(QStringLiteral("dur")).toDouble(), 5.0);
    const QJsonArray frames = meta.value(QStringLiteral("frames")).toArray();
    QVERIFY(!frames.at(0).toObject().contains(QStringLiteral("beyond_end")));
    QVERIFY(frames.at(1).toObject().value(QStringLiteral("beyond_end")).toBool());
}

namespace {

// Stands in for the marketplace API: enough of /api/v1/marketplace for a stock listing, an
// install job that is ready at once, and the file it points at.
class FakeMarket : public QObject
{
public:
    QTcpServer server;
    int downloadsPosted = 0;
    QString lastSort;

    QString base() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()); }

    bool start()
    {
        if (!server.listen(QHostAddress::LocalHost))
            return false;
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, this, [this, sock] { handle(sock); });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
        return true;
    }

    static QByteArray toneWav()
    {
        const int rate = 8000;
        const int frames = rate;
        QByteArray pcm;
        pcm.reserve(frames * 2);
        for (int i = 0; i < frames; ++i) {
            const qint16 v = qint16(12000.0 * std::sin(2.0 * M_PI * 440.0 * i / rate));
            pcm.append(char(v & 0xff));
            pcm.append(char((v >> 8) & 0xff));
        }
        QByteArray wav;
        QDataStream out(&wav, QIODevice::WriteOnly);
        out.setByteOrder(QDataStream::LittleEndian);
        out.writeRawData("RIFF", 4);
        out << quint32(36 + pcm.size());
        out.writeRawData("WAVEfmt ", 8);
        out << quint32(16) << quint16(1) << quint16(1) << quint32(rate) << quint32(rate * 2)
            << quint16(2) << quint16(16);
        out.writeRawData("data", 4);
        out << quint32(pcm.size());
        wav.append(pcm);
        return wav;
    }

    void handle(QTcpSocket *sock)
    {
        QByteArray buf = sock->property("buf").toByteArray() + sock->readAll();
        const int headerEnd = buf.indexOf("\r\n\r\n");
        if (headerEnd < 0) {
            sock->setProperty("buf", buf);
            return;
        }
        const QByteArray header = buf.left(headerEnd);
        int contentLength = 0;
        for (const QByteArray &line : header.split('\n')) {
            if (line.toLower().startsWith("content-length:"))
                contentLength = line.mid(15).trimmed().toInt();
        }
        if (buf.size() < headerEnd + 4 + contentLength) {
            sock->setProperty("buf", buf);
            return;
        }
        const QList<QByteArray> requestLine = header.split('\n').first().trimmed().split(' ');
        const QByteArray method = requestLine.value(0);
        const QUrl requestUrl = QUrl::fromEncoded(requestLine.value(1));
        const QString path = requestUrl.path();
        const QUrlQuery query(requestUrl);

        int status = 200;
        QByteArray type = "application/json";
        QByteArray body;
        const QByteArray wav = toneWav();
        const QString fileUrl = base() + QStringLiteral("/file/tone.wav");
        const QJsonObject item{{QStringLiteral("id"), QStringLiteral("tone-1")},
                               {QStringLiteral("source"), QStringLiteral("stock.audio")},
                               {QStringLiteral("mediaKind"), QStringLiteral("audio")},
                               {QStringLiteral("title"), QStringLiteral("Test tone")},
                               {QStringLiteral("durationMs"), 1000},
                               {QStringLiteral("extra"), QJsonObject{{QStringLiteral("provider"), QStringLiteral("fake")},
                                                                      {QStringLiteral("creator"), QStringLiteral("Drift")}}},
                               {QStringLiteral("thumbUrl"), base() + QStringLiteral("/thumb.jpg")},
                               {QStringLiteral("variants"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("wav")}, {QStringLiteral("label"), QStringLiteral("WAV")}}}}};
        const QJsonObject quota{{QStringLiteral("limit"), 5}, {QStringLiteral("remaining"), 4}, {QStringLiteral("window"), QStringLiteral("day")}};
        const QJsonObject readyJob{{QStringLiteral("id"), QStringLiteral("stock_job-1")},
                                   {QStringLiteral("source"), QStringLiteral("stock.audio")},
                                   {QStringLiteral("status"), QStringLiteral("ready")},
                                   {QStringLiteral("progress"), 1},
                                   {QStringLiteral("files"),
                                    QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("main")},
                                                           {QStringLiteral("name"), QStringLiteral("tone.wav")},
                                                           {QStringLiteral("url"), fileUrl},
                                                           {QStringLiteral("size"), wav.size()},
                                                           {QStringLiteral("sha256"), QString::fromLatin1(QCryptographicHash::hash(wav, QCryptographicHash::Sha256).toHex())},
                                                           {QStringLiteral("mime"), QStringLiteral("audio/wav")}}}}};
        if (path == QLatin1String("/api/v1/marketplace")) {
            const QJsonObject binding{{QStringLiteral("id"), QStringLiteral("stock.audio")}, {QStringLiteral("sort"), QStringLiteral("popular")}};
            body = QJsonDocument(QJsonObject{
                {QStringLiteral("schema"), 1},
                {QStringLiteral("features"), QJsonObject{{QStringLiteral("previews"), true}}},
                {QStringLiteral("sources"),
                 QJsonObject{{QStringLiteral("stock.audio"),
                              QJsonObject{{QStringLiteral("kind"), QStringLiteral("stock")},
                                          {QStringLiteral("label"), QStringLiteral("Audio")},
                                          {QStringLiteral("mediaKind"), QStringLiteral("audio")},
                                          {QStringLiteral("searchable"), true},
                                          {QStringLiteral("canResolve"), false},
                                          {QStringLiteral("categories"),
                                           QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("sfx")},
                                                                  {QStringLiteral("label"), QStringLiteral("SFX")},
                                                                  {QStringLiteral("children"), QJsonArray()}}}}}}}},
                {QStringLiteral("pages"),
                 QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("audio")},
                                        {QStringLiteral("title"), QStringLiteral("Audio")},
                                        {QStringLiteral("sections"),
                                         QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("browser")},
                                                                {QStringLiteral("type"), QStringLiteral("stock-browser")},
                                                                {QStringLiteral("source"), binding}}}}}}}}).toJson(QJsonDocument::Compact);
        } else if (path == QLatin1String("/api/v1/marketplace/sources/stock.audio/items/tone-1")) {
            QJsonObject detail = item;
            detail.insert(QStringLiteral("description"), QStringLiteral("A plain 440 Hz tone"));
            detail.insert(QStringLiteral("webUrl"), QStringLiteral("https://example.test/tone-1"));
            body = QJsonDocument(detail).toJson(QJsonDocument::Compact);
        } else if (path == QLatin1String("/thumb.jpg")) {
            QImage thumb(32, 16, QImage::Format_RGB32);
            thumb.fill(Qt::darkCyan);
            QBuffer png(&body);
            png.open(QIODevice::WriteOnly);
            thumb.save(&png, "PNG");
            type = "image/png";
        } else if (path == QLatin1String("/api/v1/marketplace/sources/stock.audio/items")
                   && query.queryItemValue(QStringLiteral("q")) == QLatin1String("limited")) {
            status = 429;
            body = QJsonDocument(QJsonObject{{QStringLiteral("code"), QStringLiteral("rate_limited")}, {QStringLiteral("detail"), QStringLiteral("slow down")}}).toJson(QJsonDocument::Compact);
        } else if (path == QLatin1String("/api/v1/marketplace/sources/stock.audio/items")) {
            lastSort = query.queryItemValue(QStringLiteral("sort"));
            // Two pages: tone-1 with a cursor, then tone-2 (whose install fails server-side).
            if (query.queryItemValue(QStringLiteral("cursor")) == QLatin1String("p2")) {
                QJsonObject second = item;
                second.insert(QStringLiteral("id"), QStringLiteral("tone-2"));
                second.insert(QStringLiteral("title"), QStringLiteral("Second tone"));
                body = QJsonDocument(QJsonObject{{QStringLiteral("items"), QJsonArray{second}}, {QStringLiteral("quota"), quota}}).toJson(QJsonDocument::Compact);
            } else {
                body = QJsonDocument(QJsonObject{{QStringLiteral("items"), QJsonArray{item}}, {QStringLiteral("quota"), quota},
                                                 {QStringLiteral("nextCursor"), QStringLiteral("p2")}}).toJson(QJsonDocument::Compact);
            }
        } else if (path == QLatin1String("/api/v1/marketplace/installs") && method == "POST") {
            ++downloadsPosted;
            const QJsonObject posted = QJsonDocument::fromJson(buf.mid(headerEnd + 4, contentLength)).object();
            if (posted.value(QStringLiteral("itemId")).toString() == QLatin1String("tone-2")) {
                status = 404;
                body = QJsonDocument(QJsonObject{{QStringLiteral("code"), QStringLiteral("not_found")}, {QStringLiteral("detail"), QStringLiteral("gone")}}).toJson(QJsonDocument::Compact);
            } else {
                status = 201;
                body = QJsonDocument(readyJob).toJson(QJsonDocument::Compact);
            }
        } else if (path == QLatin1String("/file/tone.wav")) {
            type = "audio/wav";
            body = wav;
        } else {
            status = 404;
            body = QJsonDocument(QJsonObject{{QStringLiteral("code"), QStringLiteral("not_found")}, {QStringLiteral("detail"), QStringLiteral("no such route")}}).toJson(QJsonDocument::Compact);
        }
        QByteArray response = "HTTP/1.1 " + QByteArray::number(status) + (status == 200 ? " OK" : status == 201 ? " Created" : " Not Found")
                              + "\r\nContent-Type: " + type + "\r\nContent-Length: " + QByteArray::number(body.size())
                              + "\r\nConnection: close\r\n\r\n" + body;
        sock->setProperty("buf", QByteArray());
        sock->write(response);
        sock->flush();
        sock->disconnectFromHost();
    }
};

} // namespace

namespace {

// Everything the market toolbox needs, built the way the app builds it, minus the QML.
struct MarketRig
{
    explicit MarketRig(AssetLibrary &library)
        : manifest(nullptr, nullptr, cacheDir.path())
        , router(&stock, &assets, &sfx, &community, DownloadCenter::instance())
    {
        stock.setAssetLibrary(&library);
    }

    McpMarketContext context() { return {&manifest, &router, DownloadCenter::instance(), &stock}; }

    QTemporaryDir cacheDir;
    StockInstaller stock;
    DriftAssetStore assets;
    SfxLibrary sfx;
    CommunityInstaller community;
    MarketplaceManifest manifest;
    MarketInstallRouter router;
};

QJsonObject apply1(drift::mcp::McpDispatcher &dispatcher, const char *tool, const QJsonObject &args = {})
{
    return dispatcher.applyOne(QLatin1String(tool), args);
}

QString dump(const QJsonObject &o)
{
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

} // namespace

void McpTest::marketOpsNeedConfiguredService()
{
    QStandardPaths::setTestModeEnabled(true);
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    QJsonObject reply = dispatcher.applyOne(QStringLiteral("market_search"), {{QStringLiteral("q"), QStringLiteral("x")}});
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("market_unavailable"));
    reply = dispatcher.applyOne(QStringLiteral("market_status"), {});
    QVERIFY(reply.value(QStringLiteral("ok")).toBool());
    QVERIFY(!reply.value(QStringLiteral("configured")).toBool());

    qputenv("DRIFT_MARKET_API_URL", "http://127.0.0.1:9/api/v1");
    const auto unset = qScopeGuard([] { qunsetenv("DRIFT_MARKET_API_URL"); });
    MarketRig rig(library);
    state.setMarketplace(rig.context());

    reply = dispatcher.applyOne(QStringLiteral("market_status"), {});
    QVERIFY(reply.value(QStringLiteral("configured")).toBool());
}

void McpTest::marketStatusAndSectionSearch()
{
    QStandardPaths::setTestModeEnabled(true);
    FakeMarket fake;
    QVERIFY(fake.start());
    qputenv("DRIFT_MARKET_API_URL", (fake.base() + QStringLiteral("/api/v1")).toUtf8());
    const auto unset = qScopeGuard([] { qunsetenv("DRIFT_MARKET_API_URL"); });

    AssetLibrary library;
    AppController state(&library);
    MarketRig rig(library);
    state.setMarketplace(rig.context());
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject status = apply1(dispatcher, "market_status", {{QStringLiteral("refresh"), true}, {QStringLiteral("layout"), true}});
    QVERIFY2(status.value(QStringLiteral("ok")).toBool(), qPrintable(dump(status)));
    QVERIFY(status.value(QStringLiteral("configured")).toBool());
    QVERIFY(!status.value(QStringLiteral("offline")).toBool());
    QVERIFY(status.value(QStringLiteral("features")).toObject().value(QStringLiteral("previews")).toBool());
    const QJsonArray sources = status.value(QStringLiteral("sources")).toArray();
    QCOMPARE(sources.size(), 1);
    QCOMPARE(sources.at(0).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("stock.audio"));
    QCOMPARE(sources.at(0).toObject().value(QStringLiteral("categories")).toArray().at(0).toObject().value(QStringLiteral("id")).toString(),
             QStringLiteral("sfx"));
    const QJsonObject page = status.value(QStringLiteral("pages")).toArray().at(0).toObject();
    QCOMPARE(page.value(QStringLiteral("id")).toString(), QStringLiteral("audio"));
    const QJsonObject section = page.value(QStringLiteral("sections")).toArray().at(0).toObject();
    QCOMPARE(section.value(QStringLiteral("id")).toString(), QStringLiteral("browser"));
    QCOMPARE(section.value(QStringLiteral("source")).toString(), QStringLiteral("stock.audio"));

    const QJsonObject plain = apply1(dispatcher, "market_status");
    QVERIFY(!plain.contains(QStringLiteral("pages")));
    const QJsonObject one = apply1(dispatcher, "market_status", {{QStringLiteral("source"), QStringLiteral("stock.audio")}});
    QCOMPARE(one.value(QStringLiteral("sources")).toArray().size(), 1);
    QCOMPARE(one.value(QStringLiteral("sources")).toArray().at(0).toObject().value(QStringLiteral("label")).toString(), QStringLiteral("Audio"));
    QCOMPARE(apply1(dispatcher, "market_status", {{QStringLiteral("source"), QStringLiteral("nope")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));

    const QJsonObject bySection = apply1(dispatcher, "market_search", {{QStringLiteral("section"), QStringLiteral("audio/browser")}});
    QVERIFY2(bySection.value(QStringLiteral("ok")).toBool(), qPrintable(dump(bySection)));
    QCOMPARE(bySection.value(QStringLiteral("source")).toString(), QStringLiteral("stock.audio"));
    QCOMPARE(fake.lastSort, QStringLiteral("popular"));
    const QJsonObject row = bySection.value(QStringLiteral("items")).toArray().at(0).toObject();
    QCOMPARE(row.value(QStringLiteral("id")).toString(), QStringLiteral("tone-1"));
    QCOMPARE(row.value(QStringLiteral("kind")).toString(), QStringLiteral("audio"));
    QCOMPARE(row.value(QStringLiteral("dur")).toDouble(), 1.0);
    QCOMPARE(row.value(QStringLiteral("by")).toString(), QStringLiteral("Drift"));
    QCOMPARE(row.value(QStringLiteral("variants")).toInt(), 1);
    QVERIFY(row.value(QStringLiteral("tags")).isArray());
    QVERIFY(!row.value(QStringLiteral("thumb")).toString().isEmpty());
    QVERIFY(!row.value(QStringLiteral("installed")).toBool());

    const QJsonObject overridden = apply1(dispatcher, "market_search", {{QStringLiteral("section"), QStringLiteral("audio/browser")}, {QStringLiteral("sort"), QStringLiteral("newest")}});
    QVERIFY(overridden.value(QStringLiteral("ok")).toBool());
    QCOMPARE(fake.lastSort, QStringLiteral("newest"));

    QCOMPARE(apply1(dispatcher, "market_search", {{QStringLiteral("section"), QStringLiteral("audio/missing")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QCOMPARE(apply1(dispatcher, "market_search", {{QStringLiteral("q"), QStringLiteral("x")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
    QCOMPARE(apply1(dispatcher, "market_search", {{QStringLiteral("source"), QStringLiteral("stock.hologram")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QCOMPARE(apply1(dispatcher, "market_search", {{QStringLiteral("type"), QStringLiteral("hologram")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));

    const QJsonObject limited = apply1(dispatcher, "market_search", {{QStringLiteral("source"), QStringLiteral("stock.audio")}, {QStringLiteral("q"), QStringLiteral("limited")}});
    QVERIFY(!limited.value(QStringLiteral("ok")).toBool());
    QCOMPARE(limited.value(QStringLiteral("error")).toString(), QStringLiteral("rate_limited"));

    const QJsonObject item = apply1(dispatcher, "market_item", {{QStringLiteral("source"), QStringLiteral("stock.audio")}, {QStringLiteral("id"), QStringLiteral("tone-1")}});
    QVERIFY2(item.value(QStringLiteral("ok")).toBool(), qPrintable(dump(item)));
    const QJsonObject full = item.value(QStringLiteral("item")).toObject();
    QCOMPARE(full.value(QStringLiteral("description")).toString(), QStringLiteral("A plain 440 Hz tone"));
    QCOMPARE(full.value(QStringLiteral("web_url")).toString(), QStringLiteral("https://example.test/tone-1"));
    QCOMPARE(full.value(QStringLiteral("variants")).toArray().at(0).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("wav"));
}

void McpTest::marketSearchPagesWithMore()
{
    QStandardPaths::setTestModeEnabled(true);
    FakeMarket fake;
    QVERIFY(fake.start());
    qputenv("DRIFT_MARKET_API_URL", (fake.base() + QStringLiteral("/api/v1")).toUtf8());
    const auto unset = qScopeGuard([] { qunsetenv("DRIFT_MARKET_API_URL"); });

    AssetLibrary library;
    AppController state(&library);
    MarketRig rig(library);
    state.setMarketplace(rig.context());
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(apply1(dispatcher, "market_status", {{QStringLiteral("refresh"), true}}).value(QStringLiteral("ok")).toBool());

    const QJsonObject source{{QStringLiteral("source"), QStringLiteral("stock.audio")}};
    QJsonObject firstArgs = source;
    firstArgs.insert(QStringLiteral("q"), QStringLiteral("tone"));
    const QJsonObject first = apply1(dispatcher, "market_search", firstArgs);
    QVERIFY2(first.value(QStringLiteral("ok")).toBool(), qPrintable(dump(first)));
    QCOMPARE(first.value(QStringLiteral("items")).toArray().size(), 1);
    QVERIFY(first.value(QStringLiteral("has_more")).toBool());
    QCOMPARE(first.value(QStringLiteral("next_cursor")).toString(), QStringLiteral("p2"));
    QCOMPARE(first.value(QStringLiteral("offset")).toInt(), 0);
    QCOMPARE(first.value(QStringLiteral("quota")).toObject().value(QStringLiteral("remaining")).toInt(), 4);

    QJsonObject moreArgs = source;
    moreArgs.insert(QStringLiteral("more"), true);
    const QJsonObject second = apply1(dispatcher, "market_search", moreArgs);
    QVERIFY2(second.value(QStringLiteral("ok")).toBool(), qPrintable(dump(second)));
    QCOMPARE(second.value(QStringLiteral("offset")).toInt(), 1);
    QCOMPARE(second.value(QStringLiteral("items")).toArray().size(), 1);
    QCOMPARE(second.value(QStringLiteral("items")).toArray().at(0).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("tone-2"));
    QVERIFY(!second.value(QStringLiteral("has_more")).toBool());
    QVERIFY(!second.contains(QStringLiteral("next_cursor")));
    QCOMPARE(apply1(dispatcher, "market_search", moreArgs).value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));

    QJsonObject cursorArgs = source;
    cursorArgs.insert(QStringLiteral("cursor"), QStringLiteral("p2"));
    const QJsonObject resumed = apply1(dispatcher, "market_search", cursorArgs);
    QVERIFY2(resumed.value(QStringLiteral("ok")).toBool(), qPrintable(dump(resumed)));
    QCOMPARE(resumed.value(QStringLiteral("items")).toArray().at(0).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("tone-2"));

    const QJsonObject alias = apply1(dispatcher, "market_search", {{QStringLiteral("type"), QStringLiteral("audio")}});
    QCOMPARE(alias.value(QStringLiteral("source")).toString(), QStringLiteral("stock.audio"));
}

void McpTest::marketPreviewReturnsRawImage()
{
    QStandardPaths::setTestModeEnabled(true);
    FakeMarket fake;
    QVERIFY(fake.start());
    qputenv("DRIFT_MARKET_API_URL", (fake.base() + QStringLiteral("/api/v1")).toUtf8());
    const auto unset = qScopeGuard([] { qunsetenv("DRIFT_MARKET_API_URL"); });

    AssetLibrary library;
    AppController state(&library);
    MarketRig rig(library);
    state.setMarketplace(rig.context());
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(apply1(dispatcher, "market_status", {{QStringLiteral("refresh"), true}}).value(QStringLiteral("ok")).toBool());
    // The item cache outlives a test, so list again to pick up this server's thumbnail URL.
    QVERIFY(apply1(dispatcher, "market_search", {{QStringLiteral("source"), QStringLiteral("stock.audio")}}).value(QStringLiteral("ok")).toBool());

    const QJsonObject args{{QStringLiteral("source"), QStringLiteral("stock.audio")}, {QStringLiteral("id"), QStringLiteral("tone-1")}};
    const QJsonObject raw = apply1(dispatcher, "market_preview", args);
    QVERIFY2(drift::mcp::isRawResult(raw), qPrintable(dump(raw)));
    QVERIFY(!raw.value(QStringLiteral("isError")).toBool());
    const QJsonArray content = raw.value(QStringLiteral("content")).toArray();
    QCOMPARE(content.size(), 2);
    const QJsonObject meta = QJsonDocument::fromJson(content.at(0).toObject().value(QStringLiteral("text")).toString().toUtf8()).object();
    QCOMPARE(meta.value(QStringLiteral("mime")).toString(), QStringLiteral("image/png"));
    QCOMPARE(meta.value(QStringLiteral("w")).toInt(), 32);
    QCOMPARE(meta.value(QStringLiteral("h")).toInt(), 16);
    QVERIFY(QFile::exists(meta.value(QStringLiteral("path")).toString()));
    QCOMPARE(content.at(1).toObject().value(QStringLiteral("type")).toString(), QStringLiteral("image"));
    QCOMPARE(content.at(1).toObject().value(QStringLiteral("mimeType")).toString(), QStringLiteral("image/jpeg"));
    QVERIFY(!content.at(1).toObject().value(QStringLiteral("data")).toString().isEmpty());

    QJsonObject metaOnly = args;
    metaOnly.insert(QStringLiteral("image"), false);
    const QJsonObject plain = apply1(dispatcher, "market_preview", metaOnly);
    QVERIFY(!drift::mcp::isRawResult(plain));
    QVERIFY(plain.value(QStringLiteral("ok")).toBool());
    QCOMPARE(plain.value(QStringLiteral("path")).toString(), meta.value(QStringLiteral("path")).toString());

    QJsonObject noPreview = args;
    noPreview.insert(QStringLiteral("what"), QStringLiteral("preview"));
    QCOMPARE(apply1(dispatcher, "market_preview", noPreview).value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));

    const QJsonObject batched = dispatcher.apply(
        {{QStringLiteral("ops"), QJsonArray{QJsonObject{{QStringLiteral("tool"), QStringLiteral("market_preview")}, {QStringLiteral("args"), args}}}}});
    QVERIFY(!batched.value(QStringLiteral("ok")).toBool());
    QCOMPARE(batched.value(QStringLiteral("failed")).toObject().value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
}

void McpTest::marketInstallPlacesAsOneUndoStep()
{
    QStandardPaths::setTestModeEnabled(true);
    FakeMarket fake;
    QVERIFY(fake.start());
    qputenv("DRIFT_MARKET_API_URL", (fake.base() + QStringLiteral("/api/v1")).toUtf8());
    const auto unset = qScopeGuard([] { qunsetenv("DRIFT_MARKET_API_URL"); });

    AssetLibrary library;
    AppController state(&library);
    MarketRig rig(library);
    state.setMarketplace(rig.context());
    drift::mcp::McpDispatcher dispatcher(&state);
    DownloadCenter::instance()->clearFinished();
    QVERIFY(apply1(dispatcher, "market_status", {{QStringLiteral("refresh"), true}}).value(QStringLiteral("ok")).toBool());

    const QJsonObject item{{QStringLiteral("source"), QStringLiteral("stock.audio")}, {QStringLiteral("id"), QStringLiteral("tone-1")}};
    const auto historyTotal = [&] { return apply1(dispatcher, "list_history").value(QStringLiteral("total")).toInt(); };

    QJsonObject lone = item;
    lone.insert(QStringLiteral("place"), QJsonObject{{QStringLiteral("at"), 0}});
    QCOMPARE(apply1(dispatcher, "market_install", lone).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(fake.downloadsPosted, 0);

    QJsonObject relative = item;
    relative.insert(QStringLiteral("dir"), QStringLiteral("relative/dir"));
    QCOMPARE(apply1(dispatcher, "market_install", relative).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    // A job the service refuses is a failure, not {ok:true}.
    QVERIFY(apply1(dispatcher, "market_search", {{QStringLiteral("source"), QStringLiteral("stock.audio")}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(apply1(dispatcher, "market_search", {{QStringLiteral("source"), QStringLiteral("stock.audio")}, {QStringLiteral("more"), true}}).value(QStringLiteral("ok")).toBool());
    const QJsonObject failed = apply1(dispatcher, "market_install", {{QStringLiteral("source"), QStringLiteral("stock.audio")}, {QStringLiteral("id"), QStringLiteral("tone-2")}, {QStringLiteral("wait"), 30}});
    QVERIFY2(!failed.value(QStringLiteral("ok")).toBool(), qPrintable(dump(failed)));
    QCOMPARE(failed.value(QStringLiteral("job")).toObject().value(QStringLiteral("status")).toString(), QStringLiteral("failed"));
    QVERIFY(!failed.value(QStringLiteral("error")).toString().isEmpty());
    DownloadCenter::instance()->clearFinished();

    const int before = historyTotal();
    QJsonObject placing = item;
    placing.insert(QStringLiteral("wait"), 30);
    placing.insert(QStringLiteral("place"), QJsonObject{{QStringLiteral("at"), 0}});
    const QJsonObject reply = apply1(dispatcher, "market_install", placing);
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(dump(reply)));
    const QJsonObject result = reply.value(QStringLiteral("result")).toObject();
    const QString asset = result.value(QStringLiteral("asset")).toString();
    QVERIFY(!asset.isEmpty());
    QCOMPARE(reply.value(QStringLiteral("job")).toObject().value(QStringLiteral("status")).toString(), QStringLiteral("done"));
    QVERIFY(!reply.value(QStringLiteral("clip")).toString().isEmpty());
    QCOMPARE(reply.value(QStringLiteral("requested")).toDouble(), 0.0);
    QVERIFY(reply.contains(QStringLiteral("placed")));
    QCOMPARE(historyTotal() - before, 1);
    QCOMPARE(fake.downloadsPosted, 2);

    bool inBin = false;
    for (const QJsonValue &v : apply1(dispatcher, "list_assets").value(QStringLiteral("assets")).toArray())
        inBin = inBin || v.toObject().value(QStringLiteral("id")).toString() == asset;
    QVERIFY(inBin);
    QVERIFY(QFile::exists(result.value(QStringLiteral("path")).toString()));

    const QJsonObject done = apply1(dispatcher, "market_search", {{QStringLiteral("source"), QStringLiteral("stock.audio")}});
    QVERIFY(done.value(QStringLiteral("items")).toArray().at(0).toObject().value(QStringLiteral("installed")).toBool());

    QFile::remove(result.value(QStringLiteral("path")).toString());
    DownloadCenter::instance()->clearFinished();
}

void McpTest::marketDownloadsListInjectedJobs()
{
    QStandardPaths::setTestModeEnabled(true);
    AssetLibrary library;
    AppController state(&library);
    MarketRig rig(library);
    state.setMarketplace(rig.context());
    drift::mcp::McpDispatcher dispatcher(&state);
    DownloadCenter *center = DownloadCenter::instance();
    center->clearFinished();
    const auto cleanup = qScopeGuard([center] {
        DownloadCenter::Job stop;
        stop.id = QStringLiteral("addon:demo");
        stop.kind = QStringLiteral("addon");
        stop.status = QStringLiteral("cancelled");
        center->upsert(stop);
        center->clearFinished();
    });

    DownloadCenter::Job addon;
    addon.id = QStringLiteral("addon:demo");
    addon.kind = QStringLiteral("addon");
    addon.title = QStringLiteral("Demo addon");
    addon.status = QStringLiteral("downloading");
    addon.progress = 0.4;
    addon.cancellable = true;
    center->upsert(addon);
    DownloadCenter::Job update;
    update.id = QStringLiteral("update");
    update.kind = QStringLiteral("update");
    update.title = QStringLiteral("Drift update");
    update.status = QStringLiteral("failed");
    update.error = QStringLiteral("boom");
    update.retryable = true;
    center->upsert(update);

    const QJsonObject all = apply1(dispatcher, "market_downloads");
    QVERIFY2(all.value(QStringLiteral("ok")).toBool(), qPrintable(dump(all)));
    QCOMPARE(all.value(QStringLiteral("n")).toInt(), 2);
    QCOMPARE(all.value(QStringLiteral("active")).toInt(), 1);
    QJsonObject addonRow;
    for (const QJsonValue &v : all.value(QStringLiteral("jobs")).toArray()) {
        if (v.toObject().value(QStringLiteral("kind")).toString() == QLatin1String("addon"))
            addonRow = v.toObject();
    }
    QCOMPARE(addonRow.value(QStringLiteral("id")).toString(), QStringLiteral("addon:demo"));
    QCOMPARE(addonRow.value(QStringLiteral("status")).toString(), QStringLiteral("downloading"));
    QVERIFY(addonRow.value(QStringLiteral("cancellable")).toBool());

    const QJsonObject onlyUpdate = apply1(dispatcher, "market_downloads", {{QStringLiteral("kind"), QStringLiteral("update")}});
    QCOMPARE(onlyUpdate.value(QStringLiteral("n")).toInt(), 1);
    const QJsonObject updateRow = onlyUpdate.value(QStringLiteral("jobs")).toArray().at(0).toObject();
    QCOMPARE(updateRow.value(QStringLiteral("error")).toString(), QStringLiteral("boom"));
    QVERIFY(updateRow.value(QStringLiteral("retryable")).toBool());

    const QJsonObject downloads = dispatcher.inspect({{QStringLiteral("detail"), true}}).value(QStringLiteral("jobs")).toObject().value(QStringLiteral("downloads")).toObject();
    QCOMPARE(downloads.value(QStringLiteral("active")).toInt(), 1);
    QCOMPARE(downloads.value(QStringLiteral("byKind")).toObject().value(QStringLiteral("addon")).toInt(), 1);

    QCOMPARE(apply1(dispatcher, "market_downloads", {{QStringLiteral("clear"), true}}).value(QStringLiteral("n")).toInt(), 1);
}

void McpTest::marketCancelAndRetryRouteByKind()
{
    QStandardPaths::setTestModeEnabled(true);
    AssetLibrary library;
    AppController state(&library);
    MarketRig rig(library);
    state.setMarketplace(rig.context());
    drift::mcp::McpDispatcher dispatcher(&state);
    DownloadCenter *center = DownloadCenter::instance();
    center->clearFinished();

    QStringList calls;
    center->registerHandler(QStringLiteral("addon"),
                            [&calls](const QString &id) { calls << QStringLiteral("cancel ") + id; },
                            [&calls](const QString &id) { calls << QStringLiteral("retry ") + id; });
    center->registerHandler(QStringLiteral("update"),
                            [&calls](const QString &id) { calls << QStringLiteral("cancel ") + id; },
                            [&calls](const QString &id) { calls << QStringLiteral("retry ") + id; });
    const auto cleanup = qScopeGuard([center] {
        center->registerHandler(QStringLiteral("addon"), {}, {});
        center->registerHandler(QStringLiteral("update"), {}, {});
        DownloadCenter::Job stop;
        stop.id = QStringLiteral("addon:demo");
        stop.kind = QStringLiteral("addon");
        stop.status = QStringLiteral("cancelled");
        center->upsert(stop);
        center->clearFinished();
    });

    DownloadCenter::Job addon;
    addon.id = QStringLiteral("addon:demo");
    addon.kind = QStringLiteral("addon");
    addon.status = QStringLiteral("downloading");
    addon.cancellable = true;
    addon.retryable = true;
    center->upsert(addon);
    DownloadCenter::Job update;
    update.id = QStringLiteral("update");
    update.kind = QStringLiteral("update");
    update.status = QStringLiteral("failed");
    update.retryable = true;
    center->upsert(update);

    QCOMPARE(apply1(dispatcher, "market_cancel_download", {{QStringLiteral("id"), QStringLiteral("nope")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QCOMPARE(apply1(dispatcher, "market_retry_download", {{QStringLiteral("id"), QStringLiteral("nope")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));

    const QJsonObject cancelled = apply1(dispatcher, "market_cancel_download", {{QStringLiteral("id"), QStringLiteral("addon:demo")}});
    QVERIFY2(cancelled.value(QStringLiteral("ok")).toBool(), qPrintable(dump(cancelled)));
    QCOMPARE(cancelled.value(QStringLiteral("job")).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("addon:demo"));
    QCOMPARE(calls, QStringList{QStringLiteral("cancel addon:demo")});

    QCOMPARE(apply1(dispatcher, "market_cancel_download", {{QStringLiteral("id"), QStringLiteral("update")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("conflict"));
    QCOMPARE(apply1(dispatcher, "market_retry_download", {{QStringLiteral("id"), QStringLiteral("addon:demo")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("conflict"));

    const QJsonObject retried = apply1(dispatcher, "market_retry_download", {{QStringLiteral("id"), QStringLiteral("update")}});
    QVERIFY2(retried.value(QStringLiteral("ok")).toBool(), qPrintable(dump(retried)));
    QCOMPARE(calls, (QStringList{QStringLiteral("cancel addon:demo"), QStringLiteral("retry update")}));

    QSignalSpy opened(&rig.manifest, &MarketplaceManifest::openRequested);
    QVERIFY(apply1(dispatcher, "market_open", {{QStringLiteral("tab"), QStringLiteral("downloads")}}).value(QStringLiteral("opened")).toBool());
    QCOMPARE(opened.size(), 1);
    QCOMPARE(opened.at(0).at(1).toString(), QStringLiteral("downloads"));
    QCOMPARE(apply1(dispatcher, "market_open", {{QStringLiteral("page"), QStringLiteral("nowhere")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
}

void McpTest::marketDownloadAliasStillInstalls()
{
    QStandardPaths::setTestModeEnabled(true);
    FakeMarket fake;
    QVERIFY(fake.start());
    qputenv("DRIFT_MARKET_API_URL", (fake.base() + QStringLiteral("/api/v1")).toUtf8());
    const auto unset = qScopeGuard([] { qunsetenv("DRIFT_MARKET_API_URL"); });

    AssetLibrary library;
    AppController state(&library);
    MarketRig rig(library);
    state.setMarketplace(rig.context());
    drift::mcp::McpDispatcher dispatcher(&state);
    DownloadCenter::instance()->clearFinished();

    QVERIFY(drift::mcp::isKnownOp(QStringLiteral("market_download")));
    for (const QJsonValue &tool : drift::mcp::toolboxDirectTools(QStringLiteral("market")))
        QVERIFY(tool.toObject().value(QStringLiteral("name")).toString() != QLatin1String("market_download"));

    const QJsonObject job = apply1(dispatcher, "market_download", {{QStringLiteral("source"), QStringLiteral("stock.audio")}, {QStringLiteral("id"), QStringLiteral("tone-1")}, {QStringLiteral("wait"), 30}});
    QVERIFY2(job.value(QStringLiteral("ok")).toBool(), qPrintable(dump(job)));
    QVERIFY(!job.value(QStringLiteral("result")).toObject().value(QStringLiteral("asset")).toString().isEmpty());
    QCOMPARE(fake.downloadsPosted, 1);
    QFile::remove(job.value(QStringLiteral("result")).toObject().value(QStringLiteral("path")).toString());
    DownloadCenter::instance()->clearFinished();
}

// The detail row of one clip from inspect({clip}).
void McpTest::updateBookmarkKeepsTimeWhenAtOmitted()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(dispatcher.applyOne(QStringLiteral("add_bookmark"), {{QStringLiteral("at"), 4.5}, {QStringLiteral("label"), QStringLiteral("a")}})
                .value(QStringLiteral("ok")).toBool());
    const QJsonObject renamed = dispatcher.applyOne(QStringLiteral("update_bookmark"),
                                                    {{QStringLiteral("index"), 0}, {QStringLiteral("label"), QStringLiteral("b")}});
    QVERIFY2(renamed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(renamed).toJson(QJsonDocument::Compact)));
    QCOMPARE(renamed.value(QStringLiteral("at")).toDouble(), 4.5);
    const QJsonArray marks = dispatcher.inspect({{QStringLiteral("detail"), true}}).value(QStringLiteral("bookmarks")).toArray();
    QCOMPARE(marks.size(), 1);
    QCOMPARE(marks.at(0).toObject().value(QStringLiteral("at")).toDouble(), 4.5);
    QCOMPARE(marks.at(0).toObject().value(QStringLiteral("label")).toString(), QStringLiteral("b"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("update_bookmark"), {{QStringLiteral("index"), 7}, {QStringLiteral("label"), QStringLiteral("c")}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
}

// The "read the mask from inspect, merge, send it back" workflow the description prescribes must
// validate: inspect emits points as {x,y} objects.
void McpTest::setMaskRoundTripsFreeformPoints()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject added = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("m")}, {QStringLiteral("at"), 0.0}});
    const QString id = added.value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());
    QJsonObject r = dispatcher.applyOne(QStringLiteral("set_mask"),
                                        {{QStringLiteral("clip"), id},
                                         {QStringLiteral("mask"), QJsonObject{{QStringLiteral("shape"), QStringLiteral("freeform")},
                                                                              {QStringLiteral("points"), QJsonArray{QJsonArray{0.1, 0.1}, QJsonArray{0.9, 0.1}, QJsonArray{0.5, 0.9}}}}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QJsonObject mask = inspectRow(dispatcher, id).value(QStringLiteral("mask")).toObject();
    QCOMPARE(mask.value(QStringLiteral("points")).toArray().size(), 3);
    QVERIFY(mask.value(QStringLiteral("points")).toArray().at(0).isObject());
    mask.remove(QStringLiteral("animated"));
    mask.remove(QStringLiteral("pathKeyCount"));
    mask.remove(QStringLiteral("keyframes"));
    mask.insert(QStringLiteral("invert"), true);
    r = dispatcher.applyOne(QStringLiteral("set_mask"), {{QStringLiteral("clip"), id}, {QStringLiteral("mask"), mask}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QVERIFY2(!r.contains(QStringLiteral("ignored")), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const QVariantMap after = drift::json::toVariant(state.clipAt(state.selectedTrack(), state.selectedClip()).mask).toMap();
    QVERIFY(after.value(QStringLiteral("invert")).toBool());
    QCOMPARE(after.value(QStringLiteral("points")).toList().size(), 3);
    QCOMPARE(after.value(QStringLiteral("shape")).toString(), QStringLiteral("freeform"));
}

// The older [x, y] pair form of a point still parses, so an agent already sending it keeps working;
// it becomes a corner with named fields.
void McpTest::setMaskAcceptsPointPairs()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString id = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("m")}, {QStringLiteral("at"), 0.0}})
                           .value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());
    const QJsonObject r = dispatcher.applyOne(QStringLiteral("set_mask"),
                                              {{QStringLiteral("clip"), id},
                                               {QStringLiteral("mask"), QJsonObject{{QStringLiteral("shape"), QStringLiteral("freeform")},
                                                                                    {QStringLiteral("points"), QJsonArray{QJsonArray{0.25, 0.25}, QJsonArray{0.75, 0.25}, QJsonArray{0.5, 0.75}}}}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const QJsonArray points = inspectRow(dispatcher, id).value(QStringLiteral("mask")).toObject().value(QStringLiteral("points")).toArray();
    QCOMPARE(points.size(), 3);
    QCOMPARE(points.at(0).toObject().value(QStringLiteral("x")).toDouble(), 0.25);
    QCOMPARE(points.at(0).toObject().value(QStringLiteral("y")).toDouble(), 0.25);
    QCOMPARE(points.at(0).toObject().value(QStringLiteral("mode")).toString(), QStringLiteral("corner"));
}

// Two video tracks: a 3 s title at 1 s on top, a 6 s video under it.
static void addTitleOverVideo(AppController &state)
{
    state.project()->tracks().clear();
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip text;
    text.id = QStringLiteral("title"); text.type = drift::ClipType::Text; text.name = QStringLiteral("Big Title");
    text.timelineStart = drift::secondsToUs(1.0); text.timelineDuration = drift::secondsToUs(3.0); text.srcOut = text.timelineDuration;
    state.project()->tracks()[0].clips.append(text);
    drift::Clip under;
    under.id = QStringLiteral("under"); under.type = drift::ClipType::Video;
    under.timelineDuration = drift::secondsToUs(6.0); under.srcOut = under.timelineDuration;
    state.project()->tracks()[1].clips.append(under);
    state.project()->ensureTrackIds();
}

static QJsonObject compactRow(drift::mcp::McpDispatcher &dispatcher, const QString &clip)
{
    const QJsonArray tracks = dispatcher.inspect({{QStringLiteral("clips"), true}}).value(QStringLiteral("tracks")).toArray();
    for (const QJsonValue &t : tracks)
        for (const QJsonValue &row : t.toObject().value(QStringLiteral("items")).toArray())
            if (row.toObject().value(QStringLiteral("id")).toString() == clip)
                return row.toObject();
    return {};
}

static const drift::Clip *findClip(const drift::Project &p, const QString &id)
{
    for (const drift::Track &track : p.tracks())
        for (const drift::Clip &clip : track.clips)
            if (clip.id == id)
                return &clip;
    return nullptr;
}

static bool hasCompositeAsset(const drift::Project &p)
{
    for (const drift::MediaAsset &asset : p.assets())
        if (asset.kind == drift::MediaKind::Composite)
            return true;
    return false;
}

void McpTest::useAsMaskMovesClipsIntoALiveMask()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    addTitleOverVideo(state);
    // An unlinked audio clip on its own track, for the type_mismatch refusal below.
    state.project()->tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip aud;
    aud.id = QStringLiteral("aud"); aud.type = drift::ClipType::Audio;
    aud.timelineDuration = drift::secondsToUs(2.0); aud.srcOut = aud.timelineDuration;
    state.project()->tracks().last().clips.append(aud);
    // A linked audio partner of the title: it moves into the composite with it.
    drift::Clip partner = aud;
    partner.id = QStringLiteral("partner");
    partner.linkedClipId = QStringLiteral("title");
    partner.timelineStart = drift::secondsToUs(1.0);
    partner.timelineDuration = drift::secondsToUs(3.0); partner.srcOut = partner.timelineDuration;
    state.project()->tracks().last().clips.append(partner);
    state.project()->tracks()[0].clips[0].linkedClipId = QStringLiteral("partner");
    state.project()->ensureTrackIds();

    const QJsonObject r = dispatcher.applyOne(QStringLiteral("use_as_mask"), {{QStringLiteral("clips"), QJsonArray{QStringLiteral("title")}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const QString sequence = r.value(QStringLiteral("sequence")).toString();
    const QString assetId = r.value(QStringLiteral("asset")).toString();
    const QString maskId = r.value(QStringLiteral("mask_clip")).toString();
    QVERIFY(!sequence.isEmpty());
    QVERIFY(!assetId.isEmpty());
    QVERIFY(!maskId.isEmpty());
    QVERIFY(state.project()->hasSequence(sequence));
    const drift::MediaAsset *asset = state.project()->asset(assetId);
    QVERIFY(asset);
    QCOMPARE(asset->kind, drift::MediaKind::Composite);
    QCOMPARE(asset->sequenceId, sequence);
    QCOMPARE(asset->name, QStringLiteral("Big Title mask"));

    const drift::Clip *mask = findClip(*state.project(), maskId);
    QVERIFY(mask);
    QCOMPARE(mask->adjustmentKind, drift::AdjustmentKind::Mask);
    QCOMPARE(mask->mask.shape, drift::MaskShape::Sequence);
    QCOMPARE(mask->mask.sequenceId, sequence);
    QCOMPARE(mask->mask.mediaChannel, drift::MaskMediaChannel::Alpha);
    QCOMPARE(mask->timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(mask->timelineDuration, drift::secondsToUs(3.0));
    QVERIFY(!findClip(*state.project(), QStringLiteral("title")));
    QVERIFY(r.value(QStringLiteral("removed_clips")).toArray().contains(QStringLiteral("title")));
    QVERIFY(!findClip(*state.project(), QStringLiteral("partner")));
    QVERIFY(r.value(QStringLiteral("removed_clips")).toArray().contains(QStringLiteral("partner")));

    // set_mask round trip on the mask clip: the whole mask back, one field changed, stays live.
    QJsonObject whole = inspectRow(dispatcher, maskId).value(QStringLiteral("mask")).toObject();
    whole.remove(QStringLiteral("animated"));
    whole.remove(QStringLiteral("pathKeyCount"));
    whole.remove(QStringLiteral("keyframes"));
    whole.insert(QStringLiteral("mediaChannel"), QStringLiteral("luma"));
    const QJsonObject set = dispatcher.applyOne(QStringLiteral("set_mask"), {{QStringLiteral("clip"), maskId}, {QStringLiteral("mask"), whole}});
    QVERIFY2(set.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(set).toJson(QJsonDocument::Compact)));
    QVERIFY2(!set.contains(QStringLiteral("ignored")), qPrintable(QJsonDocument(set).toJson(QJsonDocument::Compact)));
    mask = findClip(*state.project(), maskId);
    QCOMPARE(mask->mask.shape, drift::MaskShape::Sequence);
    QCOMPARE(mask->mask.sequenceId, sequence);
    QCOMPARE(mask->mask.mediaChannel, drift::MaskMediaChannel::Luma);

    QCOMPARE(compactRow(dispatcher, maskId).value(QStringLiteral("sequenceId")).toString(), sequence);
    const QJsonObject detail = inspectRow(dispatcher, maskId);
    QCOMPARE(detail.value(QStringLiteral("sequenceId")).toString(), sequence);
    QCOMPARE(detail.value(QStringLiteral("mask")).toObject().value(QStringLiteral("sequenceId")).toString(), sequence);

    const QJsonArray composites = dispatcher.applyOne(QStringLiteral("list_composites"), {}).value(QStringLiteral("composites")).toArray();
    QCOMPARE(composites.size(), 1);
    QCOMPARE(composites.at(0).toObject().value(QStringLiteral("sequence")).toString(), sequence);

    // The new timeline holds the title; main comes back.
    QVERIFY(dispatcher.applyOne(QStringLiteral("open_composite"), {{QStringLiteral("sequence"), sequence}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!compactRow(dispatcher, QStringLiteral("title")).isEmpty());
    QVERIFY(!compactRow(dispatcher, QStringLiteral("partner")).isEmpty());
    // Off the main timeline the op refuses.
    QJsonObject nested = dispatcher.applyOne(QStringLiteral("use_as_mask"), {{QStringLiteral("clips"), QJsonArray{QStringLiteral("title")}}});
    QCOMPARE(nested.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(nested.value(QStringLiteral("detail")).toString().contains(QStringLiteral("main timeline")));
    QVERIFY(dispatcher.applyOne(QStringLiteral("open_composite"), {{QStringLiteral("main"), true}}).value(QStringLiteral("ok")).toBool());

    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());   // set_mask
    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());   // use_as_mask
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).id, QStringLiteral("title"));
    QVERIFY(findClip(*state.project(), QStringLiteral("partner")));
    QVERIFY(state.project()->sequenceIds().isEmpty());
    QVERIFY(!hasCompositeAsset(*state.project()));

    auto refusal = [&](const QJsonArray &clips) {
        return dispatcher.applyOne(QStringLiteral("use_as_mask"), {{QStringLiteral("clips"), clips}}).value(QStringLiteral("error")).toString();
    };
    QCOMPARE(refusal({QStringLiteral("under")}), QStringLiteral("bad_args"));
    QCOMPARE(refusal({QStringLiteral("nope")}), QStringLiteral("not_found"));
    QCOMPARE(refusal({}), QStringLiteral("bad_args"));
    QCOMPARE(refusal({QStringLiteral("aud")}), QStringLiteral("type_mismatch"));
    state.project()->tracks()[0].clips[0].sequenceId = QStringLiteral("nested");
    QCOMPARE(refusal({QStringLiteral("title")}), QStringLiteral("type_mismatch"));
    state.project()->tracks()[0].clips[0].sequenceId.clear();
}

void McpTest::useAsMaskInApplyAtomicAndDryRun()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    addTitleOverVideo(state);
    const int steps = int(state.undoHistory().size());

    QJsonObject reply = dispatcher.apply(
        {{QStringLiteral("atomic"), true},
         {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("use_as_mask"), {{QStringLiteral("clips"), QJsonArray{QStringLiteral("title")}}}),
                                            op(QStringLiteral("set_duration"), {{QStringLiteral("clip"), QStringLiteral("nope")}, {QStringLiteral("duration"), 1.0}})}}});
    QCOMPARE(reply.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(reply.value(QStringLiteral("rolled_back")).toBool(), true);
    QVERIFY(findClip(*state.project(), QStringLiteral("title")));
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QVERIFY(state.project()->sequenceIds().isEmpty());
    QVERIFY(!hasCompositeAsset(*state.project()));
    QCOMPARE(int(state.undoHistory().size()), steps);

    reply = dispatcher.apply({{QStringLiteral("dry_run"), true},
                              {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("use_as_mask"), {{QStringLiteral("clips"), QJsonArray{QStringLiteral("nope")}}})}}});
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("dry_run_failed"));
    QCOMPARE(reply.value(QStringLiteral("problems")).toArray().at(0).toObject().value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));

    // A locked track refuses the edit after the controller call: apply_failed, nothing changed.
    state.project()->tracks()[0].locked = true;
    const QJsonObject refused = dispatcher.applyOne(QStringLiteral("use_as_mask"), {{QStringLiteral("clips"), QJsonArray{QStringLiteral("title")}}});
    QCOMPARE(refused.value(QStringLiteral("error")).toString(), QStringLiteral("apply_failed"));
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).id, QStringLiteral("title"));
    QVERIFY(state.project()->sequenceIds().isEmpty());
    QVERIFY(!hasCompositeAsset(*state.project()));
    QCOMPARE(int(state.undoHistory().size()), steps);
    state.project()->tracks()[0].locked = false;

    reply = dispatcher.apply({{QStringLiteral("ops"), QJsonArray{op(QStringLiteral("use_as_mask"), {{QStringLiteral("clips"), QJsonArray{QStringLiteral("title")}}})}}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson(QJsonDocument::Compact)));
    QCOMPARE(int(state.undoHistory().size()), steps + 1);
}

void McpTest::convertClipToMaskMakesALaneMatte()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    addTitleOverVideo(state);
    drift::Clip &top = state.project()->tracks()[0].clips[0];
    top.id = QStringLiteral("top"); top.type = drift::ClipType::Video; top.name = QStringLiteral("shot");
    top.path = QStringLiteral("/nonexistent/shot.mp4");
    top.timelineStart = drift::secondsToUs(1.0); top.timelineDuration = drift::secondsToUs(2.0);
    top.srcIn = drift::secondsToUs(1.5); top.srcOut = top.srcIn + top.timelineDuration;

    const QJsonObject r = dispatcher.applyOne(QStringLiteral("convert_clip_to_mask"), {{QStringLiteral("clip"), QStringLiteral("top")}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const drift::Clip *mask = findClip(*state.project(), r.value(QStringLiteral("mask_clip")).toString());
    QVERIFY(mask);
    QCOMPARE(mask->adjustmentKind, drift::AdjustmentKind::Mask);
    QCOMPARE(mask->mask.shape, drift::MaskShape::Media);
    QCOMPARE(mask->mask.mediaChannel, drift::MaskMediaChannel::Luma);
    QCOMPARE(mask->mask.mediaPath, QStringLiteral("/nonexistent/shot.mp4"));
    QCOMPARE(mask->timelineStart, drift::secondsToUs(1.0));
    QCOMPARE(mask->timelineDuration, drift::secondsToUs(2.0));
    QVERIFY(!findClip(*state.project(), QStringLiteral("top")));
    QVERIFY(r.value(QStringLiteral("removed_clips")).toArray().contains(QStringLiteral("top")));

    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());
    QVERIFY(findClip(*state.project(), QStringLiteral("top")));

    // Locked track: refused after the fact, project and history unchanged.
    const int steps = int(state.undoHistory().size());
    state.project()->tracks()[0].locked = true;
    QCOMPARE(dispatcher.applyOne(QStringLiteral("convert_clip_to_mask"), {{QStringLiteral("clip"), QStringLiteral("top")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("apply_failed"));
    QVERIFY(findClip(*state.project(), QStringLiteral("top")));
    QCOMPARE(int(state.undoHistory().size()), steps);
    state.project()->tracks()[0].locked = false;

    QJsonObject bad = dispatcher.applyOne(QStringLiteral("convert_clip_to_mask"), {{QStringLiteral("clip"), QStringLiteral("under")}});
    QCOMPARE(bad.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(!bad.value(QStringLiteral("detail")).toString().isEmpty());   // the blocker text is translated
    state.project()->tracks()[0].clips[0].speed = 2.0;
    bad = dispatcher.applyOne(QStringLiteral("convert_clip_to_mask"), {{QStringLiteral("clip"), QStringLiteral("top")}});
    QCOMPARE(bad.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(!bad.value(QStringLiteral("detail")).toString().isEmpty());
    state.project()->tracks()[0].clips[0].speed = 1.0;
    state.project()->tracks()[0].clips[0].type = drift::ClipType::Text;
    QCOMPARE(dispatcher.applyOne(QStringLiteral("convert_clip_to_mask"), {{QStringLiteral("clip"), QStringLiteral("top")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("type_mismatch"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("convert_clip_to_mask"), {{QStringLiteral("clip"), QStringLiteral("nope")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
}

void McpTest::setMaskKeepsTheAspectLock()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString id = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("m")}, {QStringLiteral("at"), 0.0}})
                           .value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());
    auto setMask = [&](const QJsonObject &mask) {
        return dispatcher.applyOne(QStringLiteral("set_mask"), {{QStringLiteral("clip"), id}, {QStringLiteral("mask"), mask}});
    };
    QVERIFY(setMask({{QStringLiteral("shape"), QStringLiteral("rectangle")}, {QStringLiteral("w"), 0.3}, {QStringLiteral("h"), 0.2}}).value(QStringLiteral("ok")).toBool());
    const QPair<int, int> at = state.mcp()->locateClip(id);
    const drift::ClipRef r = drift::linkedMaskAdjustments(*state.project(), at.first, at.second).constFirst();
    auto locked = [&] { return state.project()->tracks().at(r.trackIndex).clips.at(r.clipIndex).mask.lockAspect; };
    state.masking()->setMaskProperty(r.trackIndex, r.clipIndex, QStringLiteral("lockAspect"), true);
    QVERIFY(locked());

    // Omitted: kept.
    QVERIFY(setMask({{QStringLiteral("shape"), QStringLiteral("ellipse")}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(locked());
    QCOMPARE(state.project()->tracks().at(r.trackIndex).clips.at(r.clipIndex).mask.shape, drift::MaskShape::Ellipse);
    QJsonObject mask = inspectRow(dispatcher, id).value(QStringLiteral("mask")).toObject();
    QVERIFY(mask.value(QStringLiteral("lockAspect")).toBool());

    // The inspect mask sent back as is: accepted, lock unchanged.
    mask.remove(QStringLiteral("animated"));
    mask.remove(QStringLiteral("pathKeyCount"));
    mask.remove(QStringLiteral("keyframes"));
    const QJsonObject back = setMask(mask);
    QVERIFY2(back.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(back).toJson(QJsonDocument::Compact)));
    QVERIFY2(!back.contains(QStringLiteral("ignored")), qPrintable(QJsonDocument(back).toJson(QJsonDocument::Compact)));
    QVERIFY(locked());

    // Explicit false clears it, and detail rows then omit the key.
    QVERIFY(setMask({{QStringLiteral("shape"), QStringLiteral("ellipse")}, {QStringLiteral("lockAspect"), false}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!locked());
    QVERIFY(!inspectRow(dispatcher, id).value(QStringLiteral("mask")).toObject().contains(QStringLiteral("lockAspect")));

    // The inspector path (clipAt's map back through setClipMask) keeps it too.
    state.masking()->setMaskProperty(r.trackIndex, r.clipIndex, QStringLiteral("lockAspect"), true);
    drift::MaskView m = state.clipMaskView(at.first, at.second);
    QVERIFY(m.lockAspect);
    m.invert = true;
    state.setClipMask(at.first, at.second, m);
    QVERIFY(locked());
}

void McpTest::setTransitionKindRejectsUnknownId()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_overlap"), {{QStringLiteral("enabled"), true}}).value(QStringLiteral("ok")).toBool());
    const QJsonObject a = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("A")}, {QStringLiteral("at"), 0.0}});
    const double dur = a.value(QStringLiteral("dur")).toDouble();
    const QJsonObject b = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("B")}, {QStringLiteral("at"), dur}});
    QVERIFY(b.value(QStringLiteral("ok")).toBool());
    // list_transitions rows carry the id add_transition / set_transition_kind take.
    const QJsonObject listed = dispatcher.applyOne(QStringLiteral("list_transitions"), {{QStringLiteral("id"), QStringLiteral("crossfade")}});
    QVERIFY2(listed.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(listed).toJson(QJsonDocument::Compact)));
    QCOMPARE(listed.value(QStringLiteral("transitions")).toArray().at(0).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("crossfade"));
    const QJsonObject added = dispatcher.applyOne(QStringLiteral("add_transition"),
                                                  {{QStringLiteral("clip"), a.value(QStringLiteral("id")).toString()}, {QStringLiteral("kind"), QStringLiteral("crossfade")},
                                                   {QStringLiteral("duration"), 0.5}});
    if (!added.value(QStringLiteral("ok")).toBool())
        QSKIP("no transition between text clips in this build");
    const int track = added.value(QStringLiteral("track")).toInt();
    const QString id = added.value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());
    const QJsonObject bad = dispatcher.applyOne(QStringLiteral("set_transition_kind"),
                                                {{QStringLiteral("track"), track}, {QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("crossfadeX")}});
    QCOMPARE(bad.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QVERIFY(bad.value(QStringLiteral("detail")).toString().contains(QStringLiteral("crossfade")));
    const QJsonObject good = dispatcher.applyOne(QStringLiteral("set_transition_kind"),
                                                 {{QStringLiteral("track"), track}, {QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("Crossfade")}});
    QVERIFY2(good.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(good).toJson(QJsonDocument::Compact)));
    QCOMPARE(good.value(QStringLiteral("kind")).toString(), QStringLiteral("crossfade"));
}

void McpTest::textOpsRejectWrongClipKindAndUnknownPreset()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject text = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("t")}, {QStringLiteral("at"), 0.0}});
    const QString textId = text.value(QStringLiteral("id")).toString();
    const QJsonObject shape = dispatcher.applyOne(QStringLiteral("add_shape"), {{QStringLiteral("shape"), QStringLiteral("circle")}, {QStringLiteral("at"), 0.0}});
    const QString shapeId = shape.value(QStringLiteral("id")).toString();
    QVERIFY(!textId.isEmpty() && !shapeId.isEmpty());

    QJsonObject r = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("x")}, {QStringLiteral("preset"), QStringLiteral("titel")}});
    QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QVERIFY2(r.value(QStringLiteral("detail")).toString().contains(QStringLiteral("title")), qPrintable(r.value(QStringLiteral("detail")).toString()));

    r = dispatcher.applyOne(QStringLiteral("apply_text_preset"), {{QStringLiteral("clip"), textId}, {QStringLiteral("preset"), QStringLiteral("nope")}});
    QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    r = dispatcher.applyOne(QStringLiteral("apply_text_preset"), {{QStringLiteral("clip"), textId}, {QStringLiteral("preset"), QStringLiteral("neon")}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QCOMPARE(inspectRow(dispatcher, textId).value(QStringLiteral("textStyle")).toObject().value(QStringLiteral("packId")).toString(),
             QStringLiteral("neon"));

    const auto onShape = [&](const char *op, const QJsonObject &extra) {
        QJsonObject args{{QStringLiteral("clip"), shapeId}};
        for (auto it = extra.begin(); it != extra.end(); ++it)
            args.insert(it.key(), it.value());
        return dispatcher.applyOne(QLatin1String(op), args);
    };
    for (const QJsonObject &reply : {onShape("apply_text_preset", {{QStringLiteral("preset"), QStringLiteral("neon")}}),
                                     onShape("apply_text_look", {{QStringLiteral("look"), QStringLiteral("neon")}}),
                                     onShape("set_text_animation", {{QStringLiteral("which"), QStringLiteral("in")}}),
                                     onShape("clear_text_animation", {{QStringLiteral("which"), QStringLiteral("in")}}),
                                     onShape("set_text", {{QStringLiteral("text"), QStringLiteral("x")}}),
                                     onShape("apply_text_style_to_all", {})})
        QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("type_mismatch"));

    // A control the preset locks is refused by name, whether the preset comes with the call or is
    // already in the slot; wipe takes any unit.
    const auto animate = [&](QJsonObject args) {
        args.insert(QStringLiteral("clip"), textId);
        args.insert(QStringLiteral("which"), QStringLiteral("in"));
        return dispatcher.applyOne(QStringLiteral("set_text_animation"), args);
    };
    QVERIFY(animate({{QStringLiteral("preset"), QStringLiteral("wipe")}, {QStringLiteral("unit"), QStringLiteral("line")}})
                .value(QStringLiteral("ok")).toBool());
    for (const QJsonObject &args : {QJsonObject{{QStringLiteral("preset"), QStringLiteral("stamp")}, {QStringLiteral("unit"), QStringLiteral("word")}},
                                    QJsonObject{{QStringLiteral("preset"), QStringLiteral("stamp")}},
                                    QJsonObject{{QStringLiteral("unit"), QStringLiteral("word")}}}) {
        const QJsonObject reply = animate(args);
        const bool locked = args.contains(QStringLiteral("unit"));
        QCOMPARE(reply.value(QStringLiteral("ok")).toBool(), !locked);
        if (locked) {
            QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
            QVERIFY(reply.value(QStringLiteral("detail")).toString().contains(QStringLiteral("locks unit")));
        }
    }

    // set_text.style.animation is held to the same locks, before any of the call lands, and so are the
    // slot's params. The style inspect reports goes back in unchanged.
    const auto restyle = [&](const QJsonObject &slot) {
        return dispatcher.applyOne(QStringLiteral("set_text"),
                                   {{QStringLiteral("clip"), textId}, {QStringLiteral("text"), QStringLiteral("changed")},
                                    {QStringLiteral("style"), QJsonObject{{QStringLiteral("animation"), QJsonObject{{QStringLiteral("in"), slot}}}}}});
    };
    const auto content = [&] {
        for (const drift::Track &track : state.project()->tracks())
            for (const drift::Clip &clip : track.clips)
                if (clip.id == textId)
                    return clip.textContent;
        return QString();
    };
    for (const QJsonObject &slot : {QJsonObject{{QStringLiteral("unit"), QStringLiteral("word")}},
                                    QJsonObject{{QStringLiteral("preset"), QStringLiteral("zoom-out")}, {QStringLiteral("unit"), QStringLiteral("line")}},
                                    QJsonObject{{QStringLiteral("params"), QJsonObject{{QStringLiteral("unit"), QJsonObject{{QStringLiteral("type"), QStringLiteral("text")}, {QStringLiteral("value"), QStringLiteral("word")}}}}}}}) {
        const QJsonObject reply = restyle(slot);
        QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QVERIFY(reply.value(QStringLiteral("detail")).toString().contains(QStringLiteral("locks unit")));
        QCOMPARE(content(), QStringLiteral("t"));
    }
    const QJsonObject reported = inspectRow(dispatcher, textId).value(QStringLiteral("textStyle")).toObject()
                                     .value(QStringLiteral("animation")).toObject().value(QStringLiteral("in")).toObject();
    QCOMPARE(reported.value(QStringLiteral("preset")).toString(), QStringLiteral("stamp"));
    const QJsonObject back = restyle(reported);
    QVERIFY2(back.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(back).toJson(QJsonDocument::Compact)));
    QCOMPARE(content(), QStringLiteral("changed"));
    QVERIFY(restyle({{QStringLiteral("preset"), QStringLiteral("wipe")}, {QStringLiteral("unit"), QStringLiteral("word")}})
                .value(QStringLiteral("ok")).toBool());

    // keepControls carries the controls the new preset takes and leaves the locked ones behind.
    const auto slotIn = [&] {
        for (const drift::Track &track : state.project()->tracks())
            for (const drift::Clip &clip : track.clips)
                if (clip.id == textId)
                    return clip.textStyle.animation.in;
        return drift::TextAnimationSlot{};
    };
    QVERIFY(animate({{QStringLiteral("duration"), 0.7}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(animate({{QStringLiteral("preset"), QStringLiteral("stamp")}, {QStringLiteral("keepControls"), true}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(slotIn().presetId, QStringLiteral("stamp"));
    QVERIFY(!slotIn().params.contains(QStringLiteral("unit")));
    QCOMPARE(slotIn().params.value(QStringLiteral("duration")).scalar, 0.7);

    // The flat animIn / animOut spelling is held to the locks too, by its kind or by the slot's preset.
    const auto legacy = [&](const char *key, const QJsonObject &slot) {
        return dispatcher.applyOne(QStringLiteral("set_text"), {{QStringLiteral("clip"), textId},
                                                                 {QStringLiteral("style"), QJsonObject{{QLatin1String(key), slot}}}});
    };
    for (const QJsonObject &reply : {legacy("animIn", {{QStringLiteral("unit"), QStringLiteral("word")}}),
                                     legacy("animIn", {{QStringLiteral("kind"), QStringLiteral("typewriter")}, {QStringLiteral("duration"), 2.0}}),
                                     legacy("animOut", {{QStringLiteral("kind"), QStringLiteral("bounce")}, {QStringLiteral("ease"), QStringLiteral("linear")}})}) {
        QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
        QVERIFY(reply.value(QStringLiteral("detail")).toString().contains(QStringLiteral("locks")));
    }
    QCOMPARE(slotIn().presetId, QStringLiteral("stamp"));
    QVERIFY(legacy("animIn", {{QStringLiteral("kind"), QStringLiteral("typewriter")}, {QStringLiteral("unit"), QStringLiteral("word")}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(slotIn().presetId, QStringLiteral("typewriter"));

    // autoSize hugs the text, and inspect says where the drawn text is.
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_text"), {{QStringLiteral("clip"), textId}, {QStringLiteral("layoutMode"), QStringLiteral("hug")}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    const double wide = inspectRow(dispatcher, textId).value(QStringLiteral("transform")).toObject().value(QStringLiteral("frameW")).toDouble();
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_text"), {{QStringLiteral("clip"), textId}, {QStringLiteral("layoutMode"), QStringLiteral("autoSize")}})
                .value(QStringLiteral("ok")).toBool());
    const QJsonObject sized = inspectRow(dispatcher, textId);
    QCOMPARE(sized.value(QStringLiteral("textLayoutMode")).toString(), QStringLiteral("autoSize"));
    const QJsonObject placed = sized.value(QStringLiteral("transform")).toObject();
    const QJsonObject bounds = placed.value(QStringLiteral("textBounds")).toObject();
    QVERIFY2(placed.value(QStringLiteral("frameW")).toDouble() < wide, qPrintable(QJsonDocument(placed).toJson(QJsonDocument::Compact)));
    QVERIFY(bounds.value(QStringLiteral("w")).toDouble() > 0.0 && bounds.value(QStringLiteral("h")).toDouble() > 0.0);

    // list_text_presets says enough to pick a pack without applying it.
    const QJsonObject presets = dispatcher.applyOne(QStringLiteral("list_text_presets"), {{QStringLiteral("q"), QStringLiteral("hormozi")}});
    QCOMPARE(presets.value(QStringLiteral("n")).toInt(), 1);
    const QJsonObject pack = presets.value(QStringLiteral("presets")).toArray().at(0).toObject();
    QCOMPARE(pack.value(QStringLiteral("accent")).toString(), QStringLiteral("karaoke"));
    QVERIFY(!pack.value(QStringLiteral("font")).toString().isEmpty());
    QVERIFY(!pack.value(QStringLiteral("anim")).toObject().value(QStringLiteral("in")).toString().isEmpty());
}

void McpTest::shapeOpsRejectUnknownKindAndWrongClip()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QJsonObject r = dispatcher.applyOne(QStringLiteral("add_shape"), {{QStringLiteral("shape"), QStringLiteral("blob")}});
    QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));

    const QJsonObject listed = dispatcher.applyOne(QStringLiteral("list_shapes"), {{QStringLiteral("q"), QStringLiteral("circle")}});
    const QJsonObject circle = listed.value(QStringLiteral("shapes")).toArray().at(0).toObject();
    QCOMPARE(circle.value(QStringLiteral("kind")).toString(), QStringLiteral("ellipse"));
    QCOMPARE(circle.value(QStringLiteral("aspect")).toDouble(), 1.0);

    const QJsonObject shape = dispatcher.applyOne(QStringLiteral("add_shape"), {{QStringLiteral("shape"), QStringLiteral("circle")}, {QStringLiteral("at"), 0.0}});
    const QString shapeId = shape.value(QStringLiteral("id")).toString();
    QVERIFY(!shapeId.isEmpty());
    r = dispatcher.applyOne(QStringLiteral("set_shape_style"), {{QStringLiteral("clip"), shapeId}, {QStringLiteral("style"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("blob")}}}});
    QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    r = dispatcher.applyOne(QStringLiteral("set_shape_style"), {{QStringLiteral("clip"), shapeId}, {QStringLiteral("style"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("star")}, {QStringLiteral("points"), 7}}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const QVariantMap style = drift::appdetail::shapeStyleViewToVariant(state.clipAt(state.selectedTrack(), state.selectedClip()).shapeStyle);
    QCOMPARE(style.value(QStringLiteral("kind")).toString(), QStringLiteral("star"));
    QCOMPARE(style.value(QStringLiteral("points")).toInt(), 7);

    // gradient.center and texture.offset are schema'd now, so a patch using them is not "ignored".
    r = dispatcher.applyOne(QStringLiteral("set_shape_layer"),
                            {{QStringLiteral("clip"), shapeId}, {QStringLiteral("id"), QStringLiteral("fill")},
                             {QStringLiteral("layer"), QJsonObject{{QStringLiteral("paint"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("gradient")},
                                                                                                       {QStringLiteral("gradient"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("radial")},
                                                                                                                                                {QStringLiteral("center"), QJsonArray{0.25, 0.75}}}}}}}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool() && !r.contains(QStringLiteral("ignored")), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));

    const QJsonObject text = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("t")}, {QStringLiteral("at"), 0.0}});
    r = dispatcher.applyOne(QStringLiteral("set_shape_style"), {{QStringLiteral("clip"), text.value(QStringLiteral("id")).toString()},
                                                                {QStringLiteral("style"), QJsonObject{{QStringLiteral("cornerRadius"), 4}}}});
    QCOMPARE(r.value(QStringLiteral("error")).toString(), QStringLiteral("type_mismatch"));
}

void McpTest::applyTextLookSameLookMergesParams()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString id = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("t")}, {QStringLiteral("at"), 0.0}})
                           .value(QStringLiteral("id")).toString();
    const QJsonObject looks = dispatcher.applyOne(QStringLiteral("list_text_looks"), {});
    QJsonObject shadow;
    for (const QJsonValue &v : looks.value(QStringLiteral("looks")).toArray()) {
        if (v.toObject().value(QStringLiteral("id")).toString() == QLatin1String("shadow"))
            shadow = v.toObject();
    }
    const QJsonArray params = shadow.value(QStringLiteral("params")).toArray();
    if (params.size() < 2)
        QSKIP("shadow look has fewer than two params");
    const QString a = params.at(0).toObject().value(QStringLiteral("id")).toString();
    const QString b = params.at(1).toObject().value(QStringLiteral("id")).toString();
    const double aMax = params.at(0).toObject().value(QStringLiteral("max")).toDouble(1.0);
    const double bMax = params.at(1).toObject().value(QStringLiteral("max")).toDouble(1.0);

    QVERIFY(dispatcher.applyOne(QStringLiteral("apply_text_look"), {{QStringLiteral("clip"), id}, {QStringLiteral("look"), QStringLiteral("shadow")},
                                                                     {QStringLiteral("params"), QJsonObject{{a, aMax}}}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("apply_text_look"), {{QStringLiteral("clip"), id}, {QStringLiteral("look"), QStringLiteral("shadow")},
                                                                     {QStringLiteral("params"), QJsonObject{{b, bMax}}}}).value(QStringLiteral("ok")).toBool());
    const QVariantMap lookParams = drift::appcontroller_detail::textStyleViewToVariant(state.clipAt(state.selectedTrack(), state.selectedClip()).textStyle)
                                       .value(QStringLiteral("lookParams")).toMap();
    QVERIFY2(lookParams.contains(a) && lookParams.contains(b), qPrintable(QJsonDocument(QJsonObject::fromVariantMap(lookParams)).toJson(QJsonDocument::Compact)));
}

void McpTest::paintDiscoveryOpsListPresets()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject gradients = dispatcher.applyOne(QStringLiteral("list_gradient_presets"), {});
    QVERIFY(gradients.value(QStringLiteral("n")).toInt() >= 10);
    QStringList ids;
    for (const QJsonValue &v : gradients.value(QStringLiteral("presets")).toArray()) {
        ids.append(v.toObject().value(QStringLiteral("id")).toString());
        QVERIFY(v.toObject().value(QStringLiteral("stops")).toArray().size() >= 2);
    }
    QVERIFY(ids.contains(QStringLiteral("sunset")) && ids.contains(QStringLiteral("gold")));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("list_gradient_presets"), {{QStringLiteral("q"), QStringLiteral("gold")}}).value(QStringLiteral("n")).toInt(), 1);

    const QJsonObject effects = dispatcher.applyOne(QStringLiteral("list_text_effects"), {});
    QCOMPARE(effects.value(QStringLiteral("n")).toInt(), 6);
    bool shine = false;
    for (const QJsonValue &v : effects.value(QStringLiteral("effects")).toArray()) {
        if (v.toObject().value(QStringLiteral("id")).toString() == QLatin1String("shine")) {
            shine = true;
            QVERIFY(!v.toObject().value(QStringLiteral("params")).toArray().isEmpty());
        }
    }
    QVERIFY(shine);
    QCOMPARE(drift::mcp::toolboxForOp(QStringLiteral("list_text_presets")), QStringLiteral("text"));
    QCOMPARE(drift::mcp::toolboxForOp(QStringLiteral("list_fonts")), QStringLiteral("text"));
}

void McpTest::duplicateLayerAndUserPresetLifecycle()
{
    QStandardPaths::setTestModeEnabled(true);
    const auto restore = qScopeGuard([] { QStandardPaths::setTestModeEnabled(false); });
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString id = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("t")}, {QStringLiteral("at"), 0.0}})
                           .value(QStringLiteral("id")).toString();
    const int before = drift::appcontroller_detail::textStyleViewToVariant(state.clipAt(state.selectedTrack(), state.selectedClip()).textStyle)
                           .value(QStringLiteral("layers")).toList().size();
    const QJsonObject dup = dispatcher.applyOne(QStringLiteral("duplicate_text_layer"), {{QStringLiteral("clip"), id}, {QStringLiteral("id"), QStringLiteral("fill")}});
    QVERIFY2(dup.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(dup).toJson(QJsonDocument::Compact)));
    QVERIFY(!dup.value(QStringLiteral("layerId")).toString().isEmpty());
    QCOMPARE(drift::appcontroller_detail::textStyleViewToVariant(state.clipAt(state.selectedTrack(), state.selectedClip()).textStyle)
                 .value(QStringLiteral("layers")).toList().size(), before + 1);
    QCOMPARE(dispatcher.applyOne(QStringLiteral("duplicate_text_layer"), {{QStringLiteral("clip"), id}, {QStringLiteral("id"), QStringLiteral("nope")}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    const QJsonObject saved = dispatcher.applyOne(QStringLiteral("save_text_preset"), {{QStringLiteral("clip"), id}, {QStringLiteral("label"), QStringLiteral("Mine")}});
    QVERIFY2(saved.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(saved).toJson(QJsonDocument::Compact)));
    const QString presetId = saved.value(QStringLiteral("id")).toString();
    QVERIFY(presetId.startsWith(QLatin1String("user:")));
    QVERIFY(dispatcher.applyOne(QStringLiteral("rename_user_text_preset"), {{QStringLiteral("preset"), presetId}, {QStringLiteral("label"), QStringLiteral("Ours")}})
                .value(QStringLiteral("ok")).toBool());
    bool renamed = false;
    for (const QJsonValue &v : dispatcher.applyOne(QStringLiteral("list_user_text_presets"), {}).value(QStringLiteral("presets")).toArray())
        renamed = renamed || (v.toObject().value(QStringLiteral("id")).toString() == presetId && v.toObject().value(QStringLiteral("label")).toString() == QLatin1String("Ours"));
    QVERIFY(renamed);
    QTemporaryDir dir;
    const QString file = dir.filePath(QStringLiteral("ours.drifttext"));
    QVERIFY(dispatcher.applyOne(QStringLiteral("export_user_text_preset"), {{QStringLiteral("preset"), presetId}, {QStringLiteral("path"), file}})
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(QFile::exists(file));
    QVERIFY(dispatcher.applyOne(QStringLiteral("delete_user_text_preset"), {{QStringLiteral("preset"), presetId}}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("delete_user_text_preset"), {{QStringLiteral("preset"), presetId}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("rename_user_text_preset"), {{QStringLiteral("preset"), QStringLiteral("neon")}, {QStringLiteral("label"), QStringLiteral("x")}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    const QJsonObject imported = dispatcher.applyOne(QStringLiteral("import_user_text_preset"), {{QStringLiteral("path"), file}});
    QVERIFY2(imported.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(imported).toJson(QJsonDocument::Compact)));
    const QString importedId = imported.value(QStringLiteral("id")).toString();
    QVERIFY(importedId.startsWith(QLatin1String("user:")));
    QVERIFY(dispatcher.applyOne(QStringLiteral("apply_text_preset"), {{QStringLiteral("clip"), id}, {QStringLiteral("preset"), importedId}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("delete_user_text_preset"), {{QStringLiteral("preset"), importedId}}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("rename_text_animation_preset"), {{QStringLiteral("preset"), QStringLiteral("fade")}, {QStringLiteral("label"), QStringLiteral("x")}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    // Preset-store ops never touch the project, so they sit outside the undo stack.
    for (const char *op : {"rename_user_text_preset", "delete_user_text_preset", "export_user_text_preset", "import_user_text_preset",
                           "rename_text_animation_preset", "delete_text_animation_preset", "export_text_animation_preset"})
        QVERIFY2(drift::mcp::undoExemptOps().contains(QLatin1String(op)), op);
}

void McpTest::rotationOpsRoundTripThroughInspect()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("shots.mp4"));
    QVERIFY(writeFourShotClip(source));
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 0.0);
    QVERIFY(!clip.isEmpty());

    QJsonObject r = dispatcher.applyOne(QStringLiteral("set_clip_orientation"), {{QStringLiteral("clip"), clip}, {QStringLiteral("degrees"), 90}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QCOMPARE(r.value(QStringLiteral("orientation")).toInt(), 90);
    QCOMPARE(inspectRow(dispatcher, clip).value(QStringLiteral("orientation")).toInt(), 90);
    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(inspectRow(dispatcher, clip).value(QStringLiteral("orientation")).toInt(), 0);

    const QString text = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("t")}, {QStringLiteral("at"), 0.0}})
                             .value(QStringLiteral("id")).toString();
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_clip_orientation"), {{QStringLiteral("clip"), text}, {QStringLiteral("degrees"), 90}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("type_mismatch"));

    const QJsonObject assets = dispatcher.applyOne(QStringLiteral("list_assets"), {});
    const QString asset = assets.value(QStringLiteral("assets")).toArray().at(0).toObject().value(QStringLiteral("id")).toString();
    r = dispatcher.applyOne(QStringLiteral("set_asset_rotation"), {{QStringLiteral("asset"), asset}, {QStringLiteral("degrees"), 180}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QVERIFY(r.value(QStringLiteral("changed")).toBool());
    QCOMPARE(library.assetAt(0).rotationOverride, 180);
    QVERIFY(!dispatcher.applyOne(QStringLiteral("set_asset_rotation"), {{QStringLiteral("asset"), asset}, {QStringLiteral("degrees"), 180}})
                 .value(QStringLiteral("changed")).toBool());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_asset_rotation"), {{QStringLiteral("asset"), QStringLiteral("nope")}, {QStringLiteral("degrees"), 0}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
}

void McpTest::binFolderOps()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate audio fixtures");
    QTemporaryDir dir;
    const QString a = dir.filePath(QStringLiteral("a.wav"));
    const QString b = dir.filePath(QStringLiteral("b.wav"));
    QVERIFY(writeClickTrack(a, 1));
    QVERIFY(writeClickTrack(b, 1));
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    auto call = [&](const char *tool, const QJsonObject &args) {
        const QJsonObject r = dispatcher.applyOne(QLatin1String(tool), args);
        if (!r.value(QStringLiteral("ok")).toBool())
            qWarning().noquote() << tool << QJsonDocument(r).toJson(QJsonDocument::Compact);
        return r;
    };

    const QString voice = call("create_folder", {{QStringLiteral("name"), QStringLiteral("Voice")}}).value(QStringLiteral("id")).toString();
    QVERIFY(!voice.isEmpty());
    const QString takes = call("create_folder", {{QStringLiteral("name"), QStringLiteral("Takes")}, {QStringLiteral("parent"), QStringLiteral("voice")}})
                              .value(QStringLiteral("id")).toString();
    QVERIFY(!takes.isEmpty());
    QVERIFY(call("import_media", {{QStringLiteral("paths"), QJsonArray{a}}, {QStringLiteral("folder"), takes}}).value(QStringLiteral("ok")).toBool());
    QVERIFY(call("import_media", {{QStringLiteral("paths"), QJsonArray{b}}}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.bin()->currentFolderId(), QString());

    QJsonArray assets = call("list_assets", {}).value(QStringLiteral("assets")).toArray();
    QCOMPARE(assets.at(0).toObject().value(QStringLiteral("folderId")).toString(), takes);
    QCOMPARE(assets.at(1).toObject().value(QStringLiteral("folderId")).toString(), QString());

    QJsonObject r = call("move_asset_to_folder", {{QStringLiteral("asset"), 1}, {QStringLiteral("folder"), voice}});
    QVERIFY(r.value(QStringLiteral("changed")).toBool());
    const QJsonArray folders = call("list_folders", {}).value(QStringLiteral("folders")).toArray();
    QCOMPARE(folders.size(), 2);
    QCOMPARE(folders.at(0).toObject().value(QStringLiteral("count")).toInt(), 1);
    QCOMPARE(folders.at(1).toObject().value(QStringLiteral("parentId")).toString(), voice);

    QVERIFY(call("rename_folder", {{QStringLiteral("folder"), takes}, {QStringLiteral("name"), QStringLiteral("Raw")}})
                .value(QStringLiteral("changed")).toBool());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("move_asset_to_folder"), {{QStringLiteral("asset"), 0}, {QStringLiteral("folder"), QStringLiteral("nope")}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));

    // Plain delete lifts the children; recursive drops the whole subtree and its assets in one undo step.
    r = call("delete_folder", {{QStringLiteral("folder"), takes}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(library.assetAt(0).folderId, voice);
    QVERIFY(call("undo", {}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(library.assetAt(0).folderId, takes);

    r = call("delete_folder", {{QStringLiteral("folder"), voice}, {QStringLiteral("recursive"), true}});
    QCOMPARE(r.value(QStringLiteral("removedAssets")).toInt(), 2);
    QCOMPARE(library.count(), 0);
    QCOMPARE(state.bin()->folderModel()->count(), 0);
    QVERIFY(call("undo", {}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(library.count(), 2);
    QCOMPARE(state.bin()->folderModel()->count(), 2);

    QVERIFY(!importAndPlace(dispatcher, a, 0.0).isEmpty());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("delete_folder"), {{QStringLiteral("folder"), voice}, {QStringLiteral("recursive"), true}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("in_use"));
    QCOMPARE(state.bin()->folderModel()->count(), 2);
}

// A timeline holding a locked track can't be deleted from the bin, by remove_asset, a recursive
// delete_folder or dissolving its last instance: all reply locked and change nothing.
void McpTest::removeAssetRefusesLockedTimeline()
{
    AssetLibrary library;
    AppController state(&library);
    state.setSnapEnabled(false);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *tool, const QJsonObject &args) { return dispatcher.applyOne(QLatin1String(tool), args); };
    const auto errorOf = [](const QJsonObject &r) { return r.value(QStringLiteral("error")).toString(); };

    state.newTimeline();
    const QString seq = state.activeSequenceId();
    state.addTextClip(QStringLiteral("Inside"), 0.0);
    state.setTrackLocked(0, true);
    state.openSequence(QString());
    QString timeline;
    for (const drift::MediaAsset &asset : state.project()->assets()) {
        if (asset.sequenceId == seq)
            timeline = asset.id;
    }
    QVERIFY(!timeline.isEmpty());
    const int count = library.count();
    const qsizetype depth = state.undoHistory().size();

    QCOMPARE(errorOf(call("remove_asset", {{QStringLiteral("asset"), timeline}})), QStringLiteral("locked"));
    QCOMPARE(state.undoHistory().size(), depth);
    QCOMPARE(library.count(), count);
    QVERIFY(library.indexOfId(timeline) >= 0);
    QVERIFY(state.project()->hasSequence(seq));

    // An asset a clip uses is in_use, not locked.
    drift::MediaAsset video;
    video.id = QStringLiteral("used-video");
    video.name = QStringLiteral("clip.mp4");
    video.kind = drift::MediaKind::Video;
    video.path = QStringLiteral("/nonexistent/clip.mp4");
    video.durationUs = drift::secondsToUs(5.0);
    state.project()->addAsset(video);
    library.syncToProject();
    state.addClipFromAssetAt(library.indexOfId(video.id), 0, 0.0);
    QCOMPARE(errorOf(call("remove_asset", {{QStringLiteral("asset"), video.id}})), QStringLiteral("in_use"));

    // A recursive folder delete over the timeline changes nothing, folders included.
    const QString folder = call("create_folder", {{QStringLiteral("name"), QStringLiteral("Cuts")}}).value(QStringLiteral("id")).toString();
    QVERIFY(!folder.isEmpty());
    QVERIFY(call("move_asset_to_folder", {{QStringLiteral("asset"), timeline}, {QStringLiteral("folder"), folder}}).value(QStringLiteral("ok")).toBool());
    const qsizetype depthBefore = state.undoHistory().size();
    const auto revisionBefore = state.mcp()->revision();
    QCOMPARE(errorOf(call("delete_folder", {{QStringLiteral("folder"), folder}, {QStringLiteral("recursive"), true}})),
             QStringLiteral("locked"));
    QCOMPARE(state.bin()->folderModel()->count(), 1);
    QVERIFY(library.indexOfId(timeline) >= 0);
    QVERIFY(state.project()->hasSequence(seq));
    QCOMPARE(state.undoHistory().size(), depthBefore);
    QCOMPARE(state.mcp()->revision(), revisionBefore);

    // Dissolving the last instance of a locked composite is refused; a retimed one keeps apply_failed.
    state.selectClip(0, 0);
    QCOMPARE(state.selectedClip(), 0);
    state.setSelection({ClipRefView{0, 0}});
    QVERIFY(state.canMakeCompositeFromSelection());
    state.makeCompositeFromSelection();
    const drift::Clip composite = state.project()->tracks().at(0).clips.at(0);
    QCOMPARE(composite.type, drift::ClipType::Composite);
    state.openCompositeClip(0, 0);
    state.setTrackLocked(0, true);
    state.openSequence(QString());
    state.selectClip(0, 0);
    QCOMPARE(errorOf(call("dissolve_composite", {})), QStringLiteral("locked"));
    QCOMPARE(state.project()->tracks().at(0).clips.at(0).id, composite.id);
    QVERIFY(state.project()->hasSequence(composite.sequenceId));

    state.project()->tracks()[0].clips[0].reverse = true;
    state.selectClip(0, 0);
    QCOMPARE(errorOf(call("dissolve_composite", {})), QStringLiteral("apply_failed"));
}

void McpTest::removeSilenceCutsMiddleGapWithDeclick()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("gap.wav"));
    QVERIFY(writeToneGapTone(source));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 0.0);
    QVERIFY(!clip.isEmpty());

    const QJsonObject result = dispatcher.applyOne(QStringLiteral("remove_silence"),
                                                   {{QStringLiteral("clip"), clip}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(result).toJson(QJsonDocument::Compact)));
    QCOMPARE(result.value(QStringLiteral("removed")).toArray().size(), 1);

    int track = -1;
    for (int t = 0; t < state.project()->tracks().size(); ++t) {
        for (const drift::Clip &c : state.project()->tracks().at(t).clips) {
            if (c.id == clip)
                track = t;
        }
    }
    QVERIFY(track >= 0);
    const QList<drift::Clip> &clips = state.project()->tracks().at(track).clips;
    QCOMPARE(clips.size(), 2);
    QCOMPARE(clips[0].id, clip);
    QCOMPARE(clips[1].timelineStart, clips[0].timelineEnd());
    QCOMPARE(clips[0].audioFadeOutUs, drift::secondsToUs(0.03));
    QCOMPARE(clips[1].audioFadeInUs, drift::secondsToUs(0.03));
    const double total = drift::usToSeconds(clips[1].timelineEnd());
    QVERIFY2(total > 2.0 && total < 2.6, qPrintable(QString::number(total)));

    // One undo step brings the whole clip back.
    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.project()->tracks().at(track).clips.size(), 1);
}

void McpTest::removeSilenceKeepsSeparatedVideo()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("gap.mp4"));
    if (!writeVideoToneGapTone(source))
        QSKIP("ffmpeg could not encode a test video");

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 0.0);
    QVERIFY(!clip.isEmpty());
    const QJsonObject separated = dispatcher.applyOne(QStringLiteral("separate_audio"), {});
    QVERIFY2(separated.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(separated).toJson(QJsonDocument::Compact)));

    const QJsonObject result = dispatcher.applyOne(QStringLiteral("remove_silence"),
                                                   {{QStringLiteral("clip"), clip}});
    QVERIFY2(result.value(QStringLiteral("ok")).toBool(),
             qPrintable(QJsonDocument(result).toJson(QJsonDocument::Compact)));
    // The picture used to read as silent (its audio lives on the partner) and got deleted.
    int videoPieces = 0;
    int audioPieces = 0;
    drift::TimeUs videoEnd = 0;
    drift::TimeUs audioEnd = 0;
    for (const drift::Track &t : state.project()->tracks()) {
        for (const drift::Clip &c : t.clips) {
            if (t.type == drift::TrackType::Audio) {
                ++audioPieces;
                audioEnd = qMax(audioEnd, c.timelineEnd());
            } else if (c.type == drift::ClipType::Video) {
                ++videoPieces;
                videoEnd = qMax(videoEnd, c.timelineEnd());
            }
        }
    }
    QCOMPARE(videoPieces, 2);
    QCOMPARE(audioPieces, 2);
    QCOMPARE(videoEnd, audioEnd);
}

namespace {

// Places `source` and gives its asset a synthetic word-level transcript: "hello world" at
// 0.2–0.9 s, a pause, "um" at 1.5 s, then "second phrase here" from 2.0 s.
QString placeWithTranscript(drift::mcp::McpDispatcher &dispatcher, AppController &state, const QString &source)
{
    const QString clip = importAndPlace(dispatcher, source, 0.0);
    if (clip.isEmpty())
        return {};
    QString assetId;
    for (const drift::Track &t : state.project()->tracks()) {
        for (const drift::Clip &c : t.clips) {
            if (c.id == clip)
                assetId = c.assetId;
        }
    }
    auto t = std::make_shared<drift::Transcript>();
    t->engine = QStringLiteral("test");
    t->language = QStringLiteral("en");
    t->wordTimingsAligned = true;
    t->source = drift::SourceFingerprint::of(state.project()->asset(assetId)->path);
    auto add = [&](double a, double b, const QString &text, drift::TranscriptTokenType type = drift::TranscriptTokenType::Word) {
        drift::TranscriptWord w;
        w.startUs = drift::secondsToUs(a);
        w.endUs = drift::secondsToUs(b);
        w.text = text;
        w.type = type;
        t->words.append(w);
    };
    add(0.2, 0.5, QStringLiteral("Hello"));
    add(0.55, 0.9, QStringLiteral("world."));
    add(1.5, 1.7, QStringLiteral("um"), drift::TranscriptTokenType::Filler);
    add(2.0, 2.3, QStringLiteral("Second"));
    add(2.35, 2.7, QStringLiteral("phrase"));
    add(2.75, 3.1, QStringLiteral("here."));
    state.project()->setTranscript(assetId, t);
    return clip;
}

} // namespace

void McpTest::getTranscriptReadsPhrasesAndWords()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("half-tone.wav"));
    QVERIFY(writeHalfSilentTone(source));
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = placeWithTranscript(dispatcher, state, source);
    QVERIFY(!clip.isEmpty());

    QJsonObject r = dispatcher.applyOne(QStringLiteral("get_transcript"),
                                        {{QStringLiteral("clip"), clip}, {QStringLiteral("break_on_silence"), 0.25}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const QJsonArray phrases = r.value(QStringLiteral("phrases")).toArray();
    QCOMPARE(phrases.size(), 3);
    QCOMPARE(phrases.at(0).toObject().value(QStringLiteral("text")).toString(), QStringLiteral("Hello world."));
    QCOMPARE(phrases.at(2).toObject().value(QStringLiteral("words")).toArray().at(0).toInt(), 3);
    QVERIFY(r.value(QStringLiteral("compact")).toString().startsWith(QStringLiteral("[0.20-0.90] Hello world.")));

    r = dispatcher.applyOne(QStringLiteral("get_transcript"),
                            {{QStringLiteral("clip"), clip}, {QStringLiteral("view"), QStringLiteral("words")},
                             {QStringLiteral("limit"), 2}});
    QCOMPARE(r.value(QStringLiteral("words")).toArray().size(), 2);
    QCOMPARE(r.value(QStringLiteral("next_offset")).toInt(), 2);
    QCOMPARE(r.value(QStringLiteral("total")).toInt(), 6);

    // Timeline view follows the clip: trimmed to start at 1 s and moved to 10 s, "Second" is at 11 s.
    int tr = -1, cl = -1;
    for (int t = 0; t < state.project()->tracks().size(); ++t)
        for (int c = 0; c < state.project()->tracks().at(t).clips.size(); ++c)
            if (state.project()->tracks().at(t).clips.at(c).id == clip) { tr = t; cl = c; }
    drift::Clip &c = state.project()->tracks()[tr].clips[cl];
    c.srcIn = drift::secondsToUs(1.0);
    c.timelineDuration = c.srcOut - c.srcIn;
    c.timelineStart = drift::secondsToUs(10.0);
    r = dispatcher.applyOne(QStringLiteral("get_transcript"),
                            {{QStringLiteral("clip"), clip}, {QStringLiteral("view"), QStringLiteral("words")}});
    const QJsonArray words = r.value(QStringLiteral("words")).toArray();
    QCOMPARE(words.size(), 4);
    QCOMPARE(words.at(1).toObject().value(QStringLiteral("i")).toInt(), 3);
    QVERIFY(qAbs(words.at(1).toObject().value(QStringLiteral("start")).toDouble() - 11.0) < 1e-3);
}

void McpTest::generateSubtitlesUsesStoredTranscript()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("half-tone.wav"));
    QVERIFY(writeHalfSilentTone(source));
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = placeWithTranscript(dispatcher, state, source);
    QVERIFY(!clip.isEmpty());
    const QJsonObject r = dispatcher.applyOne(QStringLiteral("generate_subtitles"),
                                              {{QStringLiteral("clip"), clip}, {QStringLiteral("max_words_per_cue"), 2}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    // Synchronous from the stored words: the caption clip exists already.
    const drift::Clip *subs = nullptr;
    for (const drift::Track &t : state.project()->tracks())
        for (const drift::Clip &c : t.clips)
            if (c.type == drift::ClipType::Subtitle)
                subs = &c;
    QVERIFY(subs);
    QCOMPARE(subs->subtitleCues.first().text, QStringLiteral("Hello world."));
    QCOMPARE(subs->subtitleCues.first().startUs, drift::secondsToUs(0.2));
}

void McpTest::transcribeReportsCachedAndJobs()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("half-tone.wav"));
    QVERIFY(writeHalfSilentTone(source));
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = placeWithTranscript(dispatcher, state, source);
    const QJsonObject r = dispatcher.applyOne(QStringLiteral("transcribe"), {{QStringLiteral("clip"), clip}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QCOMPARE(r.value(QStringLiteral("cached")).toArray().size(), 1);
    QVERIFY(r.value(QStringLiteral("jobs")).toArray().isEmpty());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("get_job"), {{QStringLiteral("id"), QStringLiteral("nope")}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
}

void McpTest::cloudOpsNeedKeyAndConsent()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpTest"));
    const QByteArray envEleven = qgetenv("ELEVENLABS_API_KEY");
    const QByteArray envFish = qgetenv("FISH_API_KEY");
    qunsetenv("ELEVENLABS_API_KEY");
    qunsetenv("FISH_API_KEY");
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("cloud"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
        if (!envEleven.isEmpty())
            qputenv("ELEVENLABS_API_KEY", envEleven);
        if (!envFish.isEmpty())
            qputenv("FISH_API_KEY", envFish);
    });
    QSettings().remove(QStringLiteral("cloud"));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject tts = {{QStringLiteral("text"), QStringLiteral("Hello")},
                             {QStringLiteral("voice"), QStringLiteral("v1")}};
    QCOMPARE(dispatcher.applyOne(QStringLiteral("tts_generate"), tts).value(QStringLiteral("error")).toString(),
             QStringLiteral("not_configured"));

    state.cloudProviders()->setApiKey(QStringLiteral("elevenlabs"), QStringLiteral("sk_test_1234567890"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("tts_generate"), tts).value(QStringLiteral("error")).toString(),
             QStringLiteral("consent_required"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("sfx_generate"), {{QStringLiteral("prompt"), QStringLiteral("rain")}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("consent_required"));

    const QJsonObject status = dispatcher.applyOne(QStringLiteral("cloud_provider_status"), {});
    QVERIFY(status.value(QStringLiteral("ok")).toBool());
    const QJsonObject eleven = status.value(QStringLiteral("elevenlabs")).toObject();
    QVERIFY(eleven.value(QStringLiteral("configured")).toBool());
    QCOMPARE(eleven.value(QStringLiteral("key_source")).toString(), QStringLiteral("settings"));
    QVERIFY(!eleven.value(QStringLiteral("consent")).toBool());
    QVERIFY(!QJsonDocument(status).toJson().contains("sk_test"));
    QVERIFY(!status.value(QStringLiteral("fish")).toObject().value(QStringLiteral("configured")).toBool());

    QCOMPARE(dispatcher.applyOne(QStringLiteral("tts_generate"),
                                 {{QStringLiteral("provider"), QStringLiteral("fish")}, {QStringLiteral("text"), QStringLiteral("Hi")}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_configured"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("tts_generate"), {{QStringLiteral("text"), QString(5001, QLatin1Char('a'))}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
}

void McpTest::localVoiceOpsValidateArgs()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *tool, const QJsonObject &args) {
        return dispatcher.applyOne(QString::fromLatin1(tool), args);
    };
    const auto code = [](const QJsonObject &r) { return r.value(QStringLiteral("error")).toString(); };

    // The model addon may or may not be installed here; none of this needs it.
    const QJsonObject status = call("local_tts_status", {});
    QVERIFY(status.value(QStringLiteral("ok")).toBool());
    QVERIFY(status.contains(QStringLiteral("available")));
    QVERIFY(status.contains(QStringLiteral("model_loaded")));
    QVERIFY(status.contains(QStringLiteral("loading")));
    QCOMPARE(status.value(QStringLiteral("addon_id")).toString(), QStringLiteral("tts-model"));
    QVERIFY(!status.value(QStringLiteral("languages")).toArray().isEmpty());
    QVERIFY(!status.value(QStringLiteral("last_voice")).toString().isEmpty());
    QVERIFY(!status.value(QStringLiteral("last_language")).toString().isEmpty());
    QVERIFY(status.value(QStringLiteral("last_exaggeration")).toDouble() > 0.0);

    const QJsonArray voices = call("list_local_voices", {}).value(QStringLiteral("voices")).toArray();
    QVERIFY(!voices.isEmpty());
    QCOMPARE(voices.first().toObject().value(QStringLiteral("id")).toString(), QStringLiteral("default"));
    QVERIFY(voices.first().toObject().value(QStringLiteral("built_in")).toBool());

    QCOMPARE(code(call("rename_voice", {{QStringLiteral("voice"), QStringLiteral("nope")}, {QStringLiteral("name"), QStringLiteral("x")}})),
             QStringLiteral("not_found"));
    QCOMPARE(code(call("rename_voice", {{QStringLiteral("voice"), QStringLiteral("default")}, {QStringLiteral("name"), QStringLiteral("x")}})),
             QStringLiteral("bad_args"));
    QCOMPARE(code(call("remove_voice", {{QStringLiteral("voice"), QStringLiteral("nope")}})), QStringLiteral("not_found"));
    QCOMPARE(code(call("remove_voice", {{QStringLiteral("voice"), QStringLiteral("default")}})), QStringLiteral("bad_args"));

    QCOMPARE(code(call("add_voice", {{QStringLiteral("path"), QStringLiteral("/tmp/a.wav")}})), QStringLiteral("bad_args"));
    QCOMPARE(code(call("add_voice", {{QStringLiteral("name"), QStringLiteral("Me")}})), QStringLiteral("bad_args"));
    QCOMPARE(code(call("add_voice", {{QStringLiteral("name"), QStringLiteral("Me")},
                                     {QStringLiteral("path"), QStringLiteral("/nonexistent/sample.wav")}})),
             QStringLiteral("not_found"));
    QCOMPARE(code(call("add_voice", {{QStringLiteral("name"), QStringLiteral("Me")}, {QStringLiteral("clip"), QStringLiteral("missing")}})),
             QStringLiteral("not_found"));

    const auto local = [](QJsonObject extra) {
        extra.insert(QStringLiteral("provider"), QStringLiteral("local"));
        return extra;
    };
    QCOMPARE(code(call("tts_generate", local({}))), QStringLiteral("bad_args"));
    QCOMPARE(code(call("tts_generate", local({{QStringLiteral("text"), QStringLiteral("Hi")}, {QStringLiteral("voice"), QStringLiteral("nope")}}))),
             QStringLiteral("not_found"));
    QCOMPARE(code(call("tts_generate", local({{QStringLiteral("text"), QStringLiteral("Hi")}, {QStringLiteral("language"), QStringLiteral("xx")}}))),
             QStringLiteral("bad_args"));
    QCOMPARE(code(call("tts_generate", local({{QStringLiteral("text"), QStringLiteral("Hi")}, {QStringLiteral("exaggeration"), 9}}))),
             QStringLiteral("bad_args"));
    QCOMPARE(code(call("tts_generate", local({{QStringLiteral("text"), QString(5001, QLatin1Char('a'))}}))), QStringLiteral("bad_args"));

    QCOMPARE(code(call("voiceover_from_subtitles", {{QStringLiteral("clip"), QStringLiteral("missing")}})), QStringLiteral("not_found"));
}

void McpTest::scribeResponseBecomesTranscript()
{
    const QByteArray json = R"json({"language_code":"en","text":"Um hello (laughter) there","words":[
        {"text":"Um","start":0.1,"end":0.3,"type":"word","speaker_id":"speaker_1","logprob":-0.1},
        {"text":" ","start":0.3,"end":0.35,"type":"spacing","speaker_id":"speaker_1"},
        {"text":"hello","start":0.35,"end":0.8,"type":"word","speaker_id":"speaker_1","logprob":-0.05},
        {"text":"(laughter)","start":0.9,"end":1.4,"type":"audio_event","speaker_id":"speaker_0"},
        {"text":"there","start":1.5,"end":1.9,"type":"word","speaker_id":"speaker_0","logprob":-2.0},
        {"text":"x","start":null,"end":null,"type":"word"}]})json";
    const auto t = drift::cloud::transcriptFromScribe(json, QStringLiteral("scribe_v2"));
    QCOMPARE(t->engine, QStringLiteral("elevenlabs:scribe_v2"));
    QCOMPARE(t->words.size(), 5);
    QCOMPARE(t->words[0].type, drift::TranscriptTokenType::Filler);
    QCOMPARE(t->words[1].type, drift::TranscriptTokenType::Spacing);
    QCOMPARE(t->words[3].type, drift::TranscriptTokenType::AudioEvent);
    QVERIFY(t->diarized);
    QCOMPARE(t->speakers.size(), 2);
    // Numbered by first appearance, whatever Scribe called them.
    QCOMPARE(t->words[0].speaker, qint16(0));
    QCOMPARE(t->words[4].speaker, qint16(1));
    QVERIFY(std::abs(t->words[2].confidence - std::exp(-0.05f)) < 1e-4f);
}

namespace {
QList<drift::Clip> clipsOnTrackOf(const AppController &state, const QString &clipId, int *trackOut = nullptr)
{
    for (int t = 0; t < state.project()->tracks().size(); ++t)
        for (const drift::Clip &c : state.project()->tracks().at(t).clips)
            if (c.id == clipId) {
                if (trackOut)
                    *trackOut = t;
                return state.project()->tracks().at(t).clips;
            }
    return {};
}
} // namespace

void McpTest::keepRangesRebuildsLinkedPair()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("gap.mp4"));
    if (!writeVideoToneGapTone(source))
        QSKIP("ffmpeg could not encode a test video");
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = importAndPlace(dispatcher, source, 0.0);
    QVERIFY(dispatcher.applyOne(QStringLiteral("separate_audio"), {}).value(QStringLiteral("ok")).toBool());

    // Second tone first, then the first: a reorder.
    const QJsonObject r = dispatcher.applyOne(
        QStringLiteral("keep_ranges"),
        {{QStringLiteral("clip"), clip},
         {QStringLiteral("ranges"), QJsonArray{QJsonObject{{QStringLiteral("start"), 2.5}, {QStringLiteral("end"), 3.5}},
                                               QJsonObject{{QStringLiteral("start"), 0.0}, {QStringLiteral("end"), 1.0}}}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QCOMPARE(r.value(QStringLiteral("clips")).toArray().size(), 2);
    QVERIFY(qAbs(r.value(QStringLiteral("duration")).toDouble() - 2.0) < 0.01);

    int videoTrack = -1;
    const QList<drift::Clip> video = clipsOnTrackOf(state, clip, &videoTrack);
    QCOMPARE(video.size(), 2);
    QCOMPARE(video[0].srcIn, drift::secondsToUs(2.5));
    for (int t = 0; t < state.project()->tracks().size(); ++t) {
        if (state.project()->tracks().at(t).type != drift::TrackType::Audio)
            continue;
        const QList<drift::Clip> &audio = state.project()->tracks().at(t).clips;
        QCOMPARE(audio.size(), 2);
        QCOMPARE(audio[0].srcIn, drift::secondsToUs(2.5));
        QCOMPARE(audio[1].timelineStart, video[1].timelineStart);
        QCOMPARE(audio[1].linkId, video[1].linkId);
    }
    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(clipsOnTrackOf(state, clip).size(), 1);
}

void McpTest::assembleAppendsMultiAssetEdl()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available");
    QTemporaryDir dir;
    const QString a = dir.filePath(QStringLiteral("a.wav"));
    const QString b = dir.filePath(QStringLiteral("b.wav"));
    QVERIFY(writeToneGapTone(a));
    QVERIFY(writeHalfSilentTone(b));
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject imported = dispatcher.applyOne(QStringLiteral("import_media"), {{QStringLiteral("paths"), QJsonArray{a, b}}});
    const QJsonArray assets = imported.value(QStringLiteral("assets")).toArray();
    QCOMPARE(assets.size(), 2);
    const QString idA = assets.at(0).toObject().value(QStringLiteral("id")).toString();
    const QString idB = assets.at(1).toObject().value(QStringLiteral("id")).toString();

    const QJsonObject r = dispatcher.applyOne(
        QStringLiteral("assemble"),
        {{QStringLiteral("edl"), QJsonArray{
              QJsonObject{{QStringLiteral("asset"), idA}, {QStringLiteral("start"), 2.5}, {QStringLiteral("end"), 3.5}},
              QJsonObject{{QStringLiteral("asset"), idB}, {QStringLiteral("start"), 0.5}, {QStringLiteral("end"), 1.5}},
              QJsonObject{{QStringLiteral("asset"), idA}, {QStringLiteral("start"), 0.0}, {QStringLiteral("end"), 0.5}}}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    const QJsonArray clips = r.value(QStringLiteral("clips")).toArray();
    QCOMPARE(clips.size(), 3);
    QVERIFY(qAbs(clips.at(1).toObject().value(QStringLiteral("start")).toDouble() - 1.0) < 0.01);
    QVERIFY(qAbs(r.value(QStringLiteral("end")).toDouble() - 2.5) < 0.01);
    // One step back empties the timeline again.
    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());
    int total = 0;
    for (const drift::Track &t : state.project()->tracks())
        total += t.clips.size();
    QCOMPARE(total, 0);
}

void McpTest::cutWordsByTextAndIndex()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("half-tone.wav"));
    QVERIFY(writeHalfSilentTone(source));
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = placeWithTranscript(dispatcher, state, source);

    const QJsonObject dry = dispatcher.applyOne(QStringLiteral("cut_words"),
                                                {{QStringLiteral("clip"), clip}, {QStringLiteral("text"), QStringLiteral("um")},
                                                 {QStringLiteral("dry_run"), true}});
    QVERIFY2(dry.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(dry).toJson(QJsonDocument::Compact)));
    QCOMPARE(clipsOnTrackOf(state, clip).size(), 1);
    const QJsonObject cut = dry.value(QStringLiteral("removed")).toArray().at(0).toObject();
    // Gap before "um" is 0.9–1.5, after it 1.7–2.0: the cut keeps 50 ms beside the kept words.
    QVERIFY(qAbs(cut.value(QStringLiteral("start")).toDouble() - 0.95) < 1e-3);
    QVERIFY(qAbs(cut.value(QStringLiteral("end")).toDouble() - 1.95) < 1e-3);

    QJsonObject r = dispatcher.applyOne(QStringLiteral("cut_words"),
                                        {{QStringLiteral("clip"), clip}, {QStringLiteral("text"), QStringLiteral("um")}});
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QList<drift::Clip> pieces = clipsOnTrackOf(state, clip);
    QCOMPARE(pieces.size(), 2);
    QCOMPARE(pieces[0].timelineEnd(), drift::secondsToUs(0.95));
    QCOMPARE(pieces[1].srcIn, drift::secondsToUs(1.95));
    QCOMPARE(pieces[1].timelineStart, pieces[0].timelineEnd());

    // By index on the (now second) piece: word 4 is "phrase".
    r = dispatcher.applyOne(QStringLiteral("cut_words"),
                            {{QStringLiteral("clip"), pieces[1].id}, {QStringLiteral("words"), QJsonArray{QJsonValue(QJsonArray{4, 4})}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    QCOMPARE(r.value(QStringLiteral("removed_words")).toArray().at(0).toObject().value(QStringLiteral("text")).toString(),
             QStringLiteral("phrase"));
    QCOMPARE(clipsOnTrackOf(state, clip).size(), 3);

    QCOMPARE(dispatcher.applyOne(QStringLiteral("cut_words"), {{QStringLiteral("clip"), clip}, {QStringLiteral("text"), QStringLiteral("zebra")}})
                 .value(QStringLiteral("error")).toString(),
             QStringLiteral("not_found"));
}

void McpTest::getWaveformImageReportsWords()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("half-tone.wav"));
    QVERIFY(writeHalfSilentTone(source));
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString clip = placeWithTranscript(dispatcher, state, source);
    const QJsonObject reply = dispatcher.applyOne(QStringLiteral("get_waveform"),
                                                  {{QStringLiteral("clip"), clip}, {QStringLiteral("image"), true}});
    // An image reply carries its metadata as the text part beside the PNG.
    const QJsonObject r = QJsonDocument::fromJson(
        reply.value(QStringLiteral("content")).toArray().at(0).toObject().value(QStringLiteral("text")).toString().toUtf8()).object();
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson(QJsonDocument::Compact).left(400)));
    const QJsonArray words = r.value(QStringLiteral("words")).toArray();
    QCOMPARE(words.size(), 6);
    QCOMPARE(words.at(3).toObject().value(QStringLiteral("i")).toInt(), 3);
    QVERIFY(r.value(QStringLiteral("image")).toObject().value(QStringLiteral("lanes")).toArray().contains(QStringLiteral("words")));
}

// The words lane of the timeline waveform reads what the mixer plays: mute, hide and solo apply.
void McpTest::getWaveformWordsFollowTrackAudibility()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available");
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("half-tone.wav"));
    QVERIFY(writeHalfSilentTone(source));
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString a = placeWithTranscript(dispatcher, state, source);
    const QString b = importAndPlace(dispatcher, source, 10.0);
    QVERIFY(!a.isEmpty() && !b.isEmpty());

    drift::Project &project = *state.project();
    QString aAsset, bAsset;
    drift::Track other{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    for (drift::Track &track : project.tracks()) {
        for (int i = 0; i < track.clips.size(); ++i) {
            if (track.clips.at(i).id == a)
                aAsset = track.clips.at(i).assetId;
            if (track.clips.at(i).id == b) {
                bAsset = track.clips.at(i).assetId;
                other.clips.append(track.clips.at(i));
                track.clips.removeAt(i);
                --i;
            }
        }
    }
    QCOMPARE(other.clips.size(), 1);
    if (bAsset != aAsset)
        project.setTranscript(bAsset, project.transcript(aAsset));
    project.tracks().append(other);
    project.ensureTrackIds();
    const int trackB = int(project.tracks().size()) - 1;

    // Returns the reply's text part; words land in `a` (before 5 s) or `b` (from 10 s). `replyOk`
    // keeps a silent mix honest: an error reply would also have no words.
    bool replyOk = false;
    const auto read = [&](const QJsonObject &args, int &inA, int &inB, bool *hasWordsLane = nullptr) {
        const QJsonObject reply = dispatcher.applyOne(QStringLiteral("get_waveform"), args);
        const QJsonObject r = QJsonDocument::fromJson(
            reply.value(QStringLiteral("content")).toArray().at(0).toObject().value(QStringLiteral("text")).toString().toUtf8()).object();
        replyOk = r.value(QStringLiteral("ok")).toBool();
        inA = inB = 0;
        for (const QJsonValue &v : r.value(QStringLiteral("words")).toArray()) {
            const double start = v.toObject().value(QStringLiteral("start")).toDouble();
            (start < 5.0 ? inA : inB)++;
        }
        if (hasWordsLane)
            *hasWordsLane = r.value(QStringLiteral("image")).toObject().value(QStringLiteral("lanes")).toArray().contains(QStringLiteral("words"));
        return r;
    };
    const QJsonObject timeline{{QStringLiteral("start"), 0}, {QStringLiteral("duration"), 15}, {QStringLiteral("image"), true}};
    int inA = 0, inB = 0;

    read(timeline, inA, inB);
    QVERIFY(replyOk);
    QCOMPARE(inA, 6);
    QCOMPARE(inB, 6);

    state.setTrackSolo(trackB, true);
    read(timeline, inA, inB);
    QVERIFY(replyOk);
    QCOMPARE(inA, 0);
    QCOMPARE(inB, 6);

    state.setTrackHidden(trackB, true);
    bool lane = true;
    read(timeline, inA, inB, &lane);
    QVERIFY(replyOk);
    QCOMPARE(inA + inB, 0);
    QVERIFY(!lane);

    state.setTrackHidden(trackB, false);
    state.setTrackMuted(trackB, true);
    read(timeline, inA, inB);
    QVERIFY(replyOk);
    QCOMPARE(inA + inB, 0);

    state.setTrackSolo(trackB, false);
    read(timeline, inA, inB);
    QVERIFY(replyOk);
    QCOMPARE(inA, 6);
    QCOMPARE(inB, 0);

    // Clip mode reads that clip whatever its track's state.
    read({{QStringLiteral("clip"), b}, {QStringLiteral("image"), true}}, inA, inB);
    QVERIFY(replyOk);
    QCOMPARE(inA + inB, 6);
}

// The proxy suggestion on import follows the preference, decided in the library so it also
// holds for an agent's import with nobody watching: ask (suggested), always (queued), never.
void McpTest::proxySuggestionFollowsThePreference()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a video fixture");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AssetLibrary library;
    AppController state(&library);
    const QString saved = state.preferences()->proxySuggestion();
    const bool proxiesWere = drift::ReverseProxyCache::previewProxiesEnabled;
    const auto restore = qScopeGuard([&] {
        state.preferences()->setProxySuggestion(saved);
        drift::ReverseProxyCache::previewProxiesEnabled = proxiesWere;
    });
    drift::ReverseProxyCache::previewProxiesEnabled = true;
    drift::mcp::McpDispatcher dispatcher(&state);

    const auto importHeavy = [&](const QString &mode, int n) {
        state.preferences()->setProxySuggestion(mode);
        // Over 1080 on the short side: a clip Drift offers a proxy for.
        const QString path = dir.filePath(QStringLiteral("heavy-%1.mp4").arg(n));
        if (!runFfmpeg({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                        QStringLiteral("color=c=gray:s=1440x1440:d=0.2:r=5"), QStringLiteral("-c:v"),
                        QStringLiteral("mpeg4"), path}))
            return qMakePair(QStringList{QStringLiteral("ffmpeg failed")}, QString());
        QSignalSpy spy(&library, &AssetLibrary::importSuggestions);
        const QJsonObject imported = dispatcher.applyOne(QStringLiteral("import_media"),
                                                         {{QStringLiteral("paths"), QJsonArray{path}}});
        const QString id = imported.value(QStringLiteral("assets")).toArray().first().toObject()
                               .value(QStringLiteral("id")).toString();
        QStringList suggested;
        for (const QList<QVariant> &args : std::as_const(spy))
            suggested += args.at(0).toStringList();
        return qMakePair(suggested, id);
    };

    const auto [asked, askedId] = importHeavy(QStringLiteral("ask"), 1);
    QCOMPARE(asked, QStringList{askedId});
    QCOMPARE(library.proxyState(askedId), QStringLiteral("none"));

    const auto [never, neverId] = importHeavy(QStringLiteral("never"), 2);
    QVERIFY(never.isEmpty());
    QCOMPARE(library.proxyState(neverId), QStringLiteral("none"));

    // "always" queues once the sidecar scan has looked for a proxy already on disk.
    const auto [always, alwaysId] = importHeavy(QStringLiteral("always"), 3);
    QVERIFY(always.isEmpty());
    QTRY_VERIFY2(library.proxyState(alwaysId) != QLatin1String("none"), qPrintable(library.proxyState(alwaysId)));
    library.cancelProxies();

    // Cancelling proxies before the deferred scan lands: nothing starts afterwards.
    state.preferences()->setProxySuggestion(QStringLiteral("always"));
    const QString cancelled = dir.filePath(QStringLiteral("heavy-5.mp4"));
    QVERIFY(runFfmpeg({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                       QStringLiteral("color=c=gray:s=1440x1440:d=0.2:r=5"), QStringLiteral("-c:v"),
                       QStringLiteral("mpeg4"), cancelled}));
    const QString cancelledId = dispatcher.applyOne(QStringLiteral("import_media"), {{QStringLiteral("paths"), QJsonArray{cancelled}}})
                                    .value(QStringLiteral("assets")).toArray().first().toObject().value(QStringLiteral("id")).toString();
    library.cancelProxies();
    QTRY_VERIFY_WITH_TIMEOUT(library.backgroundJobsIdle(), 30000);
    QCoreApplication::processEvents();
    QCOMPARE(library.proxyState(cancelledId), QStringLiteral("none"));

    // A clip whose generated proxy is already on disk: found, not encoded again.
    const QString prepared = dir.filePath(QStringLiteral("heavy-4.mp4"));
    QVERIFY(runFfmpeg({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                       QStringLiteral("color=c=gray:s=1440x1440:d=0.2:r=5"), QStringLiteral("-c:v"),
                       QStringLiteral("mpeg4"), prepared}));
    const QString existingProxy = drift::generatedProxyPath(prepared, drift::ReverseProxyCache::previewProxyShortSide);
    QDir().mkpath(QFileInfo(existingProxy).absolutePath());
    QVERIFY(runFfmpeg({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                       QStringLiteral("color=c=gray:s=720x720:d=0.2:r=5"), QStringLiteral("-c:v"),
                       QStringLiteral("mpeg4"), existingProxy}));
    const QDateTime proxyTime = QFileInfo(existingProxy).lastModified();
    state.preferences()->setProxySuggestion(QStringLiteral("always"));
    QSignalSpy jobs(&library, &AssetLibrary::proxyJobsChanged);
    const QJsonObject imported = dispatcher.applyOne(QStringLiteral("import_media"),
                                                     {{QStringLiteral("paths"), QJsonArray{prepared}}});
    const QString preparedId = imported.value(QStringLiteral("assets")).toArray().first().toObject()
                                   .value(QStringLiteral("id")).toString();
    QTRY_COMPARE(library.proxyState(preparedId), QStringLiteral("ready"));
    QTRY_VERIFY_WITH_TIMEOUT(library.pendingProbeCount() == 0 && library.pendingProxyCount() == 0, 15000);
    QCOMPARE(library.proxyState(preparedId), QStringLiteral("ready"));
    QCOMPARE(QFileInfo(existingProxy).lastModified(), proxyTime);
    QFile::remove(existingProxy);

    // The agent can set it, and reads it back.
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_ui_preferences"), {{QStringLiteral("proxySuggestion"), QStringLiteral("never")}})
                 .value(QStringLiteral("proxySuggestion")).toString(),
             QStringLiteral("never"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("get_ui_preferences"), {}).value(QStringLiteral("proxySuggestion")).toString(),
             QStringLiteral("never"));

    // always starts transcodes on every later import, so it is the user's to choose.
    QVERIFY(!dispatcher.applyOne(QStringLiteral("set_ui_preferences"), {{QStringLiteral("proxySuggestion"), QStringLiteral("always")}})
                 .value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.preferences()->proxySuggestion(), QStringLiteral("never"));
}

// replace_asset re-reads the file, also at the same path with new content, and the reply carries
// the asset as now probed -- it used to return before the probe, with no duration at all.
void McpTest::replaceAssetWaitsForTheReprobe()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate audio fixtures");
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("vo.wav"));
    QVERIFY(writeClickTrack(path, 4));
    const QJsonObject imported = dispatcher.applyOne(QStringLiteral("import_media"),
                                                     {{QStringLiteral("paths"), QJsonArray{path}}});
    QVERIFY2(imported.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(imported).toJson()));
    const QString assetId = state.project()->assetOrder().first();

    // Same path, shorter content.
    const QString staged = dir.filePath(QStringLiteral("staged.wav"));
    QVERIFY(writeClickTrack(staged, 2) && QFile::remove(path) && QFile::rename(staged, path));
    QJsonObject replaced = dispatcher.applyOne(QStringLiteral("replace_asset"),
                                               {{QStringLiteral("asset"), assetId}, {QStringLiteral("path"), path}});
    QVERIFY2(replaced.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(replaced).toJson()));
    QCOMPARE(replaced.value(QStringLiteral("reprobed")).toArray(), QJsonArray{assetId});
    const QJsonArray assets = replaced.value(QStringLiteral("assets")).toArray();
    QCOMPARE(assets.size(), 1);
    QCOMPARE(qRound(assets.first().toObject().value(QStringLiteral("dur")).toDouble()), 2);
    QCOMPARE(qRound(drift::usToSeconds(state.project()->asset(assetId)->durationUs)), 2);

    // A different file, longer.
    const QString other = dir.filePath(QStringLiteral("other.wav"));
    QVERIFY(writeClickTrack(other, 3));
    replaced = dispatcher.applyOne(QStringLiteral("replace_asset"),
                                   {{QStringLiteral("asset"), assetId}, {QStringLiteral("path"), other}});
    QVERIFY2(replaced.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(replaced).toJson()));
    QCOMPARE(qRound(replaced.value(QStringLiteral("assets")).toArray().first().toObject().value(QStringLiteral("dur")).toDouble()), 3);

    // A file that can't be read fails the replace, reported as such, and the asset keeps its media.
    const QString bad = dir.filePath(QStringLiteral("bad.wav"));
    {
        QFile f(bad);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not audio");
    }
    replaced = dispatcher.applyOne(QStringLiteral("replace_asset"),
                                   {{QStringLiteral("asset"), assetId}, {QStringLiteral("path"), bad}});
    QCOMPARE(replaced.value(QStringLiteral("error")).toString(), QStringLiteral("replace_failed"));
    QVERIFY(!replaced.value(QStringLiteral("detail")).toString().isEmpty());
    QVERIFY(!library.isImportPending(assetId));
    QCOMPARE(state.project()->asset(assetId)->path, QFileInfo(other).absoluteFilePath());
}

void McpTest::proxyLocationPreference()
{
    // The folder is written to QSettings: keep it away from the user's own.
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTestProxyLocation"));
    QSettings().remove(QStringLiteral("proxy"));
    const auto restore = qScopeGuard([&] {
        QSettings().remove(QStringLiteral("proxy"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto set = [&](const QJsonObject &args) { return dispatcher.applyOne(QStringLiteral("set_ui_preferences"), args); };
    const auto errorOf = [](const QJsonObject &r) { return r.value(QStringLiteral("error")).toString(); };

    QJsonObject r = dispatcher.applyOne(QStringLiteral("get_ui_preferences"), {});
    QCOMPARE(r.value(QStringLiteral("proxyLocation")).toString(), QStringLiteral("beside"));
    QCOMPARE(r.value(QStringLiteral("proxyFolder")).toString(), QString());

    // Folder mode needs a folder, nothing changes on a refusal.
    QCOMPARE(errorOf(set({{QStringLiteral("proxyLocation"), QStringLiteral("folder")}})), QStringLiteral("bad_args"));
    QCOMPARE(errorOf(set({{QStringLiteral("proxyLocation"), QStringLiteral("elsewhere")}})), QStringLiteral("bad_args"));
    QCOMPARE(errorOf(set({{QStringLiteral("proxyFolder"), QStringLiteral("relative/x")}})), QStringLiteral("bad_args"));
    QCOMPARE(errorOf(set({{QStringLiteral("proxyFolder"), dir.filePath(QStringLiteral("missing"))}})), QStringLiteral("bad_args"));
    QCOMPARE(errorOf(set({{QStringLiteral("proxyFolder"), drift::reverseCacheDir()}})), QStringLiteral("bad_args"));
    QCOMPARE(state.preferences()->proxyFolder(), QString());
    QCOMPARE(state.preferences()->proxyLocation(), QStringLiteral("beside"));

    r = set({{QStringLiteral("proxyFolder"), dir.path()}, {QStringLiteral("proxyLocation"), QStringLiteral("folder")}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("proxyLocation")).toString(), QStringLiteral("folder"));
    QCOMPARE(r.value(QStringLiteral("proxyFolder")).toString(), QDir::cleanPath(dir.path()));
    r = dispatcher.applyOne(QStringLiteral("get_ui_preferences"), {});
    QCOMPARE(r.value(QStringLiteral("proxyLocation")).toString(), QStringLiteral("folder"));
    QCOMPARE(r.value(QStringLiteral("proxyFolder")).toString(), QDir::cleanPath(dir.path()));
    QCOMPARE(library.proxyFolder(), QDir::cleanPath(dir.path()));
    QCOMPARE(library.proxyLocation(), drift::ProxyLocation::Folder);

    // Switching mode keeps the remembered folder; the cache needs none.
    r = set({{QStringLiteral("proxyLocation"), QStringLiteral("cache")}});
    QCOMPARE(r.value(QStringLiteral("proxyLocation")).toString(), QStringLiteral("cache"));
    QCOMPARE(r.value(QStringLiteral("proxyFolder")).toString(), QDir::cleanPath(dir.path()));
    // A bad key in the same call changes nothing: the size check runs first.
    QCOMPARE(errorOf(set({{QStringLiteral("proxyLocation"), QStringLiteral("beside")}, {QStringLiteral("proxySize"), 500}})),
             QStringLiteral("bad_args"));
    QCOMPARE(state.preferences()->proxyLocation(), QStringLiteral("cache"));
}

void McpTest::proxyOpsCreateCheckAndRemove()
{
    if (ffmpegPath().isEmpty())
        QSKIP("ffmpeg not available to generate a test clip");
    QTemporaryDir dir;
    const QString video = dir.filePath(QStringLiteral("small.mp4"));
    QVERIFY(runFfmpeg({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                       QStringLiteral("testsrc2=size=320x180:rate=25:duration=2"), QStringLiteral("-c:v"),
                       QStringLiteral("libx264"), QStringLiteral("-preset"), QStringLiteral("ultrafast"),
                       QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), video}));
    const QString still = dir.filePath(QStringLiteral("still.png"));
    {
        QImage image(64, 36, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QVERIFY(image.save(still));
    }
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    // Global preferences: put them back however the test ends.
    const bool usedProxies = state.playback()->useProxies();
    const int oldSize = state.playback()->proxySize();
    const auto restore = qScopeGuard([&] {
        state.playback()->setUseProxies(usedProxies);
        state.playback()->setProxySize(oldSize);
    });
    const QString clip = importAndPlace(dispatcher, video, 0.0);
    QVERIFY(!clip.isEmpty());
    QJsonObject r = dispatcher.applyOne(QStringLiteral("import_media"), {{QStringLiteral("paths"), QJsonArray{still}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    const QString image = r.value(QStringLiteral("assets")).toArray().at(0).toObject().value(QStringLiteral("id")).toString();
    const QString asset = library.assetIdForPath(video);
    QVERIFY(!asset.isEmpty() && !image.isEmpty());

    const auto stateOf = [&](const QString &id) {
        const QJsonObject status = dispatcher.applyOne(QStringLiteral("proxy_status"), {{QStringLiteral("assets"), QJsonArray{id}}});
        return status.value(QStringLiteral("proxies")).toArray().at(0).toObject().value(QStringLiteral("state")).toString();
    };

    // Every video by default; the image isn't one.
    r = dispatcher.applyOne(QStringLiteral("proxy_status"), {});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("proxies")).toArray().size(), 1);
    QCOMPARE(r.value(QStringLiteral("counts")).toObject().value(QStringLiteral("none")).toInt(), 1);
    QVERIFY(r.value(QStringLiteral("queue")).toObject().contains(QStringLiteral("busy")));
    // list_assets shows the state for videos only.
    for (const QJsonValue &v : dispatcher.applyOne(QStringLiteral("list_assets"), {}).value(QStringLiteral("assets")).toArray()) {
        const QJsonObject row = v.toObject();
        if (row.value(QStringLiteral("id")).toString() == asset)
            QCOMPARE(row.value(QStringLiteral("proxy")).toString(), QStringLiteral("none"));
        else
            QVERIFY(!row.contains(QStringLiteral("proxy")));
    }

    // Refusals.
    QCOMPARE(dispatcher.applyOne(QStringLiteral("create_proxies"), {}).value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("create_proxies"), {{QStringLiteral("assets"), QJsonArray{QStringLiteral("nope")}}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("create_proxies"), {{QStringLiteral("assets"), QJsonArray{asset}}, {QStringLiteral("all"), true}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    // A small H.264 file doesn't preview slowly, and an image gets no proxy.
    r = dispatcher.applyOne(QStringLiteral("create_proxies"), {{QStringLiteral("all_slow"), true}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("queued")).toArray().size(), 0);
    QCOMPARE(r.value(QStringLiteral("not_slow")).toInt(), 1);
    r = dispatcher.applyOne(QStringLiteral("create_proxies"), {{QStringLiteral("assets"), QJsonArray{image}}});
    QCOMPARE(r.value(QStringLiteral("skipped")).toArray().at(0).toObject().value(QStringLiteral("reason")).toString(), QStringLiteral("not_video"));

    // By clip: its asset is queued, built in the background, not an undo step.
    const int undoBefore = state.undoIndex();
    r = dispatcher.applyOne(QStringLiteral("create_proxies"), {{QStringLiteral("clips"), QJsonArray{clip}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("queued")).toArray(), QJsonArray{asset});
    QTRY_COMPARE_WITH_TIMEOUT(stateOf(asset), QStringLiteral("ready"), 60000);
    QCOMPARE(state.undoIndex(), undoBefore);
    QVERIFY(library.hasProxyForPath(video));
    {
        // A ready row says where the proxy lives; every reply tail names where new ones go.
        const QJsonObject status = dispatcher.applyOne(QStringLiteral("proxy_status"), {{QStringLiteral("assets"), QJsonArray{asset}}});
        const QJsonObject row = status.value(QStringLiteral("proxies")).toArray().at(0).toObject();
        QCOMPARE(row.value(QStringLiteral("location")).toString(), library.proxyWhere(asset));
        QVERIFY(!row.value(QStringLiteral("location")).toString().isEmpty());
        QVERIFY(QFileInfo::exists(row.value(QStringLiteral("path")).toString()));
        QCOMPARE(status.value(QStringLiteral("proxyLocation")).toString(), state.preferences()->proxyLocation());
        QVERIFY(status.contains(QStringLiteral("proxyFolder")));
    }
    r = dispatcher.applyOne(QStringLiteral("create_proxies"), {{QStringLiteral("assets"), QJsonArray{asset}}});
    QCOMPARE(r.value(QStringLiteral("queued")).toArray().size(), 0);
    QCOMPARE(r.value(QStringLiteral("already")).toArray().at(0).toObject().value(QStringLiteral("state")).toString(), QStringLiteral("ready"));

    // Preview settings.
    QCOMPARE(dispatcher.applyOne(QStringLiteral("set_ui_preferences"), {{QStringLiteral("proxySize"), 500}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    r = dispatcher.applyOne(QStringLiteral("set_ui_preferences"), {{QStringLiteral("useProxies"), true}});
    QVERIFY(r.value(QStringLiteral("useProxies")).toBool());
    QVERIFY(state.playback()->useProxies());
    QVERIFY(dispatcher.applyOne(QStringLiteral("get_ui_preferences"), {}).value(QStringLiteral("useProxies")).toBool());

    // Removing deletes the file Drift made.
    r = dispatcher.applyOne(QStringLiteral("remove_proxies"), {{QStringLiteral("assets"), QJsonArray{asset, image}}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("removed")).toArray(), QJsonArray{asset});
    QCOMPARE(r.value(QStringLiteral("kept")).toArray().at(0).toObject().value(QStringLiteral("reason")).toString(), QStringLiteral("not_video"));
    QCOMPARE(stateOf(asset), QStringLiteral("none"));
    QVERIFY(!library.hasProxyForPath(video));

    // Cancelling empties the queue. The build's job winds down on the event loop, so the
    // asset is still "building" right after; asking again queues it to start after.
    r = dispatcher.applyOne(QStringLiteral("create_proxies"), {{QStringLiteral("all"), true}});
    QCOMPARE(r.value(QStringLiteral("queued")).toArray(), QJsonArray{asset});
    r = dispatcher.applyOne(QStringLiteral("cancel_proxies"), {});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("cancelled")).toInt(), 1);
    QCOMPARE(library.proxyQueuedCount(), 0);
    r = dispatcher.applyOne(QStringLiteral("create_proxies"), {{QStringLiteral("all"), true}});
    QCOMPARE(r.value(QStringLiteral("queued")).toArray(), QJsonArray{asset});
    const auto statusRow = [&] {
        return QJsonDocument(dispatcher.applyOne(QStringLiteral("proxy_status"), {{QStringLiteral("assets"), QJsonArray{asset}}}))
            .toJson(QJsonDocument::Compact);
    };
    QTRY_VERIFY2_WITH_TIMEOUT(stateOf(asset) == QStringLiteral("ready"), statusRow().constData(), 60000);
    QTRY_VERIFY_WITH_TIMEOUT(!library.proxyBusy(), 30000);

    // A clip with no media is reported, not dropped.
    const QString text = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("t")}, {QStringLiteral("at"), 0.0}})
                             .value(QStringLiteral("id")).toString();
    r = dispatcher.applyOne(QStringLiteral("create_proxies"), {{QStringLiteral("clips"), QJsonArray{text}}});
    QCOMPARE(r.value(QStringLiteral("skipped")).toArray().at(0).toObject().value(QStringLiteral("reason")).toString(), QStringLiteral("no_media"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("create_proxies"), {{QStringLiteral("clips"), QJsonArray{1}}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    // A proxy made at another size isn't used until made again.
    const int other = oldSize == 360 ? 540 : 360;
    r = dispatcher.applyOne(QStringLiteral("set_ui_preferences"), {{QStringLiteral("proxySize"), other}});
    QCOMPARE(r.value(QStringLiteral("proxySize")).toInt(), other);
    QCOMPARE(stateOf(asset), QStringLiteral("none"));
    state.playback()->setProxySize(oldSize);
    QCOMPARE(stateOf(asset), QStringLiteral("ready"));
    QVERIFY(dispatcher.applyOne(QStringLiteral("remove_proxies"), {{QStringLiteral("all"), true}}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(stateOf(asset), QStringLiteral("none"));
}

// The bake ops over a hand-made bake file: list, staleness, refusals and deletes, with no encoder.
void McpTest::bakeOpsListDeleteAndRefuse()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpTest"));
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
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *tool, const QJsonObject &args = {}) {
        return dispatcher.applyOne(QLatin1String(tool), args);
    };
    const auto okOf = [](const QJsonObject &r) { return r.value(QStringLiteral("ok")).toBool(); };
    const auto codeOf = [](const QJsonObject &r) { return r.value(QStringLiteral("error")).toString(); };

    const QJsonObject added = call("add_text", {{QStringLiteral("text"), QStringLiteral("Hello")}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(okOf(added), qPrintable(dump(added)));
    QString clip = added.value(QStringLiteral("clip")).toString();
    if (clip.isEmpty())
        clip = added.value(QStringLiteral("id")).toString();
    QVERIFY(!clip.isEmpty());

    state.project()->setId(uuid);
    const int fps = state.project()->fps();
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    {
        auto file = drift::BakeFile::open(path);
        QVERIFY(file);
        const QString id = file->beginBake(0, fps, 2, 2, 1, QByteArrayLiteral("x"),
                                           bakeFingerprint(*state.project(), 0, fps));
        QVERIFY(!id.isEmpty());
        QVERIFY(file->appendGop(id, 0, QByteArray(fps, 'x'), QVector<quint32>(fps, 1)));
        QVERIFY(file->commit());
    }

    // No tracksChanged: the first list_bakes binds the file itself.
    QJsonObject r = call("list_bakes");
    QVERIFY2(okOf(r), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("n")).toInt(), 1);
    QCOMPARE(r.value(QStringLiteral("stale")).toInt(), 0);
    QCOMPARE(r.value(QStringLiteral("quality")).toString(), QStringLiteral("balanced"));
    QJsonObject row = r.value(QStringLiteral("bakes")).toArray().at(0).toObject();
    QCOMPARE(row.value(QStringLiteral("state")).toString(), QStringLiteral("fresh"));
    QCOMPARE(row.value(QStringLiteral("start")).toDouble(), 0.0);
    QCOMPARE(row.value(QStringLiteral("end")).toDouble(), 1.0);
    const QString id = row.value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());

    // An edit under it makes it stale; undo makes it fresh again.
    QVERIFY(okOf(call("set_text", {{QStringLiteral("clip"), clip}, {QStringLiteral("text"), QStringLiteral("Bye")}})));
    r = call("list_bakes");
    QCOMPARE(r.value(QStringLiteral("stale")).toInt(), 1);
    QCOMPARE(r.value(QStringLiteral("bakes")).toArray().at(0).toObject().value(QStringLiteral("state")).toString(),
             QStringLiteral("stale"));
    state.undo();
    r = call("list_bakes");
    QCOMPARE(r.value(QStringLiteral("stale")).toInt(), 0);

    // Refusals.
    const auto expect = [&](const QJsonObject &reply, const char *code) {
        QVERIFY2(!okOf(reply) && codeOf(reply) == QLatin1String(code), qPrintable(dump(reply)));
    };
    expect(call("rebake"), "bad_args");
    expect(call("rebake", {{QStringLiteral("id"), id}, {QStringLiteral("stale"), true}}), "bad_args");
    expect(call("delete_bake"), "bad_args");
    expect(call("bake_range", {{QStringLiteral("from"), 2.0}, {QStringLiteral("to"), 1.0}}), "bad_args");
    expect(call("bake_range", {{QStringLiteral("from"), -1.0}, {QStringLiteral("to"), 1.0}}), "bad_args");
    expect(call("bake_range", {{QStringLiteral("from"), 1000.0}, {QStringLiteral("to"), 1001.0}}), "bad_args");
    expect(call("rebake", {{QStringLiteral("id"), QStringLiteral("nope")}}), "not_found");
    expect(call("rebake", {{QStringLiteral("id"), QStringLiteral("pending")}}), "not_found");
    expect(call("delete_bake", {{QStringLiteral("id"), QStringLiteral("nope")}}), "not_found");
    r = call("cancel_bake");
    QVERIFY(okOf(r));
    QCOMPARE(r.value(QStringLiteral("cancelled")).toBool(), false);

    const auto opOf = [](const char *tool) {
        return QJsonObject{{QStringLiteral("tool"), QLatin1String(tool)}};
    };
    r = dispatcher.apply({{QStringLiteral("atomic"), true}, {QStringLiteral("ops"), QJsonArray{opOf("bake_range")}}});
    QVERIFY(!okOf(r));
    QVERIFY2(dump(r).contains(QStringLiteral("bake_range")), qPrintable(dump(r)));
    r = dispatcher.apply({{QStringLiteral("atomic"), true}, {QStringLiteral("ops"), QJsonArray{opOf("list_bakes")}}});
    QVERIFY2(okOf(r), qPrintable(dump(r)));

    // Delete: only the index; the project and its history are untouched.
    const int steps = int(state.undoHistory().size());
    const bool dirty = state.projectFile()->hasUnsavedChanges();
    r = call("delete_bake", {{QStringLiteral("id"), id}});
    QVERIFY2(okOf(r), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("deleted")).toArray().at(0).toString(), id);
    QCOMPARE(call("list_bakes").value(QStringLiteral("n")).toInt(), 0);
    QVERIFY(QFile::exists(path));
    QCOMPARE(int(state.undoHistory().size()), steps);
    QCOMPARE(state.projectFile()->hasUnsavedChanges(), dirty);
    r = call("wait_idle", {{QStringLiteral("kinds"), QJsonArray{QStringLiteral("bake")}}});
    QCOMPARE(r.value(QStringLiteral("idle")).toBool(), true);

    // A composite open: bakes are of the main timeline.
    QVERIFY(okOf(call("select_clip", {{QStringLiteral("clip"), clip}})));
    QVERIFY(okOf(call("make_composite")));
    const QJsonObject comp = call("list_composites");
    const QString sequence = comp.value(QStringLiteral("composites")).toArray().at(0).toObject()
                                 .value(QStringLiteral("sequence")).toString();
    QVERIFY2(!sequence.isEmpty(), qPrintable(dump(comp)));
    QVERIFY(okOf(call("open_composite", {{QStringLiteral("sequence"), sequence}})));
    expect(call("bake_range", {{QStringLiteral("from"), 0.0}, {QStringLiteral("to"), 1.0}}), "bad_args");
    QVERIFY(okOf(call("open_composite", {{QStringLiteral("main"), true}})));

    QCOMPARE(drift::mcp::toolboxForOp(QStringLiteral("bake_range")), QStringLiteral("playback"));
    QVERIFY(drift::mcp::isReadOnlyOp(QStringLiteral("list_bakes")));
    QVERIFY(!drift::mcp::isReadOnlyOp(QStringLiteral("bake_range")));
}

// A real bake through the encoder: queued, finished, stale after an edit, rebaked and deleted.
void McpTest::bakeRangeBakesAndGoesStale()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpTest"));
    const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString path = QDir(drift::cacheRoot()).filePath(QStringLiteral("bakes/%1.driftbake").arg(uuid));
    const auto cleanup = qScopeGuard([&] {
        QFile::remove(path);
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *tool, const QJsonObject &args = {}) {
        return dispatcher.applyOne(QLatin1String(tool), args);
    };
    const auto okOf = [](const QJsonObject &r) { return r.value(QStringLiteral("ok")).toBool(); };
    const auto waitBake = [&] {
        const QJsonObject w = call("wait_idle", {{QStringLiteral("kinds"), QJsonArray{QStringLiteral("bake")}},
                                                 {QStringLiteral("timeout"), 120}});
        QVERIFY2(okOf(w) && w.value(QStringLiteral("idle")).toBool(), qPrintable(dump(w)));
    };

    QVERIFY(okOf(call("set_project_setup", {{QStringLiteral("width"), 320}, {QStringLiteral("height"), 180},
                                            {QStringLiteral("fps"), 30}})));
    state.project()->setId(uuid);
    const QJsonObject added = call("add_text", {{QStringLiteral("text"), QStringLiteral("Hello")}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(okOf(added), qPrintable(dump(added)));
    QString clip = added.value(QStringLiteral("clip")).toString();
    if (clip.isEmpty())
        clip = added.value(QStringLiteral("id")).toString();

    QJsonObject r = call("bake_range", {{QStringLiteral("from"), 0.0}, {QStringLiteral("to"), 1.0}});
    QVERIFY2(okOf(r), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("start")).toDouble(), 0.0);
    QCOMPARE(r.value(QStringLiteral("end")).toDouble(), 1.0);
    // The job is running now: rebake and delete_bake by id are refused, and nothing is queued.
    QCOMPARE(call("list_bakes").value(QStringLiteral("busy")).toBool(), true);
    r = call("rebake", {{QStringLiteral("stale"), true}});
    QVERIFY2(r.value(QStringLiteral("error")).toString() == QLatin1String("conflict"), qPrintable(dump(r)));
    r = call("rebake", {{QStringLiteral("id"), QStringLiteral("pending")}});
    QVERIFY2(r.value(QStringLiteral("error")).toString() == QLatin1String("conflict"), qPrintable(dump(r)));
    r = call("delete_bake", {{QStringLiteral("id"), QStringLiteral("x")}});
    QVERIFY2(r.value(QStringLiteral("error")).toString() == QLatin1String("conflict"), qPrintable(dump(r)));
    QCOMPARE(call("list_bakes").value(QStringLiteral("queued")).toInt(), 0);
    waitBake();
    if (QTest::currentTestFailed())
        return;
    r = call("list_bakes");
    if (r.value(QStringLiteral("n")).toInt() == 0) {
        const QString message = state.lastMessage();
        if (message.contains(QStringLiteral("encoder"), Qt::CaseInsensitive)
            || message.contains(QStringLiteral("GPU"), Qt::CaseInsensitive))
            QSKIP(qPrintable(QStringLiteral("No encoder or GPU: %1").arg(message)));
        QFAIL(qPrintable(QStringLiteral("No bake produced: %1").arg(message)));
    }
    QCOMPARE(r.value(QStringLiteral("bakes")).toArray().at(0).toObject().value(QStringLiteral("state")).toString(),
             QStringLiteral("fresh"));
    const QString first = r.value(QStringLiteral("bakes")).toArray().at(0).toObject().value(QStringLiteral("id")).toString();
    QVERIFY(!call("inspect").contains(QStringLiteral("work_in")));

    QVERIFY(okOf(call("set_text", {{QStringLiteral("clip"), clip}, {QStringLiteral("text"), QStringLiteral("Bye")}})));
    r = call("list_bakes");
    QCOMPARE(r.value(QStringLiteral("stale")).toInt(), 1);
    r = call("rebake", {{QStringLiteral("stale"), true}});
    QVERIFY2(okOf(r), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("n")).toInt(), 1);
    waitBake();
    if (QTest::currentTestFailed())
        return;
    r = call("list_bakes");
    QCOMPARE(r.value(QStringLiteral("n")).toInt(), 1);
    QCOMPARE(r.value(QStringLiteral("stale")).toInt(), 0);
    const QJsonObject row = r.value(QStringLiteral("bakes")).toArray().at(0).toObject();
    QCOMPARE(row.value(QStringLiteral("state")).toString(), QStringLiteral("fresh"));
    QVERIFY(row.value(QStringLiteral("id")).toString() != first);

    r = call("delete_bake", {{QStringLiteral("all"), true}});
    QVERIFY2(okOf(r), qPrintable(dump(r)));
    waitBake();
    QCOMPARE(call("list_bakes").value(QStringLiteral("n")).toInt(), 0);
}

// Bakes are of the main timeline: from a composite's tab, Bake work area is refused.
void McpTest::bakeWorkAreaRefusedInCompositeTab()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpTest"));
    const QString projectId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString bakeFile = QDir(drift::cacheRoot()).filePath(QStringLiteral("bakes/%1.driftbake").arg(projectId));
    const auto cleanup = qScopeGuard([&] {
        QFile::remove(bakeFile);
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });

    AssetLibrary library;
    AppController state(&library);
    state.project()->setId(projectId);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *tool, const QJsonObject &args = {}) {
        return dispatcher.applyOne(QLatin1String(tool), args);
    };
    QVERIFY(call("add_text", {{QStringLiteral("text"), QStringLiteral("Hello")}, {QStringLiteral("at"), 0.0}})
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(call("set_work_area", {{QStringLiteral("in"), 0.0}, {QStringLiteral("out"), 1.0}})
                .value(QStringLiteral("ok")).toBool());

    const QString refusal = QStringLiteral("Pre-rendered sections are of the main timeline. Switch to it to pre-render.");
    state.newTimeline();
    QVERIFY(!state.activeSequenceId().isEmpty());
    state.bakes()->bakeWorkArea();
    QVERIFY(!state.bakes()->busy());
    QVERIFY(state.bakes()->bakes().isEmpty());
    QCOMPARE(state.lastMessage(), refusal);

    // Back on the main timeline the guard is gone (whether the bake itself runs needs an encoder).
    state.openSequence(QString());
    QVERIFY(state.activeSequenceId().isEmpty());
    state.bakes()->bakeWorkArea();
    QVERIFY(state.lastMessage() != refusal);
    state.bakes()->cancelBake();
    QTRY_VERIFY_WITH_TIMEOUT(!state.bakes()->busy(), 120000);
    state.bakes()->deleteAllBakes();
}

namespace {

// Test mode + a throwaway org/app so cacheRoot() lands in a test location; restored on scope exit.
struct BakeTestEnv
{
    QString org = QCoreApplication::organizationName();
    QString app = QCoreApplication::applicationName();
    QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString path;
    BakeTestEnv()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpTest"));
        QCoreApplication::setApplicationName(QStringLiteral("DriftMcpTest"));
        path = QDir(drift::cacheRoot()).filePath(QStringLiteral("bakes/%1.driftbake").arg(uuid));
    }
    ~BakeTestEnv()
    {
        QFile::remove(path);
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    }
};

// Writes a one-GOP bake over [start, end) of `project` and returns its id.
QString writeBake(const QString &path, const drift::Project &project, int start, int end)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return {};
    auto file = drift::BakeFile::open(path);
    if (!file)
        return {};
    const int n = end - start;
    const QString id = file->beginBake(start, end, 2, 2, 1, QByteArrayLiteral("x"), bakeFingerprint(project, start, end));
    if (id.isEmpty() || !file->appendGop(id, start, QByteArray(n, 'x'), QVector<quint32>(n, 1)) || !file->commit())
        return {};
    return id;
}

} // namespace

void McpTest::rebakeAllStaleSeesAnEditAtOnce()
{
    BakeTestEnv env;
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *tool, const QJsonObject &args = {}) {
        return dispatcher.applyOne(QLatin1String(tool), args);
    };
    const auto okOf = [](const QJsonObject &r) { return r.value(QStringLiteral("ok")).toBool(); };

    const QJsonObject added = call("add_text", {{QStringLiteral("text"), QStringLiteral("Hello")}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(okOf(added), qPrintable(dump(added)));
    QString clip = added.value(QStringLiteral("clip")).toString();
    if (clip.isEmpty())
        clip = added.value(QStringLiteral("id")).toString();
    QVERIFY(!clip.isEmpty());
    state.project()->setId(env.uuid);
    const int fps = state.project()->fps();
    QVERIFY(!writeBake(env.path, *state.project(), 0, fps).isEmpty());

    // The first list_bakes binds the file.
    QCOMPARE(call("list_bakes").value(QStringLiteral("stale")).toInt(), 0);
    QVERIFY(okOf(call("set_text", {{QStringLiteral("clip"), clip}, {QStringLiteral("text"), QStringLiteral("Bye")}})));
    // No event loop spin: the 300 ms re-check is still pending.
    QCOMPARE(state.bakes()->rebakeAllStale(), 1);

    state.bakes()->cancelBake();
    QTRY_VERIFY_WITH_TIMEOUT(!state.bakes()->busy(), 120000);
    state.bakes()->deleteAllBakes();
    QTRY_VERIFY(!state.bakes()->busy());
}

void McpTest::bakeStaleBadgeFollowsSourcesAndSetup()
{
    BakeTestEnv env;
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *tool, const QJsonObject &args = {}) {
        return dispatcher.applyOne(QLatin1String(tool), args);
    };
    const auto okOf = [](const QJsonObject &r) { return r.value(QStringLiteral("ok")).toBool(); };

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString png = dir.filePath(QStringLiteral("a.png"));
    QImage red(64, 64, QImage::Format_RGB32);
    red.fill(Qt::red);
    QVERIFY(red.save(png, "PNG"));
    const QJsonObject imported = call("import_media", {{QStringLiteral("paths"), QJsonArray{png}}});
    QVERIFY2(okOf(imported), qPrintable(dump(imported)));
    QVERIFY(imported.value(QStringLiteral("missing")).toArray().isEmpty());
    QVERIFY(!state.project()->assets().isEmpty());
    const drift::MediaAsset asset = state.project()->assets().begin().value();
    const QJsonObject placed = call("place_clip", {{QStringLiteral("asset"), asset.id}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(okOf(placed), qPrintable(dump(placed)));

    state.project()->setId(env.uuid);
    const int fps = state.project()->fps();
    QVERIFY(!writeBake(env.path, *state.project(), 0, fps).isEmpty());
    QCOMPARE(call("list_bakes").value(QStringLiteral("stale")).toInt(), 0);

    // Rewrite the source behind the controller's back: size and mtime both change.
    QImage blue(128, 128, QImage::Format_RGB32);
    blue.fill(Qt::blue);
    QVERIFY(blue.save(asset.path, "PNG"));
    {
        QFile f(asset.path);
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.setFileTime(QDateTime::currentDateTime().addSecs(5), QFileDevice::FileModificationTime));
    }
    // Nothing watches the file: no debounced re-check is scheduled until the app-state signal.
    QVERIFY(!state.bakes()->staleCheckPending());
    QCOMPARE(state.bakes()->staleCount(), 0);
    emit qGuiApp->applicationStateChanged(Qt::ApplicationActive);
    QTRY_COMPARE_WITH_TIMEOUT(state.bakes()->staleCount(), 1, 3000);

    // Project setup and background go through the edit path and re-check by themselves.
    // A second project id binds a fresh bake file (the first one is still bound to the old id).
    const QString secondId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString secondPath = QDir(drift::cacheRoot()).filePath(QStringLiteral("bakes/%1.driftbake").arg(secondId));
    const auto removeSecond = qScopeGuard([&] { QFile::remove(secondPath); });
    state.project()->setId(secondId);
    QVERIFY(!writeBake(secondPath, *state.project(), 0, fps).isEmpty());
    QCOMPARE(call("list_bakes").value(QStringLiteral("stale")).toInt(), 0);
    QVERIFY(okOf(call("set_background", {{QStringLiteral("color"), QStringLiteral("#ffff00ff")}})));
    QTRY_COMPARE_WITH_TIMEOUT(state.bakes()->staleCount(), 1, 3000);
    state.undo();
    QTRY_COMPARE_WITH_TIMEOUT(state.bakes()->staleCount(), 0, 3000);
    QVERIFY(okOf(call("set_project_setup", {{QStringLiteral("width"), state.project()->width()},
                                            {QStringLiteral("height"), state.project()->height()},
                                            {QStringLiteral("fps"), 25}})));
    QTRY_COMPARE_WITH_TIMEOUT(state.bakes()->staleCount(), 1, 3000);
}

void McpTest::bakeStaleBadgeFollowsBlurScale()
{
    BakeTestEnv env;
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    drift::Background background;
    background.kind = drift::BackgroundKind::Blur;
    state.project()->setBackground(background);
    state.project()->setId(env.uuid);
    QVERIFY(!writeBake(env.path, *state.project(), 0, state.project()->fps()).isEmpty());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("list_bakes"), {}).value(QStringLiteral("stale")).toInt(), 0);

    const QJsonObject scaled = dispatcher.applyOne(QStringLiteral("set_background"),
                                                   {{QStringLiteral("blurScalePercent"), 400}});
    QVERIFY2(scaled.value(QStringLiteral("ok")).toBool(), qPrintable(dump(scaled)));
    QCOMPARE(scaled.value(QStringLiteral("blurScalePercent")).toInt(), 400);
    QTRY_COMPARE_WITH_TIMEOUT(state.bakes()->staleCount(), 1, 3000);

    state.undo();
    QCOMPARE(state.project()->background().blurScalePercent, 100);
    QTRY_COMPARE_WITH_TIMEOUT(state.bakes()->staleCount(), 0, 3000);
}

void McpTest::splitBakeCountsSharedGopsOnce()
{
    BakeTestEnv env;
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto okOf = [](const QJsonObject &r) { return r.value(QStringLiteral("ok")).toBool(); };
    const QJsonObject added = dispatcher.applyOne(QStringLiteral("add_text"),
                                                  {{QStringLiteral("text"), QStringLiteral("Hello")}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(okOf(added), qPrintable(dump(added)));
    state.project()->setId(env.uuid);
    const int fps = state.project()->fps();
    QVERIFY(QDir().mkpath(QFileInfo(env.path).absolutePath()));
    {
        auto file = drift::BakeFile::open(env.path);
        QVERIFY(file);
        const QString id = file->beginBake(0, fps, 2, 2, 1, QByteArrayLiteral("x"), bakeFingerprint(*state.project(), 0, fps));
        QVERIFY(!id.isEmpty());
        QVERIFY(file->appendGop(id, 0, QByteArray(fps, 'x'), QVector<quint32>(fps, 1)));
        QVERIFY(file->commit());
        // The one GOP now straddles the cut and stays in both pieces.
        QVERIFY(file->removeRange(10, 20));
        QVERIFY(file->commit());
    }

    const QJsonObject r = dispatcher.applyOne(QStringLiteral("list_bakes"), {});
    QVERIFY2(okOf(r), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("n")).toInt(), 2);
    double sum = 0;
    for (const QJsonValue &v : r.value(QStringLiteral("bakes")).toArray()) {
        const QJsonObject row = v.toObject();
        const double bytes = row.value(QStringLiteral("bytes")).toDouble();
        sum += bytes;
        QCOMPARE(bytes, row.value(QStringLiteral("start")).toDouble() == 0.0 ? double(fps) : 0.0);
    }
    QCOMPARE(sum, double(fps));
    double modelSum = 0;
    for (const drift::BakeEntry &b : state.bakes()->bakes())
        modelSum += b.bytes;
    QCOMPARE(modelSum, double(fps));
}

void McpTest::rebakeAllStaleQueuesNothingWhileBusy()
{
    BakeTestEnv env;
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject added = dispatcher.applyOne(QStringLiteral("add_text"),
                                                  {{QStringLiteral("text"), QStringLiteral("Hello")}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(added.value(QStringLiteral("ok")).toBool(), qPrintable(dump(added)));
    state.project()->setId(env.uuid);
    const int fps = state.project()->fps();
    QVERIFY(!writeBake(env.path, *state.project(), 0, fps).isEmpty());
    QCOMPARE(dispatcher.applyOne(QStringLiteral("list_bakes"), {}).value(QStringLiteral("stale")).toInt(), 0);
    QVERIFY(dispatcher.applyOne(QStringLiteral("bake_range"), {{QStringLiteral("from"), 0.0}, {QStringLiteral("to"), 1.0}})
                .value(QStringLiteral("ok")).toBool());
    QVERIFY(state.bakes()->busy());
    QCOMPARE(state.bakes()->rebakeAllStale(), 0);
    state.bakes()->cancelBake();
    QTRY_VERIFY_WITH_TIMEOUT(!state.bakes()->busy(), 120000);
    state.bakes()->deleteAllBakes();
    QTRY_VERIFY(!state.bakes()->busy());
}

void McpTest::exportVideoRendersStaleBakesLive()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpTest"));
    // cacheRoot() is fixed once per process: always remove the file.
    const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString bakePath = QDir(drift::cacheRoot()).filePath(QStringLiteral("bakes/%1.driftbake").arg(uuid));
    const auto cleanup = qScopeGuard([&] {
        QFile::remove(bakePath);
        QSettings().remove(QStringLiteral("export-agent"));
        QSettings().remove(QStringLiteral("export"));
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    QSettings().remove(QStringLiteral("export-agent"));
    QSettings().remove(QStringLiteral("export"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *tool, const QJsonObject &args = {}) {
        return dispatcher.applyOne(QLatin1String(tool), args);
    };
    const auto okOf = [](const QJsonObject &r) { return r.value(QStringLiteral("ok")).toBool(); };
    const auto codeOf = [](const QJsonObject &r) { return r.value(QStringLiteral("error")).toString(); };

    QVERIFY(okOf(call("set_project_setup", {{QStringLiteral("width"), 320}, {QStringLiteral("height"), 180},
                                            {QStringLiteral("fps"), 30}})));
    const QJsonObject added = call("add_text", {{QStringLiteral("text"), QStringLiteral("Hello")}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(okOf(added), qPrintable(dump(added)));
    QString clip = added.value(QStringLiteral("clip")).toString();
    if (clip.isEmpty())
        clip = added.value(QStringLiteral("id")).toString();
    QVERIFY(!clip.isEmpty());

    state.project()->setId(uuid);
    const int fps = state.project()->fps();
    QVERIFY(QDir().mkpath(QFileInfo(bakePath).absolutePath()));
    {
        auto file = drift::BakeFile::open(bakePath);
        QVERIFY(file);
        const QString id = file->beginBake(0, fps, state.project()->width(), state.project()->height(), 1, QByteArrayLiteral("x"),
                                           bakeFingerprint(*state.project(), 0, fps));
        QVERIFY(!id.isEmpty());
        QVERIFY(file->appendGop(id, 0, QByteArray(fps, 'x'), QVector<quint32>(fps, 1)));
        QVERIFY(file->commit());
    }

    QJsonObject r = call("list_bakes");
    QVERIFY2(okOf(r), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("n")).toInt(), 1);
    QCOMPARE(r.value(QStringLiteral("stale")).toInt(), 0);

    // Counts for a fresh bake, and for a range that misses it.
    state.bakes()->refreshStale();
    auto use = state.bakes()->exportBakeUse(false, {}, 0, 0);
    QCOMPARE(use.reused, 1);
    QCOMPARE(use.stale, 0);
    QCOMPARE(use.staleSkipped, 0);
    QCOMPARE(state.bakes()->exportBakeUse(true, {}, drift::secondsToUs(2.0), 0).reused, 0);

    // An edit under it makes it stale.
    QVERIFY(okOf(call("set_text", {{QStringLiteral("clip"), clip}, {QStringLiteral("text"), QStringLiteral("Bye")}})));
    r = call("list_bakes");
    QCOMPARE(r.value(QStringLiteral("stale")).toInt(), 1);

    // The default skips it and encodes live (the junk GOP is never decoded). Exported at the
    // project's own height: above it no bake is read in any mode.
    const QJsonObject exported = call("export_video", {{QStringLiteral("path"), dir.filePath(QStringLiteral("a.mp4"))},
                                                       {QStringLiteral("video"), QStringLiteral("h264")},
                                                       {QStringLiteral("crf"), 35},
                                                       {QStringLiteral("height"), 180}});
    QVERIFY2(okOf(exported), qPrintable(dump(exported)));
    QCOMPARE(exported.value(QStringLiteral("bakes")).toString(), QStringLiteral("fresh"));
    const QJsonObject reused = exported.value(QStringLiteral("bakes_reused")).toObject();
    QCOMPARE(reused.value(QStringLiteral("n")).toInt(), 0);
    QCOMPARE(reused.value(QStringLiteral("stale_skipped")).toInt(), 1);
    QCOMPARE(reused.value(QStringLiteral("stale")).toInt(), 0);
    QTRY_VERIFY_WITH_TIMEOUT(!state.exportInProgress(), 180000);
    // The mode reached the exporter: its pool had no stale bake (it would hold the one bake if
    // the dispatcher had left the mode out and exportWithSettings had defaulted to "all").
    QCOMPARE(state.bakes()->lastExportPoolBakes(), 0);
    QVERIFY2(QFileInfo::exists(exported.value(QStringLiteral("path")).toString()), qPrintable(state.lastMessage()));

    // The mode isn't remembered.
    const drift::ExportOptions last = state.mcp()->lastExportSettings();
    QCOMPARE(last.bakes, QStringLiteral("all"));
    QVERIFY(last.useBakes);

    // The other modes, counted without encoding.
    use = state.bakes()->exportBakeUse(true, {}, 0, 0);
    QCOMPARE(use.reused, 1);
    QCOMPARE(use.stale, 1);
    QCOMPARE(use.staleSkipped, 0);
    QCOMPARE(state.bakes()->exportBakeUse(true, {{0, drift::secondsToUs(1.0)}}, 0, 0).reused, 0);
    // Not read at all: an upscale (only where the GPU can render at the larger size).
    QCOMPARE(state.bakes()->exportBakeUse(true, {}, 0, 0, 180).reused, 1);
    if (GpuCompositor::isAvailable() && GpuCompositor::maxCanvasDimension() >= 640) {
        QCOMPARE(state.bakes()->exportBakeUse(true, {}, 0, 0, 360).reused, 0);
        r = call("export_video", {{QStringLiteral("path"), dir.filePath(QStringLiteral("up.mp4"))},
                                  {QStringLiteral("bakes"), QStringLiteral("all")},
                                  {QStringLiteral("height"), 360}});
        QVERIFY2(okOf(r), qPrintable(dump(r)));
        QCOMPARE(r.value(QStringLiteral("bakes_reused")).toObject().value(QStringLiteral("n")).toInt(), 0);
        state.cancelExport();
        QTRY_VERIFY_WITH_TIMEOUT(!state.exportInProgress(), 180000);
    }

    // Bad values.
    const QString out = dir.filePath(QStringLiteral("bad.mp4"));
    r = call("export_video", {{QStringLiteral("path"), out}, {QStringLiteral("bakes"), QStringLiteral("stale")}});
    QVERIFY2(!okOf(r) && codeOf(r) == QLatin1String("bad_args"), qPrintable(dump(r)));

    r = call("list_export_presets");
    QVERIFY2(okOf(r), qPrintable(dump(r)));
    const QString preset = r.value(QStringLiteral("presets")).toArray().at(0).toObject().value(QStringLiteral("id")).toString();
    QVERIFY(!preset.isEmpty());
    r = call("export_with_preset", {{QStringLiteral("path"), out}, {QStringLiteral("preset"), preset},
                                    {QStringLiteral("bakes"), 1}});
    // The schema refuses a non-string before the handler sees it.
    QVERIFY2(!okOf(r) && codeOf(r) == QLatin1String("bad_args"), qPrintable(dump(r)));

    // export_with_preset defaults to fresh too.
    r = call("export_with_preset", {{QStringLiteral("path"), dir.filePath(QStringLiteral("b.mp4"))},
                                    {QStringLiteral("preset"), preset}});
    QVERIFY2(okOf(r), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("bakes")).toString(), QStringLiteral("fresh"));
    // The preset is a different size from the project, so the reply only has the mode's shape.
    QVERIFY(r.value(QStringLiteral("bakes_reused")).isObject());
    state.cancelExport();
    QTRY_VERIFY_WITH_TIMEOUT(!state.exportInProgress(), 180000);

    // Audio-only reads no bakes.
    r = call("export_video", {{QStringLiteral("path"), dir.filePath(QStringLiteral("c.m4a"))},
                              {QStringLiteral("audio_only"), true}});
    QVERIFY2(okOf(r), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("bakes")).toString(), QStringLiteral("fresh"));
    QVERIFY(!r.contains(QStringLiteral("bakes_reused")));
    state.cancelExport();
    QTRY_VERIFY_WITH_TIMEOUT(!state.exportInProgress(), 180000);
}

void McpTest::performanceSettingsRoundTrip()
{
    // Global settings: a throwaway profile, and the process-wide values put back after.
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpPerfTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpPerfTest"));
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject original = dispatcher.applyOne(QStringLiteral("get_performance"), {});
    const auto restore = qScopeGuard([&] {
        QJsonObject back = original.value(QStringLiteral("settings")).toObject();
        dispatcher.applyOne(QStringLiteral("set_performance"), back);
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });

    QVERIFY2(original.value(QStringLiteral("ok")).toBool(), qPrintable(dump(original)));
    const QJsonObject settings = original.value(QStringLiteral("settings")).toObject();
    for (const char *key : {"frame_cache_mib", "preview_quality", "decode_mode", "read_ahead_ms",
                            "continuous_read_ahead", "reader_history_mib", "prefer_hardware_export"})
        QVERIFY2(settings.contains(QLatin1String(key)), key);
    QVERIFY(original.value(QStringLiteral("frame_cache_budget_mib")).toDouble() >= 128);
    QVERIFY(original.value(QStringLiteral("decode_modes")).toArray().contains(QStringLiteral("software")));

    // Bad values change nothing, even the good keys sent with them.
    const int readAhead = settings.value(QStringLiteral("read_ahead_ms")).toInt();
    for (const QJsonObject &bad : {QJsonObject{{QStringLiteral("frame_cache_mib"), 64}, {QStringLiteral("read_ahead_ms"), readAhead == 500 ? 600 : 500}},
                                   QJsonObject{{QStringLiteral("read_ahead_ms"), 9000}},
                                   QJsonObject{{QStringLiteral("preview_quality"), QStringLiteral("tiny")}},
                                   QJsonObject{{QStringLiteral("decode_mode"), QStringLiteral("hw:nope")}},
                                   QJsonObject{{QStringLiteral("read_ahead_ms"), 1e20}},
                                   QJsonObject{{QStringLiteral("continuous_read_ahead"), QStringLiteral("maybe")}}}) {
        const QJsonObject r = dispatcher.applyOne(QStringLiteral("set_performance"), bad);
        QVERIFY2(!r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(bad)));
    }
    QCOMPARE(state.preferences()->readAheadMs(), readAhead);

    // A capped round: the cache budget follows, and previous holds what to put back.
    const QString otherQuality = settings.value(QStringLiteral("preview_quality")).toString() == QLatin1String("quarter")
        ? QStringLiteral("eighth") : QStringLiteral("quarter");
    QJsonObject r = dispatcher.applyOne(QStringLiteral("set_performance"),
                                        {{QStringLiteral("frame_cache_mib"), 256},
                                         {QStringLiteral("preview_quality"), otherQuality},
                                         {QStringLiteral("read_ahead_ms"), 500},
                                         {QStringLiteral("continuous_read_ahead"), false},
                                         {QStringLiteral("decode_mode"), QStringLiteral("software")},
                                         {QStringLiteral("target_pool_max"), QJsonValue()}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("settings")).toObject().value(QStringLiteral("frame_cache_mib")).toInt(), 256);
    QCOMPARE(r.value(QStringLiteral("frame_cache_budget_mib")).toInt(), 256);
    QCOMPARE(state.playback()->previewQuality(), otherQuality);
    QCOMPARE(drift::tuning::readAheadMs.load(), 500);
    QVERIFY(!state.preferences()->continuousReadAhead());
    const QJsonObject previous = r.value(QStringLiteral("previous")).toObject();
    QCOMPARE(previous.value(QStringLiteral("preview_quality")), settings.value(QStringLiteral("preview_quality")));
    QVERIFY(previous.contains(QStringLiteral("frame_cache_mib")) || settings.value(QStringLiteral("frame_cache_mib")).toInt() == 256);
    QCOMPARE(state.playback()->decodeMode(), QStringLiteral("software"));
    QCOMPARE(previous.contains(QStringLiteral("decode_mode")), settings.value(QStringLiteral("decode_mode")).toString() != QLatin1String("software"));
    QVERIFY(!previous.contains(QStringLiteral("target_pool_max")));

    // Passing previous back restores the round's changes.
    r = dispatcher.applyOne(QStringLiteral("set_performance"), previous);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("settings")).toObject(), settings);
    QCOMPARE(r.value(QStringLiteral("frame_cache_budget_mib")), original.value(QStringLiteral("frame_cache_budget_mib")));

    // reset puts the Performance page back; keys sent with it apply on top.
    r = dispatcher.applyOne(QStringLiteral("set_performance"), {{QStringLiteral("reset"), true}, {QStringLiteral("reader_history_mib"), 64}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    QCOMPARE(r.value(QStringLiteral("settings")).toObject().value(QStringLiteral("frame_cache_mib")).toInt(), 0);
    QCOMPARE(r.value(QStringLiteral("settings")).toObject().value(QStringLiteral("read_ahead_ms")).toInt(), drift::tuning::Defaults::readAheadMs);
    QCOMPARE(r.value(QStringLiteral("settings")).toObject().value(QStringLiteral("reader_history_mib")).toInt(), 64);
    QVERIFY(drift::mcp::undoExemptOps().contains(QStringLiteral("set_performance")));
}

// get_performance's top level is read by agents as-is: the key set, the value types and the
// decode_modes ids (auto, software, then one hw:<backend> per backend that opens here).
void McpTest::getPerformanceReplyShape()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QJsonObject r = dispatcher.applyOne(QStringLiteral("get_performance"), {});

    QStringList keys = r.keys();
    keys.sort();
    QCOMPARE(keys, (QStringList{QStringLiteral("decode_modes"), QStringLiteral("frame_cache_budget_mib"),
                                QStringLiteral("ok"), QStringLiteral("settings")}));
    QVERIFY(r.value(QStringLiteral("ok")).isBool());
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QVERIFY(r.value(QStringLiteral("settings")).isObject());

    const QJsonValue budget = r.value(QStringLiteral("frame_cache_budget_mib"));
    QVERIFY(budget.isDouble());
    QCOMPARE(budget.toDouble(),
             double(ClipReader::cacheStats().budgetBytes / qsizetype(drift::tuning::kMiB)));

    QVERIFY(r.value(QStringLiteral("decode_modes")).isArray());
    const QJsonArray modes = r.value(QStringLiteral("decode_modes")).toArray();
    QJsonArray expected{QStringLiteral("auto"), QStringLiteral("software")};
    for (const drift::hwaccel::Backend backend : drift::hwaccel::availableDecodeBackends())
        expected.append(QStringLiteral("hw:") + drift::hwaccel::id(backend));
    for (const QJsonValue &mode : modes)
        QVERIFY(mode.isString());
    QCOMPARE(modes, expected);
}

// #54: validate_project names what is wrong, by kind, without changing anything.
void McpTest::validateProjectListsProblems()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    QJsonObject reply = dispatcher.applyOne(QStringLiteral("validate_project"), {});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    QCOMPARE(reply.value(QStringLiteral("n")).toInt(), 0);

    drift::Project &project = *state.project();
    drift::MediaAsset media;
    media.id = QStringLiteral("asset-a");
    media.name = QStringLiteral("a.mp4");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/a.mp4");
    media.durationUs = drift::secondsToUs(4.0);
    project.assets().insert(media.id, media);
    project.assetOrder().append(media.id);

    const auto clip = [&](const QString &id, double start, double dur) {
        drift::Clip c;
        c.id = id;
        c.type = drift::ClipType::Video;
        c.assetId = media.id;
        c.path = media.path;
        c.timelineStart = drift::secondsToUs(start);
        c.timelineDuration = drift::secondsToUs(dur);
        c.srcIn = 0;
        c.srcOut = c.timelineDuration;
        return c;
    };
    drift::Track video{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    video.id = QStringLiteral("v");
    drift::Clip past = clip(QStringLiteral("past"), 0, 6);   // 6 s of a 4 s file
    drift::Clip other = clip(QStringLiteral("other"), 5, 2); // overlaps "past", plays another file
    other.path = QStringLiteral("/nonexistent/b.mp4");
    drift::Clip lonely = clip(QStringLiteral("lonely"), 10, 1);
    lonely.linkId = QStringLiteral("link-x");
    drift::Clip noAsset = clip(QStringLiteral("no-asset"), 12, 1);
    noAsset.assetId = QStringLiteral("gone-asset");
    drift::Clip faded = clip(QStringLiteral("faded"), 14, 2); // a crossfade into "fadedB": fine
    drift::Clip fadedB = clip(QStringLiteral("fadedB"), 15, 2);
    // Another piece of "other" (a split): its gone file is still one row, counting both clips.
    drift::Clip otherTail = other;
    otherTail.id = QStringLiteral("other-tail");
    otherTail.timelineStart = drift::secondsToUs(20.0);
    video.clips = {past, other, lonely, noAsset, faded, fadedB, otherTail};
    video.transitions.append(drift::Transition{});
    video.transitions.last().fromClipId = faded.id;
    video.transitions.last().toClipId = fadedB.id;
    video.transitions.append(drift::Transition{});
    video.transitions.last().fromClipId = past.id;
    video.transitions.last().toClipId = QStringLiteral("gone-clip");
    drift::Track lane{.id = {}, .type = drift::TrackType::Adjustment, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    lane.id = QStringLiteral("lane");
    lane.adjustmentScope = drift::AdjustmentScope::ParentTrack;
    lane.parentTrackId = video.id;
    drift::Clip effect;
    effect.id = QStringLiteral("effect");
    effect.type = drift::ClipType::Adjustment;
    effect.linkedClipId = QStringLiteral("gone-clip");
    effect.timelineDuration = drift::secondsToUs(1.0);
    lane.clips = {effect};
    drift::Track emptyLane = lane;
    emptyLane.id = QStringLiteral("empty-lane");
    emptyLane.clips.clear();
    // Two clips inside a long one: both overlap it.
    drift::Track titles{.id = {}, .type = drift::TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    titles.id = QStringLiteral("titles");
    for (const auto &[id, start, dur] : {std::tuple{QStringLiteral("long"), 0.0, 10.0}, std::tuple{QStringLiteral("in1"), 2.0, 1.0},
                                         std::tuple{QStringLiteral("in2"), 5.0, 1.0}}) {
        drift::Clip text;
        text.id = id;
        text.type = drift::ClipType::Text;
        text.timelineStart = drift::secondsToUs(start);
        text.timelineDuration = drift::secondsToUs(dur);
        titles.clips.append(text);
    }
    // A recording keeps only its path, and that file is gone.
    drift::Track voice{.id = {}, .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    voice.id = QStringLiteral("voice");
    drift::Clip recording;
    recording.id = QStringLiteral("recording");
    recording.type = drift::ClipType::Audio;
    recording.path = QStringLiteral("/nonexistent/take1.wav");
    recording.timelineDuration = drift::secondsToUs(1.0);
    voice.clips = {recording};
    // A crossfade with one clip doesn't hide an overlap with another still running: A [0,10),
    // B [2,8), C [5,12) with A→C faded; B overlaps A, and C overlaps B.
    drift::Track shapes{.id = {}, .type = drift::TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    shapes.id = QStringLiteral("shapes");
    for (const auto &[id, start, dur] : {std::tuple{QStringLiteral("A"), 0.0, 10.0}, std::tuple{QStringLiteral("B"), 2.0, 6.0},
                                         std::tuple{QStringLiteral("C"), 5.0, 7.0}}) {
        drift::Clip shape;
        shape.id = id;
        shape.type = drift::ClipType::Shape;
        shape.timelineStart = drift::secondsToUs(start);
        shape.timelineDuration = drift::secondsToUs(dur);
        shapes.clips.append(shape);
    }
    shapes.transitions.append(drift::Transition{});
    shapes.transitions.last().fromClipId = QStringLiteral("A");
    shapes.transitions.last().toClipId = QStringLiteral("C");
    project.tracks() = {video, lane, emptyLane, titles, voice, shapes};
    // An image sequence is missing when its first frame is; one whose frames are there isn't.
    QTemporaryDir renders;
    QVERIFY(renders.isValid());
    {
        QImage frame(8, 8, QImage::Format_RGB32);
        frame.fill(Qt::black);
        QVERIFY(frame.save(renders.filePath(QStringLiteral("r_0001.png"))));
    }
    for (const auto &[id, path] : {std::pair{QStringLiteral("frames"), renders.filePath(QStringLiteral("r_%04d.png")) + QStringLiteral("#start=1&fps=24:1")},
                                   std::pair{QStringLiteral("frames-gone"), QStringLiteral("/nonexistent/g_%04d.png#start=1&fps=24:1")}}) {
        drift::MediaAsset sequence;
        sequence.id = id;
        sequence.name = id;
        sequence.kind = drift::MediaKind::Image;
        sequence.path = path;
        project.assets().insert(sequence.id, sequence);
        project.assetOrder().append(sequence.id);
    }

    reply = dispatcher.applyOne(QStringLiteral("validate_project"), {});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    const QJsonObject counts = reply.value(QStringLiteral("counts")).toObject();
    // a.mp4, the recording, the file "other" plays itself, and the sequence whose frames are gone.
    QCOMPARE(counts.value(QStringLiteral("missing_media")).toInt(), 4);
    QCOMPARE(counts.value(QStringLiteral("range_past_media")).toInt(), 1);
    QCOMPARE(counts.value(QStringLiteral("asset_mismatch")).toInt(), 2);
    QCOMPARE(counts.value(QStringLiteral("overlap")).toInt(), 5);
    QCOMPARE(counts.value(QStringLiteral("broken_link")).toInt(), 1);
    QCOMPARE(counts.value(QStringLiteral("missing_asset")).toInt(), 1);
    QCOMPARE(counts.value(QStringLiteral("dangling_transition")).toInt(), 1);
    QCOMPARE(counts.value(QStringLiteral("orphaned_effect")).toInt(), 1);
    QCOMPARE(counts.value(QStringLiteral("empty_lane")).toInt(), 1);
    QCOMPARE(reply.value(QStringLiteral("n")).toInt(), 17);
    QStringList overlapping;
    QStringList missingAssets;
    for (const QJsonValue &row : reply.value(QStringLiteral("problems")).toArray()) {
        const QJsonObject p = row.toObject();
        if (p.value(QStringLiteral("kind")).toString() == QLatin1String("overlap"))
            overlapping.append(p.value(QStringLiteral("clip")).toString());
        if (p.value(QStringLiteral("kind")).toString() == QLatin1String("missing_media") && p.contains(QStringLiteral("asset"))) {
            missingAssets.append(p.value(QStringLiteral("asset")).toString());
            if (!p.contains(QStringLiteral("clip")) && p.value(QStringLiteral("asset")).toString() == media.id)
                QCOMPARE(p.value(QStringLiteral("clips")).toInt(), 6);
            if (p.value(QStringLiteral("clip")).toString() == QLatin1String("other"))
                QCOMPARE(p.value(QStringLiteral("clips")).toInt(), 2);
        }
        if (p.value(QStringLiteral("kind")).toString() == QLatin1String("range_past_media"))
            QCOMPARE(p.value(QStringLiteral("clip")).toString(), QStringLiteral("past"));
    }
    overlapping.sort();
    QCOMPARE(overlapping, (QStringList{QStringLiteral("B"), QStringLiteral("C"), QStringLiteral("in1"), QStringLiteral("in2"),
                                       QStringLiteral("other")}));
    QVERIFY(missingAssets.contains(QStringLiteral("frames-gone")));
    QVERIFY(!missingAssets.contains(QStringLiteral("frames")));

    // A limit cuts the rows, not the count; one exactly at the count cuts nothing.
    reply = dispatcher.applyOne(QStringLiteral("validate_project"), {{QStringLiteral("limit"), 2}});
    QCOMPARE(reply.value(QStringLiteral("problems")).toArray().size(), 2);
    QCOMPARE(reply.value(QStringLiteral("n")).toInt(), 17);
    QCOMPARE(reply.value(QStringLiteral("counts")).toObject(), counts);
    QCOMPARE(reply.value(QStringLiteral("truncated")).toBool(), true);
    reply = dispatcher.applyOne(QStringLiteral("validate_project"), {{QStringLiteral("limit"), 17}});
    QCOMPARE(reply.value(QStringLiteral("problems")).toArray().size(), 17);
    QVERIFY(!reply.contains(QStringLiteral("truncated")));

    // A composite's own timeline is checked too, named by its sequence, open or not.
    drift::Clip inner1;
    inner1.id = QStringLiteral("inner1");
    inner1.type = drift::ClipType::Shape;
    inner1.timelineDuration = drift::secondsToUs(3.0);
    drift::Clip inner2 = inner1;
    inner2.id = QStringLiteral("inner2");
    inner2.timelineStart = drift::secondsToUs(1.0);
    const QString sequenceId = project.addSequence({drift::Track{.id = QStringLiteral("inner"), .type = drift::TrackType::Shape,
                                                                 .clips = {inner1, inner2}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}}});
    const auto innerOverlap = [&](const QJsonObject &r) {
        for (const QJsonValue &row : r.value(QStringLiteral("problems")).toArray()) {
            const QJsonObject p = row.toObject();
            if (p.value(QStringLiteral("clip")).toString() == QLatin1String("inner2"))
                return p;
        }
        return QJsonObject{};
    };
    reply = dispatcher.applyOne(QStringLiteral("validate_project"), {{QStringLiteral("limit"), 1000}});
    QCOMPARE(reply.value(QStringLiteral("n")).toInt(), 18);
    QCOMPARE(innerOverlap(reply).value(QStringLiteral("sequence")).toString(), sequenceId);
    QVERIFY(!reply.contains(QStringLiteral("open_sequence")));
    QVERIFY(project.activateSequence(sequenceId));
    reply = dispatcher.applyOne(QStringLiteral("validate_project"), {{QStringLiteral("limit"), 1000}});
    QCOMPARE(reply.value(QStringLiteral("n")).toInt(), 18);
    QCOMPARE(reply.value(QStringLiteral("open_sequence")).toString(), sequenceId);
    QCOMPARE(innerOverlap(reply).value(QStringLiteral("sequence")).toString(), sequenceId);
    // Main-timeline rows still carry no sequence, and their usage counts aren't doubled.
    for (const QJsonValue &row : reply.value(QStringLiteral("problems")).toArray()) {
        const QJsonObject p = row.toObject();
        if (p.value(QStringLiteral("clip")).toString() == QLatin1String("past"))
            QVERIFY(!p.contains(QStringLiteral("sequence")));
        if (p.value(QStringLiteral("kind")).toString() == QLatin1String("missing_media") && !p.contains(QStringLiteral("clip"))
            && p.value(QStringLiteral("asset")).toString() == media.id)
            QCOMPARE(p.value(QStringLiteral("clips")).toInt(), 6);
    }
    QVERIFY(project.activateSequence({}));
}

// A review lane (the VO script to read along) stays on screen while editing and never reaches
// the export, including the time it covers past the real content.
void McpTest::reviewTrackIsLeftOutOfExport()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("DriftMcpReviewTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftMcpReviewTest"));
    const auto restore = qScopeGuard([&] {
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QStandardPaths::setTestModeEnabled(false);
    });
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    QJsonObject r = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("Kept")}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    const QString kept = r.value(QStringLiteral("id")).toString();
    const QJsonObject keptRow = inspectRow(dispatcher, kept);
    const double keptEnd = keptRow.value(QStringLiteral("start")).toDouble() + keptRow.value(QStringLiteral("duration")).toDouble();
    QVERIFY2(keptEnd > 0 && keptEnd < 6.0, qPrintable(dump(keptRow)));
    r = dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("Script")}, {QStringLiteral("at"), 6.0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    const QString script = r.value(QStringLiteral("id")).toString();
    // Its own lane: a new text track on top.
    QVERIFY(dispatcher.applyOne(QStringLiteral("add_track"), {{QStringLiteral("type"), QStringLiteral("text")}}).value(QStringLiteral("ok")).toBool());
    r = dispatcher.applyOne(QStringLiteral("move_to_track"), {{QStringLiteral("clip"), script}, {QStringLiteral("to_track"), 0}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    const auto trackOf = [&](const QString &clip) {
        return dispatcher.inspect({{QStringLiteral("clip"), clip}}).value(QStringLiteral("tracks")).toArray()
            .at(0).toObject().value(QStringLiteral("i")).toInt(-1);
    };
    const int reviewTrack = trackOf(script);
    QCOMPARE(reviewTrack, 0);
    QVERIFY(trackOf(kept) != reviewTrack);
    QVERIFY(reviewTrack >= 0);

    const int undoBefore = state.undoIndex();
    r = dispatcher.applyOne(QStringLiteral("set_track"), {{QStringLiteral("track"), reviewTrack}, {QStringLiteral("exclude_from_export"), true}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    QVERIFY(r.value(QStringLiteral("exclude_from_export")).toBool());
    QCOMPARE(state.undoIndex(), undoBefore + 1);
    // Still shown while editing; inspect names it.
    QVERIFY(!state.trackHidden(reviewTrack));
    bool listed = false;
    for (const QJsonValue &v : dispatcher.inspect({}).value(QStringLiteral("tracks")).toArray()) {
        const QJsonObject row = v.toObject();
        if (row.value(QStringLiteral("i")).toInt() == reviewTrack)
            listed = row.value(QStringLiteral("exclude_from_export")).toBool();
        else
            QVERIFY(!row.contains(QStringLiteral("exclude_from_export")));
    }
    QVERIFY(listed);

    const QString out = dir.filePath(QStringLiteral("review.mp4"));
    r = dispatcher.applyOne(QStringLiteral("export_video"),
                            {{QStringLiteral("path"), out}, {QStringLiteral("video"), QStringLiteral("h264")},
                             {QStringLiteral("crf"), 35}, {QStringLiteral("scale"), QStringLiteral("480p")}});
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(), qPrintable(dump(r)));
    const QString written = r.value(QStringLiteral("path")).toString();
    QTRY_VERIFY_WITH_TIMEOUT(!state.exportInProgress(), 180000);
    QVERIFY2(QFileInfo::exists(written), qPrintable(state.lastMessage()));
    const QString ffprobe = QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
    if (ffprobe.isEmpty())
        QSKIP("ffprobe not available to inspect the export");
    QProcess probe;
    probe.start(ffprobe, {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-show_entries"),
                          QStringLiteral("format=duration"), QStringLiteral("-of"), QStringLiteral("csv=p=0"), written});
    QVERIFY(probe.waitForFinished(60000));
    const double duration = QString::fromUtf8(probe.readAllStandardOutput()).trimmed().toDouble();
    // Only the kept clip's length: the review clip, from 6 s on, isn't in it.
    QVERIFY2(duration > 0 && duration < 6.0, qPrintable(QString::number(duration)));
    QVERIFY2(qAbs(duration - keptEnd) < 0.5, qPrintable(QString::number(duration)));

    // A bake is the picture as the preview shows it, review track included: an export must not
    // reuse one that overlaps the review track.
    QVERIFY(dispatcher.applyOne(QStringLiteral("set_work_area"), {{QStringLiteral("in"), 0.0}, {QStringLiteral("out"), 2.0}})
                .value(QStringLiteral("ok")).toBool());
    state.bakes()->bakeWorkArea();
    QTRY_VERIFY_WITH_TIMEOUT(!state.bakes()->busy() && !state.bakes()->bakes().isEmpty(), 120000);
    QVERIFY(state.bakes()->exportPool(true) != nullptr);
    const drift::TimeUs s1 = drift::secondsToUs(1.0);
    QVERIFY(state.bakes()->exportPool(true, {{s1, 2 * s1}}) == nullptr);
    QVERIFY(state.bakes()->exportPool(false, {{s1, 2 * s1}}) == nullptr);
    QVERIFY(state.bakes()->exportPool(true, {{3 * s1, 4 * s1}}) != nullptr);
    state.bakes()->deleteAllBakes();
}


namespace {
QJsonArray compositeRows(drift::mcp::McpDispatcher &dispatcher)
{
    return dispatcher.applyOne(QStringLiteral("list_composites"), {}).value(QStringLiteral("composites")).toArray();
}

QJsonObject compositeRow(drift::mcp::McpDispatcher &dispatcher, const QString &sequence)
{
    for (const QJsonValue &row : compositeRows(dispatcher))
        if (row.toObject().value(QStringLiteral("sequence")).toString() == sequence)
            return row.toObject();
    return {};
}

QJsonObject newTimelineCall(drift::mcp::McpDispatcher &dispatcher, const QJsonObject &args = {})
{
    return dispatcher.applyOne(QStringLiteral("new_timeline"), args);
}

bool addTextTo(drift::mcp::McpDispatcher &dispatcher, const QString &text, double at = 0.0)
{
    return dispatcher.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), text}, {QStringLiteral("at"), at}})
        .value(QStringLiteral("ok")).toBool();
}
} // namespace

// #75: new_timeline makes an empty composite timeline and opens it; every op follows.
void McpTest::newTimelineOpensAndInspectFollows()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject made = newTimelineCall(dispatcher);
    QVERIFY2(made.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(made).toJson()));
    const QString sequence = made.value(QStringLiteral("sequence")).toString();
    const QString assetId = made.value(QStringLiteral("asset")).toString();
    QVERIFY(!sequence.isEmpty());
    QCOMPARE(made.value(QStringLiteral("name")).toString(), QStringLiteral("Timeline 1"));
    QCOMPARE(made.value(QStringLiteral("activeSequence")).toString(), sequence);
    const drift::MediaAsset *asset = state.project()->asset(assetId);
    QVERIFY(asset);
    QCOMPARE(asset->kind, drift::MediaKind::Composite);
    QCOMPARE(asset->sequenceId, sequence);
    QCOMPARE(asset->width, state.project()->width());
    QCOMPARE(asset->height, state.project()->height());
    QCOMPARE(asset->fps, state.project()->fps());
    QCOMPARE(state.activeSequenceId(), sequence);
    QCOMPARE(state.sequenceTabs().size(), 1);

    const QJsonObject row = compositeRow(dispatcher, sequence);
    QCOMPARE(row.value(QStringLiteral("duration")).toDouble(), 0.0);
    QVERIFY(row.value(QStringLiteral("open")).toBool());
    QVERIFY(row.value(QStringLiteral("active")).toBool());

    QVERIFY(addTextTo(dispatcher, QStringLiteral("Inside")));
    QJsonObject inspected = dispatcher.inspect({});
    QCOMPARE(inspected.value(QStringLiteral("clips")).toInt(), 1);
    QCOMPARE(inspected.value(QStringLiteral("open_sequence")).toString(), sequence);

    QVERIFY(dispatcher.applyOne(QStringLiteral("open_composite"), {{QStringLiteral("main"), true}})
                .value(QStringLiteral("ok")).toBool());
    inspected = dispatcher.inspect({});
    QCOMPARE(inspected.value(QStringLiteral("clips")).toInt(), 0);
    QVERIFY(!inspected.contains(QStringLiteral("open_sequence")));
    QVERIFY(compositeRow(dispatcher, sequence).value(QStringLiteral("duration")).toDouble() > 0.0);
}

void McpTest::newTimelineOpenFalseLeavesEditedTimeline()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    QVERIFY(addTextTo(dispatcher, QStringLiteral("Main")));

    const QJsonObject made = newTimelineCall(dispatcher, {{QStringLiteral("name"), QStringLiteral("Short")},
                                                          {QStringLiteral("open"), false}});
    QVERIFY2(made.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(made).toJson()));
    const QString sequence = made.value(QStringLiteral("sequence")).toString();
    QCOMPARE(made.value(QStringLiteral("name")).toString(), QStringLiteral("Short"));
    QCOMPARE(made.value(QStringLiteral("activeSequence")).toString(), QString());
    QVERIFY(state.activeSequenceId().isEmpty());
    QCOMPARE(dispatcher.inspect({}).value(QStringLiteral("clips")).toInt(), 1);
    QVERIFY(state.sequenceTabs().isEmpty());
    const QJsonObject row = compositeRow(dispatcher, sequence);
    QCOMPARE(row.value(QStringLiteral("open")).toBool(), false);
    QCOMPARE(row.value(QStringLiteral("active")).toBool(), false);

    QVERIFY(dispatcher.applyOne(QStringLiteral("open_composite"), {{QStringLiteral("sequence"), sequence}})
                .value(QStringLiteral("ok")).toBool());
    const QJsonObject other = newTimelineCall(dispatcher, {{QStringLiteral("open"), false}});
    QVERIFY(other.value(QStringLiteral("ok")).toBool());
    QCOMPARE(other.value(QStringLiteral("activeSequence")).toString(), sequence);
    QCOMPARE(state.activeSequenceId(), sequence);
}

void McpTest::newTimelineNamesAndUndo()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject first = newTimelineCall(dispatcher);
    QCOMPARE(first.value(QStringLiteral("name")).toString(), QStringLiteral("Timeline 1"));
    QCOMPARE(newTimelineCall(dispatcher).value(QStringLiteral("name")).toString(), QStringLiteral("Timeline 2"));
    // The first free number, not the highest plus one.
    QVERIFY(dispatcher.applyOne(QStringLiteral("rename_asset"), {{QStringLiteral("asset"), first.value(QStringLiteral("asset")).toString()},
                                                                 {QStringLiteral("name"), QStringLiteral("Clip")}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(newTimelineCall(dispatcher).value(QStringLiteral("name")).toString(), QStringLiteral("Timeline 1"));
    // A name held by any asset, not only a timeline, is skipped.
    drift::MediaAsset media;
    media.name = QStringLiteral("Timeline 3");
    media.kind = drift::MediaKind::Video;
    media.path = QStringLiteral("/nonexistent/shot.mp4");
    media.durationUs = drift::secondsToUs(1.0);
    state.project()->addAsset(media);
    QCOMPARE(newTimelineCall(dispatcher).value(QStringLiteral("name")).toString(), QStringLiteral("Timeline 4"));

    // A duplicate name is accepted as given.
    const QJsonObject dup = newTimelineCall(dispatcher, {{QStringLiteral("name"), QStringLiteral("Timeline 1")}});
    QVERIFY(dup.value(QStringLiteral("ok")).toBool());
    QCOMPARE(dup.value(QStringLiteral("name")).toString(), QStringLiteral("Timeline 1"));

    const int assets = state.project()->assets().size();
    const int sequences = int(state.project()->sequenceIds().size());
    const QJsonObject blank = newTimelineCall(dispatcher, {{QStringLiteral("name"), QStringLiteral("  ")}});
    QCOMPARE(blank.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(state.project()->assets().size(), assets);
    QCOMPARE(int(state.project()->sequenceIds().size()), sequences);

    const int steps = int(state.undoHistory().size());
    const QJsonObject made = newTimelineCall(dispatcher, {{QStringLiteral("name"), QStringLiteral("Cut")}});
    const QString assetId = made.value(QStringLiteral("asset")).toString();
    const QString sequence = made.value(QStringLiteral("sequence")).toString();
    QCOMPARE(int(state.undoHistory().size()), steps + 1);
    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());
    QVERIFY(!state.project()->asset(assetId));
    QVERIFY(!state.project()->hasSequence(sequence));
    QVERIFY(state.activeSequenceId() != sequence);
    QVERIFY(dispatcher.applyOne(QStringLiteral("redo"), {}).value(QStringLiteral("ok")).toBool());
    QVERIFY(state.project()->asset(assetId));
    QCOMPARE(state.project()->asset(assetId)->name, QStringLiteral("Cut"));
    // Redo recreates it without reopening it.
    QVERIFY(state.activeSequenceId() != sequence);
    QVERIFY(!state.project()->openSequenceTabs().contains(sequence));
    QVERIFY(dispatcher.applyOne(QStringLiteral("open_composite"), {{QStringLiteral("sequence"), sequence}})
                .value(QStringLiteral("ok")).toBool());
    QCOMPARE(state.activeSequenceId(), sequence);
}

void McpTest::newTimelineInApplyAtomicAndDryRun()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    const QJsonObject text = {{QStringLiteral("text"), QStringLiteral("In")}, {QStringLiteral("at"), 0.0}};
    int steps = int(state.undoHistory().size());
    QJsonObject reply = dispatcher.apply({{QStringLiteral("ops"), QJsonArray{op(QStringLiteral("new_timeline"), {}),
                                                                         op(QStringLiteral("add_text"), text)}}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    QCOMPARE(int(state.undoHistory().size()), steps + 1);
    QVERIFY(!state.activeSequenceId().isEmpty());
    QCOMPARE(state.project()->tracks().at(0).clips.size(), 1);
    QCOMPARE(compositeRows(dispatcher).size(), 1);
    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());
    QCOMPARE(compositeRows(dispatcher).size(), 0);
    QVERIFY(state.activeSequenceId().isEmpty());
    QCOMPARE(dispatcher.inspect({}).value(QStringLiteral("clips")).toInt(), 0);

    // Atomic: a failing op takes the new timeline with it.
    steps = int(state.undoHistory().size());
    reply = dispatcher.apply({{QStringLiteral("atomic"), true},
                              {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("new_timeline"), {}),
                                                               op(QStringLiteral("move_clip"), {{QStringLiteral("clip"), QStringLiteral("gone")}, {QStringLiteral("at"), 1.0}})}}});
    QCOMPARE(reply.value(QStringLiteral("rolled_back")).toBool(), true);
    QCOMPARE(compositeRows(dispatcher).size(), 0);
    QVERIFY(state.activeSequenceId().isEmpty());
    QVERIFY(state.sequenceTabs().isEmpty());
    QCOMPARE(int(state.undoHistory().size()), steps);

    // close_timeline is undo-exempt, so an atomic batch refuses it.
    reply = dispatcher.apply({{QStringLiteral("atomic"), true},
                              {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("close_timeline"), {{QStringLiteral("sequence"), QStringLiteral("x")}})}}});
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(reply.value(QStringLiteral("detail")).toString().contains(QStringLiteral("close_timeline")));

    // dry_run checks the sequence id.
    reply = dispatcher.apply({{QStringLiteral("dry_run"), true},
                              {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("new_timeline"), {}),
                                                               op(QStringLiteral("close_timeline"), {{QStringLiteral("sequence"), QStringLiteral("nope")}})}}});
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("dry_run_failed"));
    const QJsonArray problems = reply.value(QStringLiteral("problems")).toArray();
    QCOMPARE(problems.size(), 1);
    QCOMPARE(problems.first().toObject().value(QStringLiteral("i")).toInt(), 1);
    QCOMPARE(problems.first().toObject().value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QCOMPARE(compositeRows(dispatcher).size(), 0);

    // The ops' own rules: main:true names no sequence; a composite clip is found by reference;
    // an empty sequence is refused by close_timeline.
    QVERIFY(addTextTo(dispatcher, QStringLiteral("Clip")));
    reply = dispatcher.apply({{QStringLiteral("dry_run"), true},
                              {QStringLiteral("ops"), QJsonArray{
                                  op(QStringLiteral("open_composite"), {{QStringLiteral("main"), true}, {QStringLiteral("sequence"), QStringLiteral("stale")}}),
                                  op(QStringLiteral("open_composite"), {{QStringLiteral("track"), 0}, {QStringLiteral("index"), 0}})}}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    reply = dispatcher.apply({{QStringLiteral("dry_run"), true},
                              {QStringLiteral("ops"), QJsonArray{op(QStringLiteral("close_timeline"), {{QStringLiteral("sequence"), QString()}}),
                                                               op(QStringLiteral("open_composite"), {{QStringLiteral("sequence"), QString()}})}}});
    QCOMPARE(reply.value(QStringLiteral("error")).toString(), QStringLiteral("dry_run_failed"));
    const QJsonArray empties = reply.value(QStringLiteral("problems")).toArray();
    QCOMPARE(empties.size(), 2);
    QCOMPARE(empties.at(0).toObject().value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(empties.at(1).toObject().value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
}

void McpTest::closeTimelineFallsBackToMain()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const QString a = newTimelineCall(dispatcher, {{QStringLiteral("name"), QStringLiteral("A")}}).value(QStringLiteral("sequence")).toString();
    const QString b = newTimelineCall(dispatcher, {{QStringLiteral("name"), QStringLiteral("B")}}).value(QStringLiteral("sequence")).toString();
    QCOMPARE(state.activeSequenceId(), b);
    state.projectFile()->setDirty(false);
    const int steps = int(state.undoHistory().size());

    QJsonObject reply = dispatcher.applyOne(QStringLiteral("close_timeline"), {{QStringLiteral("sequence"), a}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    QCOMPARE(reply.value(QStringLiteral("closed")).toBool(), true);
    QCOMPARE(reply.value(QStringLiteral("activeSequence")).toString(), b);
    QCOMPARE(state.activeSequenceId(), b);

    reply = dispatcher.applyOne(QStringLiteral("close_timeline"), {{QStringLiteral("sequence"), b}});
    QCOMPARE(reply.value(QStringLiteral("closed")).toBool(), true);
    QCOMPARE(reply.value(QStringLiteral("activeSequence")).toString(), QString());
    QVERIFY(state.activeSequenceId().isEmpty());
    QVERIFY(state.project()->hasSequence(b));
    QCOMPARE(compositeRow(dispatcher, b).value(QStringLiteral("open")).toBool(), false);
    QCOMPARE(int(state.undoHistory().size()), steps);
    QVERIFY(!state.projectFile()->hasUnsavedChanges());

    reply = dispatcher.applyOne(QStringLiteral("close_timeline"), {{QStringLiteral("sequence"), b}});
    QVERIFY(reply.value(QStringLiteral("ok")).toBool());
    QCOMPARE(reply.value(QStringLiteral("closed")).toBool(), false);
    QCOMPARE(dispatcher.applyOne(QStringLiteral("close_timeline"), {{QStringLiteral("sequence"), QStringLiteral("nope")}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("close_timeline"), {{QStringLiteral("sequence"), QString()}})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    QCOMPARE(dispatcher.applyOne(QStringLiteral("close_timeline"), {})
                 .value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
}

void McpTest::removeAssetDeletesUnplacedTimeline()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    // An unplaced timeline with content: remove_asset deletes it, undo restores it.
    QJsonObject made = newTimelineCall(dispatcher, {{QStringLiteral("name"), QStringLiteral("Gone")}});
    const QString sequence = made.value(QStringLiteral("sequence")).toString();
    const QString assetId = made.value(QStringLiteral("asset")).toString();
    QVERIFY(addTextTo(dispatcher, QStringLiteral("Inside")));
    QJsonObject reply = dispatcher.applyOne(QStringLiteral("remove_asset"), {{QStringLiteral("asset"), assetId}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    QVERIFY(!state.project()->hasSequence(sequence));
    QVERIFY(!state.project()->asset(assetId));
    QVERIFY(state.activeSequenceId().isEmpty());
    QVERIFY(dispatcher.applyOne(QStringLiteral("undo"), {}).value(QStringLiteral("ok")).toBool());
    QVERIFY(state.project()->hasSequence(sequence));
    QVERIFY(state.project()->asset(assetId));
    QCOMPARE(state.project()->sequenceTracks(sequence).first().clips.size(), 1);

    // An empty timeline can't be placed; neither can a filled one from inside another timeline.
    state.openSequence(QString());
    made = newTimelineCall(dispatcher, {{QStringLiteral("name"), QStringLiteral("Empty")}, {QStringLiteral("open"), false}});
    const QString emptyAsset = made.value(QStringLiteral("asset")).toString();
    QVERIFY(!dispatcher.applyOne(QStringLiteral("place_clip"), {{QStringLiteral("asset"), emptyAsset}, {QStringLiteral("at"), 0.0}})
                 .value(QStringLiteral("ok")).toBool());
    made = newTimelineCall(dispatcher, {{QStringLiteral("name"), QStringLiteral("Host")}});
    QVERIFY(!dispatcher.applyOne(QStringLiteral("place_clip"), {{QStringLiteral("asset"), assetId}, {QStringLiteral("at"), 0.0}})
                 .value(QStringLiteral("ok")).toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("open_composite"), {{QStringLiteral("main"), true}}).value(QStringLiteral("ok")).toBool());

    // Placed on main: remove_asset is refused and the sequence survives.
    reply = dispatcher.applyOne(QStringLiteral("place_clip"), {{QStringLiteral("asset"), assetId}, {QStringLiteral("at"), 0.0}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    reply = dispatcher.applyOne(QStringLiteral("remove_asset"), {{QStringLiteral("asset"), assetId}});
    QVERIFY(!reply.value(QStringLiteral("ok")).toBool());
    QVERIFY(state.project()->hasSequence(sequence));
    QVERIFY(state.project()->asset(assetId));

    // Removing the active one switches to main.
    const QString hostSeq = made.value(QStringLiteral("sequence")).toString();
    const QString hostAsset = made.value(QStringLiteral("asset")).toString();
    QVERIFY(dispatcher.applyOne(QStringLiteral("open_composite"), {{QStringLiteral("sequence"), hostSeq}}).value(QStringLiteral("ok")).toBool());
    reply = dispatcher.applyOne(QStringLiteral("remove_asset"), {{QStringLiteral("asset"), hostAsset}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(reply).toJson()));
    QVERIFY(state.activeSequenceId().isEmpty());
    QVERIFY(!state.project()->hasSequence(hostSeq));
}

// #77: set_track({solo}) hears only soloed tracks; inspect marks the soloed row.
void McpTest::setTrackSolo()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto S = [](const char *k) { return QString::fromLatin1(k); };

    for (const char *type : {"audio", "audio", "text"})
        QVERIFY(dispatcher.applyOne(S("add_track"), {{S("type"), S(type)}}).value(S("ok")).toBool());
    QList<int> audio;
    int text = -1;
    const auto rows = [&] { return dispatcher.inspect({}).value(S("tracks")).toArray(); };
    for (const QJsonValue &v : rows()) {
        const QJsonObject row = v.toObject();
        QVERIFY(!row.contains(S("solo")));
        if (row.value(S("type")).toString() == QLatin1String("text"))
            text = row.value(S("i")).toInt();
        else if (row.value(S("type")).toString() == QLatin1String("audio"))
            audio.append(row.value(S("i")).toInt());
    }
    QVERIFY(text >= 0);
    QVERIFY(audio.size() >= 2);
    // New tracks go on top, so the two audio tracks added above are the first two rows.
    const int a = audio.at(0);
    const int b = audio.at(1);
    const auto onlySoloed = [&](const QList<int> &expected) {
        QList<int> got;
        for (const QJsonValue &v : rows()) {
            const QJsonObject row = v.toObject();
            if (row.contains(S("solo"))) {
                QVERIFY(row.value(S("solo")).toBool());
                got.append(row.value(S("i")).toInt());
            }
        }
        QCOMPARE(got, expected);
    };

    int undo = state.undoIndex();
    state.projectFile()->setDirty(false); // add_track dirtied it already
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QJsonObject batch = dispatcher.apply({{S("ops"), QJsonArray{op(S("set_track"), {{S("track"), a}, {S("solo"), true}})}}});
    QVERIFY2(batch.value(S("ok")).toBool(), qPrintable(dump(batch)));
    const QJsonObject result = batch.value(S("done")).toArray().at(0).toObject().value(S("result")).toObject();
    QVERIFY(result.value(S("solo")).toBool());
    for (const char *k : {"muted", "hidden", "locked", "exclude_from_export"})
        QVERIFY2(result.contains(S(k)), k);
    QCOMPARE(state.undoIndex(), undo + 1);
    QVERIFY(state.trackSolo(a));
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    onlySoloed({a});

    // Unchanged: no new undo step.
    batch = dispatcher.apply({{S("ops"), QJsonArray{op(S("set_track"), {{S("track"), a}, {S("solo"), true}})}}});
    QVERIFY(batch.value(S("ok")).toBool());
    QCOMPARE(state.undoIndex(), undo + 1);

    // solo + muted in one apply is one step.
    batch = dispatcher.apply({{S("ops"), QJsonArray{op(S("set_track"), {{S("track"), b}, {S("solo"), true}, {S("muted"), true}})}}});
    QVERIFY2(batch.value(S("ok")).toBool(), qPrintable(dump(batch)));
    QCOMPARE(state.undoIndex(), undo + 2);
    QVERIFY(state.trackSolo(b) && state.trackMuted(b));
    QVERIFY(dispatcher.apply({{S("ops"), QJsonArray{op(S("set_track"), {{S("track"), b}, {S("solo"), false}, {S("muted"), false}})}}})
                .value(S("ok")).toBool());

    // dry_run: ok, and a bogus key is rejected rather than ignored.
    batch = dispatcher.apply({{S("dry_run"), true}, {S("ops"), QJsonArray{op(S("set_track"), {{S("track"), a}, {S("solo"), false}})}}});
    QVERIFY2(batch.value(S("ok")).toBool(), qPrintable(dump(batch)));
    QVERIFY(!batch.contains(S("ignored")));
    batch = dispatcher.apply({{S("dry_run"), true}, {S("ops"), QJsonArray{op(S("set_track"), {{S("track"), a}, {S("soloo"), true}})}}});
    QCOMPARE(batch.value(S("error")).toString(), QStringLiteral("dry_run_failed"));
    QVERIFY(batch.value(S("problems")).toArray().at(0).toObject().value(S("detail")).toString().contains(S("soloo")));
    QVERIFY(state.trackSolo(a));

    // A text track can't be soloed, and the refusal changes nothing.
    undo = state.undoIndex();
    batch = dispatcher.apply({{S("ops"), QJsonArray{op(S("set_track"), {{S("track"), text}, {S("solo"), true}, {S("muted"), true}})}}});
    QVERIFY(!batch.value(S("ok")).toBool());
    QCOMPARE(batch.value(S("error")).toString(), QStringLiteral("apply_failed"));
    QCOMPARE(batch.value(S("failed")).toObject().value(S("error")).toString(), QStringLiteral("bad_args"));
    QVERIFY(!state.trackMuted(text));
    QVERIFY(!state.trackSolo(text));
    QCOMPARE(state.undoIndex(), undo);
    // Clearing is allowed on any track.
    QVERIFY(dispatcher.apply({{S("ops"), QJsonArray{op(S("set_track"), {{S("track"), text}, {S("solo"), false}})}}}).value(S("ok")).toBool());

    // The change feed names the field.
    const int rev = dispatcher.applyOne(S("changes"), {}).value(S("revision")).toInt();
    QVERIFY(dispatcher.apply({{S("ops"), QJsonArray{op(S("set_track"), {{S("track"), a}, {S("solo"), false}})}}}).value(S("ok")).toBool());
    const QJsonObject feed = dispatcher.applyOne(S("changes"), {{S("since"), rev}});
    QVERIFY2(feed.value(S("ok")).toBool(), qPrintable(dump(feed)));
    bool fieldSeen = false;
    for (const QJsonValue &c : feed.value(S("changes")).toArray())
        for (const QJsonValue &t : c.toObject().value(S("tracks")).toArray())
            if (t.toObject().value(S("fields")).toArray().contains(S("solo")))
                fieldSeen = true;
    QVERIFY2(fieldSeen, qPrintable(dump(feed)));
    QVERIFY(!state.trackSolo(a));

    // Undo reverts the last solo.
    state.undo();
    QVERIFY(state.trackSolo(a));

    // Atomic: a refused solo rolls the whole batch back.
    undo = state.undoIndex();
    const QString hash = state.project()->contentHash();
    batch = dispatcher.apply({{S("atomic"), true},
                              {S("ops"), QJsonArray{op(S("set_track"), {{S("track"), b}, {S("solo"), true}}),
                                                    op(S("set_track"), {{S("track"), text}, {S("solo"), true}})}}});
    QVERIFY(!batch.value(S("ok")).toBool());
    QVERIFY(batch.value(S("rolled_back")).toBool());
    QCOMPARE(state.project()->contentHash(), hash);
    QCOMPARE(state.undoIndex(), undo);
    QVERIFY(!state.trackSolo(b));

    // audio_summary: a row's solo, and soloed:[...] even for a track with no sound on it.
    drift::MediaAsset media;
    media.name = QStringLiteral("tone.wav");
    media.kind = drift::MediaKind::Audio;
    media.path = QStringLiteral("/nonexistent/tone.wav");
    media.durationUs = drift::secondsToUs(5.0);
    state.project()->addAsset(media);
    library.syncToProject();
    const int assetIndex = state.project()->assets().size() - 1;
    QVERIFY(dispatcher.applyOne(S("place_clip"), {{S("asset"), assetIndex}, {S("track"), a}, {S("at"), 0.0}}).value(S("ok")).toBool());
    const auto soloedOf = [&](const QJsonObject &sum) {
        QList<int> out;
        for (const QJsonValue &v : sum.value(S("soloed")).toArray())
            out.append(v.toInt());
        return out;
    };
    const auto soloRowOn = [&](const QJsonObject &sum, int track) {
        for (const QJsonValue &v : sum.value(S("tracks")).toArray())
            if (v.toObject().value(S("i")).toInt() == track)
                return v.toObject().value(S("solo")).toBool();
        return false;
    };
    const auto set = [&](int track, bool on) {
        QVERIFY(dispatcher.apply({{S("ops"), QJsonArray{op(S("set_track"), {{S("track"), track}, {S("solo"), on}})}}}).value(S("ok")).toBool());
    };
    const auto summary = [&] { return dispatcher.applyOne(S("audio_summary"), {}); };
    set(a, false); // from the undo above
    QJsonObject sum = summary();
    QVERIFY2(sum.value(S("ok")).toBool(), qPrintable(dump(sum)));
    QVERIFY(!sum.contains(S("soloed")));
    QVERIFY(!soloRowOn(sum, a));
    set(a, true);
    sum = summary();
    QVERIFY(soloRowOn(sum, a));
    QCOMPARE(soloedOf(sum), (QList<int>{a}));
    set(a, false);
    set(b, true); // an empty track: no row, yet it silences the rest
    sum = summary();
    QVERIFY(!soloRowOn(sum, a));
    QCOMPARE(soloedOf(sum), (QList<int>{b}));
    set(b, false);
    sum = summary();
    QVERIFY(!sum.contains(S("soloed")));
    QVERIFY(!soloRowOn(sum, a));

    // A transform layer carries no sound either (last: it moves the track indices).
    const QString t1 = dispatcher.applyOne(S("add_text"), {{S("text"), S("One")}, {S("at"), 0.0}}).value(S("id")).toString();
    const QString t2 = dispatcher.applyOne(S("add_text"), {{S("text"), S("Two")}, {S("at"), 0.0}}).value(S("id")).toString();
    const QJsonObject layer = dispatcher.applyOne(S("make_transform_layer"), {{S("clips"), QJsonArray{t1, t2}}});
    QVERIFY2(layer.value(S("ok")).toBool(), qPrintable(dump(layer)));
    batch = dispatcher.apply({{S("ops"), QJsonArray{op(S("set_track"), {{S("track"), layer.value(S("track")).toInt()}, {S("solo"), true}})}}});
    QVERIFY(!batch.value(S("ok")).toBool());
    QCOMPARE(batch.value(S("failed")).toObject().value(S("error")).toString(), QStringLiteral("bad_args"));
}

// list_files and import_url exist for an agent with nothing but MCP; a window never lists them.
void McpTest::workspaceListFilesStaysInside()
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir workspace;
    QTemporaryDir outside;
    QVERIFY(workspace.isValid() && outside.isValid());
    qputenv("DRIFT_WORKSPACE", workspace.path().toUtf8());
    const auto restore = qScopeGuard([] {
        qunsetenv("DRIFT_WORKSPACE");
        drift::mcp::setHeadlessOps(false);
        QStandardPaths::setTestModeEnabled(false);
    });

    const auto touch = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write("x") == 1;
    };
    const QDir root(workspace.path());
    QVERIFY(touch(root.filePath(QStringLiteral("a.mp4"))));
    QVERIFY(touch(root.filePath(QStringLiteral("b.txt"))));
    QVERIFY(root.mkdir(QStringLiteral("sub")));
    QVERIFY(touch(root.filePath(QStringLiteral("sub/c.mp4"))));
    QVERIFY(touch(QDir(outside.path()).filePath(QStringLiteral("secret.mp4"))));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto call = [&](const char *op, const QJsonObject &args) {
        return dispatcher.applyOne(QString::fromLatin1(op), args);
    };
    const auto names = [](const QJsonObject &result) {
        QStringList out;
        for (const QJsonValue &v : result.value(QStringLiteral("entries")).toArray())
            out.append(v.toObject().value(QStringLiteral("name")).toString());
        return out;
    };

    drift::mcp::setHeadlessOps(false);
    QVERIFY(!drift::mcp::opNames().contains(QStringLiteral("list_files")));
    QVERIFY(!drift::mcp::opNames().contains(QStringLiteral("import_url")));
    QCOMPARE(call("list_files", {}).value(QStringLiteral("error")).toString(), QStringLiteral("unknown_op"));
    drift::mcp::setHeadlessOps(true);
    QVERIFY(drift::mcp::opNames().contains(QStringLiteral("list_files")));
    QCOMPARE(drift::mcp::toolboxForOp(QStringLiteral("import_url")), QStringLiteral("media"));

    const QJsonObject top = call("list_files", {});
    QVERIFY2(top.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(top).toJson(QJsonDocument::Compact)));
    QCOMPARE(names(top), (QStringList{QStringLiteral("sub"), QStringLiteral("a.mp4"), QStringLiteral("b.txt")}));
    QCOMPARE(top.value(QStringLiteral("dir")).toString(), QString());
    const QJsonObject first = top.value(QStringLiteral("entries")).toArray().at(1).toObject();
    QCOMPARE(first.value(QStringLiteral("size")).toInteger(), 1);
    QVERIFY(!first.value(QStringLiteral("isDir")).toBool());
    QVERIFY(QFileInfo::exists(first.value(QStringLiteral("path")).toString()));

    // Folders stay listed whatever the glob, so the agent can still walk down.
    QCOMPARE(names(call("list_files", {{QStringLiteral("glob"), QStringLiteral("*.mp4")}})),
             (QStringList{QStringLiteral("sub"), QStringLiteral("a.mp4")}));
    const QJsonObject sub = call("list_files", {{QStringLiteral("dir"), QStringLiteral("sub")}});
    QCOMPARE(names(sub), QStringList{QStringLiteral("c.mp4")});
    QCOMPARE(sub.value(QStringLiteral("dir")).toString(), QStringLiteral("sub"));

    for (const QString &escape : {QStringLiteral(".."), QStringLiteral("sub/../.."), QStringLiteral("sub/.."), outside.path()}) {
        const QJsonObject refused = call("list_files", {{QStringLiteral("dir"), escape}});
        QVERIFY2(!refused.value(QStringLiteral("ok")).toBool(), qPrintable(escape));
        QCOMPARE(refused.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    }

#ifndef Q_OS_WIN
    // QFile::link makes a .lnk shortcut on Windows, not a symlink.
    QVERIFY(QFile::link(outside.path(), root.filePath(QStringLiteral("out"))));
    QVERIFY(QFile::link(QDir(outside.path()).filePath(QStringLiteral("secret.mp4")), root.filePath(QStringLiteral("leak.mp4"))));
    QVERIFY(QFile::link(root.filePath(QStringLiteral("a.mp4")), root.filePath(QStringLiteral("alias.mp4"))));
    const QStringList listed = names(call("list_files", {}));
    QVERIFY2(!listed.contains(QStringLiteral("out")) && !listed.contains(QStringLiteral("leak.mp4")), qPrintable(listed.join(' ')));
    QVERIFY(listed.contains(QStringLiteral("alias.mp4")));
    QCOMPARE(call("list_files", {{QStringLiteral("dir"), QStringLiteral("out")}}).value(QStringLiteral("error")).toString(),
             QStringLiteral("bad_args"));
#endif
}

void McpTest::workspaceImportUrl()
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir workspace;
    QVERIFY(workspace.isValid());
    qputenv("DRIFT_WORKSPACE", workspace.path().toUtf8());
    qputenv("DRIFT_FILES_URL", "http://files.test:8081/");
    const auto restore = qScopeGuard([] {
        qunsetenv("DRIFT_WORKSPACE");
        qunsetenv("DRIFT_FILES_URL");
        drift::mcp::setHeadlessOps(false);
        QStandardPaths::setTestModeEnabled(false);
    });
    drift::mcp::setHeadlessOps(true);

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    for (const QString &url : {QStringLiteral("ftp://example.com/a.mp4"), QStringLiteral("file:///etc/passwd"),
                               QStringLiteral("javascript:alert(1)"), QStringLiteral("not a url"), QStringLiteral("http://")}) {
        const QJsonObject refused = dispatcher.applyOne(QStringLiteral("import_url"), {{QStringLiteral("url"), url}});
        QCOMPARE(refused.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    }

    // A one-shot HTTP server on loopback: no test reaches the internet.
    const QByteArray body("drift test payload");
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        QTcpSocket *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [socket, body] {
            if (!socket->readAll().contains("\r\n\r\n"))
                return;
            // A name with folders in it must land in downloads/ all the same.
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n"
                          "Content-Disposition: attachment; filename=\"../evil:name.bin\"\r\n"
                          "Connection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    });

    QSignalSpy finished(state.jobRegistry(), &JobRegistry::jobFinished);
    const QJsonObject started = dispatcher.applyOne(
        QStringLiteral("import_url"),
        {{QStringLiteral("url"), QStringLiteral("http://127.0.0.1:%1/clip").arg(server.serverPort())},
         {QStringLiteral("import"), false}});
    QVERIFY2(started.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(started).toJson(QJsonDocument::Compact)));
    const QString id = started.value(QStringLiteral("job_id")).toString();
    QVERIFY(!id.isEmpty());
    QVERIFY(finished.wait(20000));

    const QJsonObject job = dispatcher.applyOne(QStringLiteral("get_job"), {{QStringLiteral("id"), id}});
    QVERIFY2(job.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(job).toJson(QJsonDocument::Compact)));
    const QJsonObject result = job.value(QStringLiteral("result")).toObject();
    const QString downloads = QDir(QFileInfo(workspace.path()).canonicalFilePath()).filePath(QStringLiteral("downloads"));
    QCOMPARE(result.value(QStringLiteral("path")).toString(), QDir(downloads).filePath(QStringLiteral("evil_name.bin")));
    QCOMPARE(result.value(QStringLiteral("url")).toString(), QStringLiteral("http://files.test:8081/downloads/evil_name.bin"));
    QVERIFY(!result.contains(QStringLiteral("assets")));
    QFile saved(result.value(QStringLiteral("path")).toString());
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), body);
    QCOMPARE(QDir(downloads).entryList(QDir::Files | QDir::Hidden), QStringList{QStringLiteral("evil_name.bin")});
    QCOMPARE(library.count(), 0);
}

void McpTest::workspaceFileUrl()
{
    QTemporaryDir workspace;
    QTemporaryDir outside;
    QVERIFY(workspace.isValid() && outside.isValid());
    qputenv("DRIFT_WORKSPACE", workspace.path().toUtf8());
    const auto restore = qScopeGuard([] {
        qunsetenv("DRIFT_WORKSPACE");
        qunsetenv("DRIFT_FILES_URL");
    });
    QVERIFY(QDir(workspace.path()).mkdir(QStringLiteral("out dir")));
    const QString inside = QDir(workspace.path()).filePath(QStringLiteral("out dir/my clip#1.mp4"));

    QCOMPARE(drift::mcp::workspace::fileUrl(inside), QString()); // DRIFT_FILES_URL unset
    qputenv("DRIFT_FILES_URL", "http://host:8081");
    // Not written yet, as with export_video({wait:false}).
    QCOMPARE(drift::mcp::workspace::fileUrl(inside), QStringLiteral("http://host:8081/out%20dir/my%20clip%231.mp4"));
    QCOMPARE(drift::mcp::workspace::fileUrl(QDir(outside.path()).filePath(QStringLiteral("x.mp4"))), QString());
}

// A container image bakes addons into <prefix>/share/drift/addons; the user's own root wins on a
// shared id, and nothing the user does removes or rewrites the system one.
void McpTest::systemAddonRootMergesUnderUserRoot()
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir system;
    QVERIFY(system.isValid());
    const QString userRoot = drift::addon::addonsDir();
    QDir(userRoot).removeRecursively();
    const auto restore = qScopeGuard([&] {
        drift::addon::setSystemAddonsDir({});
        QDir(drift::addon::addonsDir()).removeRecursively();
        drift::addon::reloadAddonRegistry();
        QStandardPaths::setTestModeEnabled(false);
    });

    const auto record = [](const QString &root, const QStringList &ids) {
        QJsonArray addons;
        for (const QString &id : ids) {
            if (!QDir(root).mkpath(id + QStringLiteral("/stickers")))
                return false;
            addons.append(QJsonObject{
                {QStringLiteral("id"), id},
                {QStringLiteral("version"), QStringLiteral("1.0.0")},
                {QStringLiteral("name"), id},
                {QStringLiteral("provides"), QJsonArray{QJsonObject{{QStringLiteral("kind"), QStringLiteral("stickers")},
                                                                    {QStringLiteral("root"), QStringLiteral("stickers")}}}},
            });
        }
        QFile file(QDir(root).filePath(QStringLiteral("installed.json")));
        return file.open(QIODevice::WriteOnly)
            && file.write(QJsonDocument(QJsonObject{{QStringLiteral("schema"), 1}, {QStringLiteral("addons"), addons}}).toJson()) > 0;
    };
    QVERIFY(record(system.path(), {QStringLiteral("sys.only"), QStringLiteral("shared.pack")}));
    QVERIFY(record(userRoot, {QStringLiteral("shared.pack")}));

    drift::addon::setSystemAddonsDir(system.path());
    drift::addon::reloadAddonRegistry();

    const drift::addon::InstalledAddon *sysOnly = drift::addon::installedAddon(QStringLiteral("sys.only"));
    QVERIFY(sysOnly);
    QVERIFY(sysOnly->system);
    const QString sysDir = QDir(system.path()).filePath(QStringLiteral("sys.only"));
    QCOMPARE(sysOnly->dir, sysDir);
    const drift::addon::InstalledAddon *shared = drift::addon::installedAddon(QStringLiteral("shared.pack"));
    QVERIFY(shared);
    QVERIFY(!shared->system);
    QCOMPARE(shared->dir, QDir(userRoot).filePath(QStringLiteral("shared.pack")));
    // Everything that resolves content finds the system copy: catalog roots and path tracing.
    QVERIFY(drift::addon::addonRootsForKind(QStringLiteral("stickers")).contains(QDir(sysDir).filePath(QStringLiteral("stickers"))));
    QCOMPARE(drift::addon::addonForPath(QDir(sysDir).filePath(QStringLiteral("stickers/a.png"))), sysOnly);

    AddonManager addons;
    QVERIFY(addons.entry(QStringLiteral("sys.only")).system);
    QCOMPARE(addons.entry(QStringLiteral("sys.only")).state, QStringLiteral("installed"));

    addons.uninstall(QStringLiteral("sys.only"));
    QVERIFY(drift::addon::installedAddon(QStringLiteral("sys.only")));
    QVERIFY(QDir(sysDir).exists());
    QVERIFY2(addons.status().contains(QStringLiteral("cannot be removed")), qPrintable(addons.status()));

    // Removing the user's copy uncovers the system one instead of leaving nothing.
    addons.uninstall(QStringLiteral("shared.pack"));
    QVERIFY(!QDir(QDir(userRoot).filePath(QStringLiteral("shared.pack"))).exists());
    const drift::addon::InstalledAddon *uncovered = drift::addon::installedAddon(QStringLiteral("shared.pack"));
    QVERIFY(uncovered);
    QVERIFY(uncovered->system);

    // The user's installed.json never takes in a system entry.
    QFile userRegistry(QDir(userRoot).filePath(QStringLiteral("installed.json")));
    QVERIFY(userRegistry.open(QIODevice::ReadOnly));
    QCOMPARE(QJsonDocument::fromJson(userRegistry.readAll()).object().value(QStringLiteral("addons")).toArray().size(), 0);

    // While addonsDir() is redirected (--install-addons --addons-root) the system root is not read.
    QTemporaryDir target;
    drift::addon::setAddonsDir(target.path());
    const auto unredirect = qScopeGuard([] { drift::addon::setAddonsDir({}); });
    QVERIFY(!drift::addon::installedAddon(QStringLiteral("sys.only")));
    QCOMPARE(drift::addon::addonInstallDir(QStringLiteral("x")), QDir(target.path()).filePath(QStringLiteral("x")));
}

void McpTest::exportChaptersReturnsFormatsAndWritesFile()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    // No bookmarks yet: txt reports not_found, csv/json succeed with count 0.
    const QJsonObject emptyTxt = dispatcher.applyOne(QStringLiteral("export_chapters"), {});
    QVERIFY(!emptyTxt.value(QStringLiteral("ok")).toBool());
    QCOMPARE(emptyTxt.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));

    const QJsonObject emptyJson = dispatcher.applyOne(
        QStringLiteral("export_chapters"), {{QStringLiteral("format"), QStringLiteral("json")}});
    QVERIFY(emptyJson.value(QStringLiteral("ok")).toBool());
    QCOMPARE(emptyJson.value(QStringLiteral("count")).toInt(), 0);

    // A text clip (kTextClipDurationUs, 5 s) and two bookmarks inside it: a bookmark at the
    // timeline's end would start an empty chapter and be dropped.
    QVERIFY(dispatcher.applyOne(QStringLiteral("add_text"),
                                {{QStringLiteral("text"), QStringLiteral("Hello")},
                                 {QStringLiteral("at"), 0.0}})
                .value(QStringLiteral("ok"))
                .toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("add_bookmark"),
                                {{QStringLiteral("at"), 0.0}, {QStringLiteral("label"), QStringLiteral("Intro")}})
                .value(QStringLiteral("ok"))
                .toBool());
    QVERIFY(dispatcher.applyOne(QStringLiteral("add_bookmark"),
                                {{QStringLiteral("at"), 3.0}, {QStringLiteral("label"), QStringLiteral("Main")}})
                .value(QStringLiteral("ok"))
                .toBool());

    const QJsonObject txt = dispatcher.applyOne(QStringLiteral("export_chapters"), {});
    QVERIFY(txt.value(QStringLiteral("ok")).toBool());
    QCOMPARE(txt.value(QStringLiteral("format")).toString(), QStringLiteral("txt"));
    QCOMPARE(txt.value(QStringLiteral("count")).toInt(), 2);
    QVERIFY(!txt.contains(QStringLiteral("path")));
    const QString txtContent = txt.value(QStringLiteral("content")).toString();
    QVERIFY(txtContent.contains(QStringLiteral("0:00 Intro")));
    QVERIFY(txtContent.contains(QStringLiteral("0:03 Main")));

    const QJsonObject csv = dispatcher.applyOne(
        QStringLiteral("export_chapters"), {{QStringLiteral("format"), QStringLiteral("csv")}});
    QVERIFY(csv.value(QStringLiteral("ok")).toBool());
    QCOMPARE(csv.value(QStringLiteral("format")).toString(), QStringLiteral("csv"));
    QCOMPARE(csv.value(QStringLiteral("count")).toInt(), 2);
    const QString csvContent = csv.value(QStringLiteral("content")).toString();
    QVERIFY(csvContent.startsWith(QStringLiteral("index,start_seconds,")));
    QVERIFY(csvContent.contains(QStringLiteral("Intro")));
    QVERIFY(csvContent.contains(QStringLiteral("Main")));

    const QJsonObject json = dispatcher.applyOne(
        QStringLiteral("export_chapters"), {{QStringLiteral("format"), QStringLiteral("json")}});
    QVERIFY(json.value(QStringLiteral("ok")).toBool());
    QCOMPARE(json.value(QStringLiteral("format")).toString(), QStringLiteral("json"));
    QCOMPARE(json.value(QStringLiteral("count")).toInt(), 2);
    const QJsonDocument parsed = QJsonDocument::fromJson(json.value(QStringLiteral("content")).toString().toUtf8());
    QVERIFY(parsed.isObject());
    QCOMPARE(parsed.object().value(QStringLiteral("chapters")).toArray().size(), 2);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString outPath = dir.filePath(QStringLiteral("chapters.txt"));
    const QJsonObject written = dispatcher.applyOne(
        QStringLiteral("export_chapters"),
        {{QStringLiteral("format"), QStringLiteral("txt")}, {QStringLiteral("path"), outPath}});
    QVERIFY(written.value(QStringLiteral("ok")).toBool());
    QCOMPARE(written.value(QStringLiteral("path")).toString(), QFileInfo(outPath).absoluteFilePath());
    QFile f(outPath);
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(f.readAll()), txtContent);
}

void McpTest::chapterOpsSchemasAndErrorPaths()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);

    // embed_chapters is the only key; the old embedChapters alias is gone.
    const QJsonObject exportProps = drift::mcp::opInputSchema(QStringLiteral("export_video"))
                                        .value(QStringLiteral("properties"))
                                        .toObject();
    QVERIFY(exportProps.contains(QStringLiteral("embed_chapters")));
    QVERIFY(!exportProps.contains(QStringLiteral("embedChapters")));

    const QJsonObject presetProps = drift::mcp::opInputSchema(QStringLiteral("export_with_preset"))
                                        .value(QStringLiteral("properties"))
                                        .toObject();
    QVERIFY(presetProps.contains(QStringLiteral("embed_chapters")));
    QVERIFY(!presetProps.contains(QStringLiteral("embedChapters")));

    const QJsonObject dryExport = dispatcher.apply({
        {QStringLiteral("dry_run"), true},
        {QStringLiteral("ops"), QJsonArray{
            QJsonObject{{QStringLiteral("tool"), QStringLiteral("export_video")},
                        {QStringLiteral("args"), QJsonObject{{QStringLiteral("path"), QStringLiteral("/renders/out.mp4")},
                                                             {QStringLiteral("embed_chapters"), false}}}},
            QJsonObject{{QStringLiteral("tool"), QStringLiteral("export_with_preset")},
                        {QStringLiteral("args"), QJsonObject{{QStringLiteral("path"), QStringLiteral("/renders/out2.mp4")},
                                                             {QStringLiteral("preset"), QStringLiteral("1080p")},
                                                             {QStringLiteral("embed_chapters"), true}}}},
        }},
    });
    QVERIFY(dryExport.value(QStringLiteral("ok")).toBool());

    // bookmark_chapters: missing clip and wrong clip kind.
    QCOMPARE(drift::mcp::toolboxForOp(QStringLiteral("bookmark_chapters")), QStringLiteral("timeline"));
    const QJsonObject missingClip = dispatcher.applyOne(
        QStringLiteral("bookmark_chapters"), {{QStringLiteral("clip"), QStringLiteral("no-such-clip")}});
    QVERIFY(!missingClip.value(QStringLiteral("ok")).toBool());
    QCOMPARE(missingClip.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));

    const QJsonObject textClip = dispatcher.applyOne(
        QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("T")}, {QStringLiteral("at"), 0.0}});
    QVERIFY(textClip.value(QStringLiteral("ok")).toBool());
    const QJsonObject wrongKind = dispatcher.applyOne(
        QStringLiteral("bookmark_chapters"), {{QStringLiteral("clip"), textClip.value(QStringLiteral("id")).toString()}});
    QVERIFY(!wrongKind.value(QStringLiteral("ok")).toBool());
    QCOMPARE(wrongKind.value(QStringLiteral("error")).toString(), QStringLiteral("type_mismatch"));

    // source_lab_import_chapters: no loaded asset, and unknown asset.
    QCOMPARE(drift::mcp::toolboxForOp(QStringLiteral("source_lab_import_chapters")), QStringLiteral("media"));
    const QJsonObject noAsset = dispatcher.applyOne(QStringLiteral("source_lab_import_chapters"), {});
    QVERIFY(!noAsset.value(QStringLiteral("ok")).toBool());
    QCOMPARE(noAsset.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    const QJsonObject unknownAsset = dispatcher.applyOne(
        QStringLiteral("source_lab_import_chapters"), {{QStringLiteral("asset"), QStringLiteral("missing-id")}});
    QVERIFY(!unknownAsset.value(QStringLiteral("ok")).toBool());
    QCOMPARE(unknownAsset.value(QStringLiteral("error")).toString(), QStringLiteral("not_found"));

    // queue_chapter_exports: missing output_dir, unset hook, and mock hook round-trip.
    QCOMPARE(drift::mcp::toolboxForOp(QStringLiteral("queue_chapter_exports")), QStringLiteral("project"));
    QVERIFY(drift::mcp::undoExemptOps().contains(QStringLiteral("export_chapters")));
    QVERIFY(drift::mcp::undoExemptOps().contains(QStringLiteral("queue_chapter_exports")));

    const QJsonObject noDir = dispatcher.applyOne(QStringLiteral("queue_chapter_exports"), {});
    QVERIFY(!noDir.value(QStringLiteral("ok")).toBool());
    QCOMPARE(noDir.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));

    QTemporaryDir outDir;
    QVERIFY(outDir.isValid());
    const QJsonObject noQueue = dispatcher.applyOne(
        QStringLiteral("queue_chapter_exports"), {{QStringLiteral("output_dir"), outDir.path()}});
    QVERIFY(!noQueue.value(QStringLiteral("ok")).toBool());
    QCOMPARE(noQueue.value(QStringLiteral("error")).toString(), QStringLiteral("unsupported"));

    drift::ExportOptions capturedSettings;
    QString capturedTarget;
    bool capturedHold = false;
    drift::mcp::setChapterQueueHook(
        [&](const QUrl &, const drift::ExportOptions &settings, const QString &target, bool hold) {
            capturedSettings = settings;
            capturedTarget = target;
            capturedHold = hold;
            return drift::mcp::ChapterQueueResult{.jobIds = {QStringLiteral("j1"), QStringLiteral("j2")}, .error = {}};
        });
    const auto clearHook = qScopeGuard([] { drift::mcp::setChapterQueueHook({}); });

    const QJsonObject queued = dispatcher.applyOne(
        QStringLiteral("queue_chapter_exports"),
        {{QStringLiteral("output_dir"), outDir.path()},
         {QStringLiteral("target"), QStringLiteral("farm")},
         {QStringLiteral("hold"), true},
         {QStringLiteral("crf"), 20}});
    QVERIFY(queued.value(QStringLiteral("ok")).toBool());
    QCOMPARE(queued.value(QStringLiteral("queued")).toInt(), 2);
    QCOMPARE(queued.value(QStringLiteral("job_ids")).toArray(),
             QJsonArray({QStringLiteral("j1"), QStringLiteral("j2")}));
    QCOMPARE(capturedTarget, QStringLiteral("farm"));
    QCOMPARE(capturedHold, true);
    QCOMPARE(capturedSettings.crf, 20);
}

QTEST_MAIN(McpTest)

#include "tst_mcp.moc"
