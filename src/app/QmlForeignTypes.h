#pragma once

#include <QJSEngine>
#include <QQmlEngine>
#include <QtQml/qqmlregistration.h>

#include "app/bin/AssetKindFilterModel.h"
#include "app/bin/AssetLibrary.h"
#include "app/bin/AssetPreviewController.h"
#include "app/bin/BinFolderListModel.h"
#include "app/bin/MediaBinController.h"
#include "app/bin/SourceLabController.h"
#include "app/bin/MediaRepairController.h"
#include "app/bin/MediaRepairFileModel.h"
#include "app/color/ColorController.h"
#include "app/color/ScopesController.h"
#include "app/commandbar/CommandBarController.h"
#include "app/crash/CrashReporter.h"
#include "app/editor/BlendPreviewController.h"
#include "app/editor/EditorState.h"
#include "app/editor/InterchangeController.h"
#include "app/editor/LayoutStore.h"
#include "app/editor/PreferencesController.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/ProjectFolderController.h"
#include "app/editor/SearchIndex.h"
#include "app/editor/StorageController.h"
#include "app/editor/TimelineClipsModel.h"
#include "app/editor/WorkspaceStore.h"
#include "app/editor/keymap/Keymap.h"
#include "app/editor/sessions/CurveEditorController.h"
#include "app/editor/sessions/EqCurveModel.h"
#include "app/editor/sessions/KeyframeController.h"
#include "app/editor/sessions/KeyframeCurvesModel.h"
#include "app/editor/sessions/KeyframeInteraction.h"
#include "app/editor/sessions/KeyframeRowsModel.h"
#include "app/editor/sessions/KeyframeSelection.h"
#include "app/editor/sessions/KeyframeTimeView.h"
#include "app/editor/sessions/MaskEditSession.h"
#include "app/editor/sessions/MaskStackModel.h"
#include "app/editor/sessions/MaskingController.h"
#include "app/editor/sessions/PathEditSession.h"
#include "app/editor/sessions/SpeedCurveController.h"
#include "app/editor/sessions/SubtitleController.h"
#include "app/editor/sessions/TeleprompterController.h"
#include "app/forge/AudioForgeController.h"
#include "app/forge/ForgeController.h"
#include "app/scenegraph/SceneGraphController.h"
#include "app/scenegraph/SceneTemplateController.h"
#include "app/jobs/audio/AudioAlignController.h"
#include "app/jobs/audio/EqualizerController.h"
#include "app/jobs/audio/DenoiseController.h"
#include "app/jobs/audio/TtsController.h"
#include "app/jobs/audio/VoiceLibrary.h"
#include "app/jobs/capture/CaptureController.h"
#include "app/jobs/render/BakeController.h"
#include "app/jobs/vision/DepthController.h"
#include "app/jobs/vision/FaceTrackingController.h"
#include "app/jobs/vision/RestoreController.h"
#include "app/jobs/vision/SceneDetectController.h"
#include "app/jobs/vision/SegmentationController.h"
#include "app/jobs/vision/StabilizeController.h"
#include "app/jobs/vision/TrackerListModel.h"
#include "app/jobs/vision/TrackingController.h"
#include "app/mcp/AgentImageLog.h"
#include "app/mcp/McpController.h"
#include "app/online/CloudProviders.h"
#include "app/online/addons/AddonManager.h"
#include "app/online/assets/DriftAssetStore.h"
#include "app/online/assets/SfxLibrary.h"
#include "app/online/downloads/DownloadCenter.h"
#include "app/online/marketplace/CommunityInstaller.h"
#include "app/online/marketplace/MarketInstallRouter.h"
#include "app/online/marketplace/MarketplaceManifest.h"
#include "app/online/marketplace/StockInstaller.h"
#include "app/online/updates/UpdateChecker.h"
#include "app/platform/FileDialogs.h"
#include "app/platform/Gamepad.h"
#include "app/platform/Haptics.h"
#include "app/platform/PlatformDrag.h"
#include "app/platform/PointerDevices.h"
#include "app/platform/PointerLock.h"
#include "app/procedural/ProceduralEditorController.h"
#include "app/procedural/ProceduralHighlighter.h"
#include "app/surfaces/ControlSurfaceManager.h"
#include "app/surfaces/SurfaceHub.h"
#include "playback/PlaybackEngine.h"
#include "playback/stats/PlaybackStats.h"
#include "ui/manip/CurveGraphModel.h"
#include "ui/manip/DragSession.h"
#include "ui/manip/ManipModifiers.h"
#include "ui/manip/ManipQml.h"
#include "ui/manip/StrokeSmoother.h"
#include "ui/preview/Outliner3dModel.h"
#include "ui/preview/PreviewController.h"
#include "ui/preview/PreviewMediaPlayer.h"
#include "ui/preview/PreviewVideoOutput.h"
#include "ui/theme/ThemeManager.h"
#include "ui/timeline/TimelineTrackItem.h"
#include "ui/timeline/TimelineViewState.h"
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
#include "app/farm/FarmCoordinator.h"
#include "app/farm/RenderQueue.h"
#endif

