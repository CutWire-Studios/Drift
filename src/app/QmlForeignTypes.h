#pragma once

#include <QJSEngine>
#include <QQmlEngine>
#include <QtQml/qqmlregistration.h>

#include "app/bin/AssetKindFilterModel.h"
#include "app/bin/AssetLibrary.h"
#include "app/bin/BinFolderListModel.h"
#include "app/crash/CrashReporter.h"
#include "app/editor/EditorState.h"
#include "app/editor/LayoutStore.h"
#include "app/editor/SearchIndex.h"
#include "app/editor/WorkspaceStore.h"
#include "app/editor/sessions/KeyframeCurvesModel.h"
#include "app/editor/sessions/KeyframeInteraction.h"
#include "app/editor/sessions/KeyframeRowsModel.h"
#include "app/editor/sessions/KeyframeSelection.h"
#include "app/editor/sessions/KeyframeTimeView.h"
#include "app/forge/AudioForgeController.h"
#include "app/forge/ForgeController.h"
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
#include "app/surfaces/SurfaceHub.h"
#include "ui/manip/CurveGraphModel.h"
#include "ui/manip/DragSession.h"
#include "ui/manip/ManipModifiers.h"
#include "ui/manip/ManipQml.h"
#include "ui/manip/StrokeSmoother.h"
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

} // namespace qmlforeign