// QML names for types that live in a static library (driftapp, driftsurfaces) or that QML reaches
// as a singleton object main() owns. qmltyperegistrar only registers types the drift target moc'd
// itself, so a type from a library is exposed through a QML_FOREIGN wrapper. A type that is
// compiled into drift carries its own QML_ELEMENT in its header instead.

// An existing object published as a singleton: main() sets `instance` before the QML engine
// loads anything, and the engine must never delete it (most live on main()'s stack).
#define DRIFT_QML_INSTANCE_SINGLETON(Wrapper, Type, QmlName)                                        \
    struct Wrapper                                                                                  \
    {                                                                                               \
        Q_GADGET                                                                                    \
        QML_FOREIGN(Type)                                                                           \
        QML_SINGLETON                                                                               \
        QML_NAMED_ELEMENT(QmlName)                                                                  \
    public:                                                                                         \
        static inline Type *instance = nullptr;                                                     \
        static Type *create(QQmlEngine *, QJSEngine *)                                              \
        {                                                                                           \
            Q_ASSERT(instance);                                                                     \
            QJSEngine::setObjectOwnership(instance, QJSEngine::CppOwnership);                       \
            return instance;                                                                        \
        }                                                                                           \
    };

namespace qmlforeign {

DRIFT_QML_INSTANCE_SINGLETON(AssetLibraryQml, AssetLibrary, AssetLibrary)
DRIFT_QML_INSTANCE_SINGLETON(BinFolderModelQml, BinFolderListModel, BinFolderModel)
DRIFT_QML_INSTANCE_SINGLETON(EditorStateQml, EditorState, EditorState)
DRIFT_QML_INSTANCE_SINGLETON(AppControllerQml, EditorState, AppController)
DRIFT_QML_INSTANCE_SINGLETON(ProceduralEditorQml, ProceduralEditorController, ProceduralEditor)
DRIFT_QML_INSTANCE_SINGLETON(ForgeQml, ForgeController, Forge)
DRIFT_QML_INSTANCE_SINGLETON(AudioForgeQml, AudioForgeController, AudioForge)
DRIFT_QML_INSTANCE_SINGLETON(SceneGraphQml, SceneGraphController, SceneGraph)
DRIFT_QML_INSTANCE_SINGLETON(SceneTemplatesQml, SceneTemplateController, SceneTemplates)
DRIFT_QML_INSTANCE_SINGLETON(FileDialogsQml, FileDialogs, FileDialogs)
DRIFT_QML_INSTANCE_SINGLETON(AddonsQml, AddonManager, Addons)
DRIFT_QML_INSTANCE_SINGLETON(StockInstallerQml, StockInstaller, StockInstaller)
DRIFT_QML_INSTANCE_SINGLETON(CommunityInstallerQml, CommunityInstaller, CommunityInstaller)
DRIFT_QML_INSTANCE_SINGLETON(MarketInstallQml, MarketInstallRouter, MarketInstall)
DRIFT_QML_INSTANCE_SINGLETON(DriftAssetsQml, DriftAssetStore, DriftAssets)
DRIFT_QML_INSTANCE_SINGLETON(SfxQml, SfxLibrary, Sfx)
DRIFT_QML_INSTANCE_SINGLETON(MarketplaceQml, MarketplaceManifest, Marketplace)
DRIFT_QML_INSTANCE_SINGLETON(DownloadsQml, DownloadCenter, Downloads)
DRIFT_QML_INSTANCE_SINGLETON(UpdatesQml, UpdateChecker, Updates)
DRIFT_QML_INSTANCE_SINGLETON(LayoutMemoryQml, LayoutStore, LayoutMemory)
DRIFT_QML_INSTANCE_SINGLETON(WorkspacesQml, WorkspaceStore, Workspaces)
DRIFT_QML_INSTANCE_SINGLETON(SearchIndexQml, SearchIndex, SearchIndex)
DRIFT_QML_INSTANCE_SINGLETON(HapticsQml, drift::Haptics, Haptics)
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
DRIFT_QML_INSTANCE_SINGLETON(RenderQueueQml, drift::farm::RenderQueue, RenderQueue)
DRIFT_QML_INSTANCE_SINGLETON(RenderFarmQml, drift::farm::FarmCoordinator, RenderFarm)
#endif
DRIFT_QML_INSTANCE_SINGLETON(PointerDevicesQml, drift::PointerDevices, PointerDevices)
DRIFT_QML_INSTANCE_SINGLETON(PointerLockQml, drift::PointerLock, PointerLock)
DRIFT_QML_INSTANCE_SINGLETON(GamepadQml, drift::Gamepad, Gamepad)
DRIFT_QML_INSTANCE_SINGLETON(SurfaceHubQml, drift::SurfaceHub, SurfaceHub)
DRIFT_QML_INSTANCE_SINGLETON(PlatformDragQml, drift::PlatformDrag, PlatformDrag)
DRIFT_QML_INSTANCE_SINGLETON(CrashReportsQml, CrashReporter, CrashReports)
// Compiled into drift, but wrapped all the same: ThemeManager is default-constructible, and Qt then
// ignores a create() of its own and gives QML a second instance.
DRIFT_QML_INSTANCE_SINGLETON(ThemeManagerQml, ThemeManager, ThemeManager)

struct ManipQml
{
    Q_GADGET
    QML_FOREIGN(drift::manip::ManipService)
    QML_SINGLETON
    QML_NAMED_ELEMENT(Manip)
};

// A gadget exposed as a namespace: QML sees an uncreatable type (obtained from Manip.fromQtFlags) rather than a lowercase-named value type.
namespace ManipModifiersQml {
Q_NAMESPACE
QML_FOREIGN_NAMESPACE(drift::manip::ManipModifiers)
QML_NAMED_ELEMENT(ManipModifiers)
} // namespace ManipModifiersQml

struct DragSessionQml
{
    Q_GADGET
    QML_FOREIGN(drift::manip::DragSession)
    QML_NAMED_ELEMENT(DragSession)
    QML_UNCREATABLE("Use EditorState.drag")
};

struct TimelineViewStateQml
{
    Q_GADGET
    QML_FOREIGN(TimelineViewState)
    QML_NAMED_ELEMENT(TimelineViewState)
};

struct TimelineTrackClipsQml
{
    Q_GADGET
    QML_FOREIGN(TimelineTrackItem)
    QML_NAMED_ELEMENT(TimelineTrackClips)
};

struct KeyframeSelectionQml
{
    Q_GADGET
    QML_FOREIGN(KeyframeSelection)
    QML_NAMED_ELEMENT(KeyframeSelection)
};

struct AssetKindFilterModelQml
{
    Q_GADGET
    QML_FOREIGN(AssetKindFilterModel)
    QML_NAMED_ELEMENT(AssetKindFilterModel)
};

struct KeyframeTimeViewQml
{
    Q_GADGET
    QML_FOREIGN(KeyframeTimeView)
    QML_NAMED_ELEMENT(KeyframeTimeView)
};

struct TimelineClipsModelQml
{
    Q_GADGET
    QML_FOREIGN(TimelineClipsModel)
    QML_NAMED_ELEMENT(TimelineClipsModel)
    QML_UNCREATABLE("Use EditorState.clipsModel()")
};

struct KeyframeRowsModelQml
{
    Q_GADGET
    QML_FOREIGN(KeyframeRowsModel)
    QML_NAMED_ELEMENT(KeyframeRowsModel)
};

struct KeyframeCurvesModelQml
{
    Q_GADGET
    QML_FOREIGN(KeyframeCurvesModel)
    QML_NAMED_ELEMENT(KeyframeCurvesModel)
};

struct KeyframeInteractionQml
{
    Q_GADGET
    QML_FOREIGN(KeyframeInteraction)
    QML_NAMED_ELEMENT(KeyframeInteraction)
};

struct ClipFrameMapperQml
{
    Q_GADGET
    QML_FOREIGN(drift::manip::ClipFrameMapperItem)
    QML_NAMED_ELEMENT(ClipFrameMapper)
};

struct PreviewMediaPlayerQml
{
    Q_GADGET
    QML_FOREIGN(PreviewMediaPlayer)
    QML_NAMED_ELEMENT(PreviewMediaPlayer)
};

struct PreviewVideoOutputQml
{
    Q_GADGET
    QML_FOREIGN(PreviewVideoOutput)
    QML_NAMED_ELEMENT(PreviewVideoOutput)
};

struct StrokeSmootherQml
{
    Q_GADGET
    QML_FOREIGN(drift::manip::StrokeSmoother)
    QML_NAMED_ELEMENT(StrokeSmoother)
};

struct CurveGraphModelQml
{
    Q_GADGET
    QML_FOREIGN(drift::manip::CurveGraphModel)
    QML_NAMED_ELEMENT(CurveGraphModel)
};

struct ProceduralHighlighterQml
{
    Q_GADGET
    QML_FOREIGN(ProceduralHighlighter)
    QML_NAMED_ELEMENT(ProceduralHighlighter)
};

struct AgentImageLogQml
{
    Q_GADGET
    QML_FOREIGN(AgentImageLog)
    QML_NAMED_ELEMENT(AgentImageLog)
    QML_UNCREATABLE("Use EditorState.mcp.imageLog")
};

struct AssetPreviewControllerQml
{
    Q_GADGET
    QML_FOREIGN(AssetPreviewController)
    QML_NAMED_ELEMENT(AssetPreviewController)
    QML_UNCREATABLE("Use EditorState.assetPreview")
};

struct AudioAlignControllerQml
{
    Q_GADGET
    QML_FOREIGN(AudioAlignController)
    QML_NAMED_ELEMENT(AudioAlignController)
    QML_UNCREATABLE("Use EditorState.audioAlign")
};

struct EqualizerControllerQml
{
    Q_GADGET
    QML_FOREIGN(EqualizerController)
    QML_NAMED_ELEMENT(EqualizerController)
    QML_UNCREATABLE("Use EditorState.equalizer")
};

struct EqCurveModelQml
{
    Q_GADGET
    QML_FOREIGN(EqCurveModel)
    QML_NAMED_ELEMENT(EqCurveModel)
};

struct BakeControllerQml
{
    Q_GADGET
    QML_FOREIGN(BakeController)
    QML_NAMED_ELEMENT(BakeController)
    QML_UNCREATABLE("Use EditorState.bakes")
};

struct BlendPreviewControllerQml
{
    Q_GADGET
    QML_FOREIGN(BlendPreviewController)
    QML_NAMED_ELEMENT(BlendPreviewController)
    QML_UNCREATABLE("Use EditorState.blendPreview")
};

struct CaptureControllerQml
{
    Q_GADGET
    QML_FOREIGN(CaptureController)
    QML_NAMED_ELEMENT(CaptureController)
    QML_UNCREATABLE("Use EditorState.capture")
};

struct CloudProvidersQml
{
    Q_GADGET
    QML_FOREIGN(CloudProviders)
    QML_NAMED_ELEMENT(CloudProviders)
    QML_UNCREATABLE("Use EditorState.cloudProviders")
};

struct ColorControllerQml
{
    Q_GADGET
    QML_FOREIGN(ColorController)
    QML_NAMED_ELEMENT(ColorController)
    QML_UNCREATABLE("Use EditorState.color")
};

struct CommandBarControllerQml
{
    Q_GADGET
    QML_FOREIGN(CommandBarController)
    QML_NAMED_ELEMENT(CommandBarController)
    QML_UNCREATABLE("Use EditorState.commandBar")
};

struct ControlSurfaceManagerQml
{
    Q_GADGET
    QML_FOREIGN(drift::ControlSurfaceManager)
    QML_NAMED_ELEMENT(ControlSurfaceManager)
    QML_UNCREATABLE("Use EditorState.surfaces")
};

struct CurveEditorControllerQml
{
    Q_GADGET
    QML_FOREIGN(CurveEditorController)
    QML_NAMED_ELEMENT(CurveEditorController)
    QML_UNCREATABLE("Use EditorState.curves")
};

struct DenoiseControllerQml
{
    Q_GADGET
    QML_FOREIGN(DenoiseController)
    QML_NAMED_ELEMENT(DenoiseController)
    QML_UNCREATABLE("Use EditorState.denoise")
};

struct DepthControllerQml
{
    Q_GADGET
    QML_FOREIGN(DepthController)
    QML_NAMED_ELEMENT(DepthController)
    QML_UNCREATABLE("Use EditorState.depth")
};

struct FaceTrackingControllerQml
{
    Q_GADGET
    QML_FOREIGN(FaceTrackingController)
    QML_NAMED_ELEMENT(FaceTrackingController)
    QML_UNCREATABLE("Use EditorState.faces")
};

struct InterchangeControllerQml
{
    Q_GADGET
    QML_FOREIGN(InterchangeController)
    QML_NAMED_ELEMENT(InterchangeController)
    QML_UNCREATABLE("Use EditorState.interchange")
};

struct KeyframeControllerQml
{
    Q_GADGET
    QML_FOREIGN(KeyframeController)
    QML_NAMED_ELEMENT(KeyframeController)
    QML_UNCREATABLE("Use EditorState.keyframes")
};

struct KeymapQml
{
    Q_GADGET
    QML_FOREIGN(drift::Keymap)
    QML_NAMED_ELEMENT(Keymap)
    QML_UNCREATABLE("Use EditorState.keymap")
};

struct MaskEditSessionQml
{
    Q_GADGET
    QML_FOREIGN(MaskEditSession)
    QML_NAMED_ELEMENT(MaskEditSession)
    QML_UNCREATABLE("Use EditorState.masking.editSession")
};

struct MaskStackModelQml
{
    Q_GADGET
    QML_FOREIGN(MaskStackModel)
    QML_NAMED_ELEMENT(MaskStackModel)
    QML_UNCREATABLE("Use EditorState.masking.stackModel")
};

struct MaskingControllerQml
{
    Q_GADGET
    QML_FOREIGN(MaskingController)
    QML_NAMED_ELEMENT(MaskingController)
    QML_UNCREATABLE("Use EditorState.masking")
};

struct McpControllerQml
{
    Q_GADGET
    QML_FOREIGN(McpController)
    QML_NAMED_ELEMENT(McpController)
    QML_UNCREATABLE("Use EditorState.mcp")
};

struct MediaBinControllerQml
{
    Q_GADGET
    QML_FOREIGN(MediaBinController)
    QML_NAMED_ELEMENT(MediaBinController)
    QML_UNCREATABLE("Use EditorState.bin")
};

struct Outliner3dModelQml
{
    Q_GADGET
    QML_FOREIGN(Outliner3dModel)
    QML_NAMED_ELEMENT(Outliner3dModel)
    QML_UNCREATABLE("Use EditorState.preview.outliner")
};

struct PathEditSessionQml
{
    Q_GADGET
    QML_FOREIGN(PathEditSession)
    QML_NAMED_ELEMENT(PathEditSession)
    QML_UNCREATABLE("Use EditorState.masking.pathEdit")
};

struct PlaybackEngineQml
{
    Q_GADGET
    QML_FOREIGN(PlaybackEngine)
    QML_NAMED_ELEMENT(PlaybackEngine)
    QML_UNCREATABLE("Use EditorState.playback")
};

struct PlaybackStatsQml
{
    Q_GADGET
    QML_FOREIGN(PlaybackStats)
    QML_NAMED_ELEMENT(PlaybackStats)
    QML_UNCREATABLE("Use EditorState.playback.stats")
};

struct PreferencesControllerQml
{
    Q_GADGET
    QML_FOREIGN(PreferencesController)
    QML_NAMED_ELEMENT(PreferencesController)
    QML_UNCREATABLE("Use EditorState.preferences")
};

struct StorageControllerQml
{
    Q_GADGET
    QML_FOREIGN(StorageController)
    QML_NAMED_ELEMENT(StorageController)
    QML_UNCREATABLE("Use EditorState.storage")
};

struct PreviewControllerQml
{
    Q_GADGET
    QML_FOREIGN(PreviewController)
    QML_NAMED_ELEMENT(PreviewController)
    QML_UNCREATABLE("Use EditorState.preview")
};

struct ProjectFileControllerQml
{
    Q_GADGET
    QML_FOREIGN(ProjectFileController)
    QML_NAMED_ELEMENT(ProjectFileController)
    QML_UNCREATABLE("Use EditorState.projectFile")
};

struct ProjectFolderControllerQml
{
    Q_GADGET
    QML_FOREIGN(ProjectFolderController)
    QML_NAMED_ELEMENT(ProjectFolderController)
    QML_UNCREATABLE("Use EditorState.projectFile.folder")
};

struct RestoreControllerQml
{
    Q_GADGET
    QML_FOREIGN(RestoreController)
    QML_NAMED_ELEMENT(RestoreController)
    QML_UNCREATABLE("Use EditorState.restore")
};

struct SceneDetectControllerQml
{
    Q_GADGET
    QML_FOREIGN(SceneDetectController)
    QML_NAMED_ELEMENT(SceneDetectController)
    QML_UNCREATABLE("Use EditorState.scenes")
};

struct ScopesControllerQml
{
    Q_GADGET
    QML_FOREIGN(ScopesController)
    QML_NAMED_ELEMENT(ScopesController)
    QML_UNCREATABLE("Use EditorState.color.scopes")
};

struct SegmentationControllerQml
{
    Q_GADGET
    QML_FOREIGN(SegmentationController)
    QML_NAMED_ELEMENT(SegmentationController)
    QML_UNCREATABLE("Use EditorState.segmentation")
};

struct MediaRepairControllerQml
{
    Q_GADGET
    QML_FOREIGN(MediaRepairController)
    QML_NAMED_ELEMENT(MediaRepairController)
    QML_UNCREATABLE("Use EditorState.mediaRepair")
};

struct MediaRepairFileModelQml
{
    Q_GADGET
    QML_FOREIGN(MediaRepairFileModel)
    QML_NAMED_ELEMENT(MediaRepairFileModel)
    QML_UNCREATABLE("Use EditorState.mediaRepair.files")
};

struct SourceLabControllerQml
{
    Q_GADGET
    QML_FOREIGN(SourceLabController)
    QML_NAMED_ELEMENT(SourceLabController)
    QML_UNCREATABLE("Use EditorState.sourceLab")
};

struct SpeedCurveControllerQml
{
    Q_GADGET
    QML_FOREIGN(SpeedCurveController)
    QML_NAMED_ELEMENT(SpeedCurveController)
    QML_UNCREATABLE("Use EditorState.speedCurve")
};

struct StabilizeControllerQml
{
    Q_GADGET
    QML_FOREIGN(StabilizeController)
    QML_NAMED_ELEMENT(StabilizeController)
    QML_UNCREATABLE("Use EditorState.stabilize")
};

struct SubtitleControllerQml
{
    Q_GADGET
    QML_FOREIGN(SubtitleController)
    QML_NAMED_ELEMENT(SubtitleController)
    QML_UNCREATABLE("Use EditorState.subtitles")
};

struct TeleprompterControllerQml
{
    Q_GADGET
    QML_FOREIGN(TeleprompterController)
    QML_NAMED_ELEMENT(TeleprompterController)
    QML_UNCREATABLE("Use EditorState.teleprompter")
};

struct TrackerListModelQml
{
    Q_GADGET
    QML_FOREIGN(TrackerListModel)
    QML_NAMED_ELEMENT(TrackerListModel)
    QML_UNCREATABLE("Use EditorState.tracking.trackerList")
};

struct TrackingControllerQml
{
    Q_GADGET
    QML_FOREIGN(TrackingController)
    QML_NAMED_ELEMENT(TrackingController)
    QML_UNCREATABLE("Use EditorState.tracking")
};

struct TtsControllerQml
{
    Q_GADGET
    QML_FOREIGN(TtsController)
    QML_NAMED_ELEMENT(TtsController)
    QML_UNCREATABLE("Use EditorState.tts")
};

struct VoiceLibraryQml
{
    Q_GADGET
    QML_FOREIGN(VoiceLibrary)
    QML_NAMED_ELEMENT(VoiceLibrary)
    QML_UNCREATABLE("Use EditorState.voices")
};

} // namespace qmlforeign
