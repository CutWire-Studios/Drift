# qt_standard_project_setup points Windows executables at the top build dir, which would share
# drift's staged effects/ — core-only in packaged builds — and the tests need the full set.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

qt_add_executable(tst_mediaprobe tst_mediaprobe.cpp)
target_link_libraries(tst_mediaprobe PRIVATE Qt6::Test driftengine)
add_test(NAME MediaProbe COMMAND tst_mediaprobe)

qt_add_executable(tst_interchange_vegas tst_interchange_vegas.cpp)
target_include_directories(tst_interchange_vegas PRIVATE ../src)
target_link_libraries(tst_interchange_vegas PRIVATE Qt6::Test driftcore driftengine)
target_compile_definitions(tst_interchange_vegas PRIVATE DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME InterchangeVegas COMMAND tst_interchange_vegas)

qt_add_executable(tst_ffmpegabi tst_ffmpegabi.cpp)
target_link_libraries(tst_ffmpegabi PRIVATE Qt6::Test Qt6::Multimedia FFmpeg::FFmpeg)
if(WIN32)
    target_link_libraries(tst_ffmpegabi PRIVATE psapi)
endif()
add_test(NAME FFmpegAbi COMMAND tst_ffmpegabi)

qt_add_executable(tst_core tst_core.cpp)
target_include_directories(tst_core PRIVATE ../src)
target_link_libraries(tst_core PRIVATE Qt6::Test driftcore driftengine)
target_compile_definitions(tst_core PRIVATE DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME Core COMMAND tst_core)

qt_add_executable(tst_keyframeview
    tst_keyframeview.cpp
    ../src/app/editor/sessions/KeyframeCurves.cpp
    ../src/app/editor/sessions/KeyframeInteraction.cpp
    ../src/app/editor/sessions/KeyframeRows.cpp
    ../src/app/editor/sessions/KeyframeSelection.cpp
    ../src/app/editor/sessions/KeyframeTimeView.cpp
    ../src/app/editor/sessions/KeyframePointView.h
    ../src/app/editor/sessions/KeyframeViews.h
    ../src/ui/manip/DragSession.cpp)
target_include_directories(tst_keyframeview PRIVATE ../src)
target_link_libraries(tst_keyframeview PRIVATE Qt6::Test Qt6::Core driftcore)
add_test(NAME KeyframeView COMMAND tst_keyframeview)

qt_add_executable(tst_polylinedraft
    tst_polylinedraft.cpp
    ../src/app/editor/sessions/PolylineDraft.cpp)
target_include_directories(tst_polylinedraft PRIVATE ../src)
target_link_libraries(tst_polylinedraft PRIVATE Qt6::Test Qt6::Core)
add_test(NAME PolylineDraft COMMAND tst_polylinedraft)

qt_add_executable(tst_timelinewheel tst_timelinewheel.cpp)
target_compile_definitions(tst_timelinewheel PRIVATE
    "DRIFT_TIMELINE_WHEEL_JS=\"${CMAKE_SOURCE_DIR}/src/qml/components/timeline/TimelineWheel.js\"")
target_link_libraries(tst_timelinewheel PRIVATE Qt6::Test Qt6::Qml)
add_test(NAME TimelineWheel COMMAND tst_timelinewheel)

# ToastInputShield.qml (#574) on its own: it imports only QtQuick, so it needs no Drift module.
qt_add_executable(tst_toastinput tst_toastinput.cpp)
target_compile_definitions(tst_toastinput PRIVATE
    "DRIFT_TOAST_INPUT_SHIELD_QML=\"${CMAKE_SOURCE_DIR}/src/qml/components/shell/ToastInputShield.qml\"")
target_link_libraries(tst_toastinput PRIVATE Qt6::Test Qt6::Gui Qt6::Qml Qt6::Quick)
add_test(NAME ToastInput COMMAND tst_toastinput)
set_tests_properties(ToastInput PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_maskselect
    tst_maskselect.cpp
    ../src/app/editor/sessions/MaskSelection.cpp)
target_include_directories(tst_maskselect PRIVATE ../src)
target_link_libraries(tst_maskselect PRIVATE Qt6::Test Qt6::Core Qt6::Gui)
add_test(NAME MaskSelect COMMAND tst_maskselect)

qt_add_executable(tst_autozoom tst_autozoom.cpp)
target_include_directories(tst_autozoom PRIVATE ../src)
target_link_libraries(tst_autozoom PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftcore)
add_test(NAME AutoZoom COMMAND tst_autozoom)

qt_add_executable(tst_capturewriter tst_capturewriter.cpp)
target_include_directories(tst_capturewriter PRIVATE ../src)
target_link_libraries(tst_capturewriter PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftengine driftcore FFmpeg::FFmpeg)
add_test(NAME CaptureWriter COMMAND tst_capturewriter)

qt_add_executable(tst_capturerequest tst_capturerequest.cpp)
target_include_directories(tst_capturerequest PRIVATE ../src)
target_link_libraries(tst_capturerequest PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftengine driftcore)
add_test(NAME CaptureRequest COMMAND tst_capturerequest)

qt_add_executable(tst_recordinglocation tst_recordinglocation.cpp)
target_include_directories(tst_recordinglocation PRIVATE ../src)
target_link_libraries(tst_recordinglocation PRIVATE Qt6::Test Qt6::Core driftengine driftcore)
add_test(NAME RecordingLocation COMMAND tst_recordinglocation)

qt_add_executable(tst_stemmask tst_stemmask.cpp)
target_include_directories(tst_stemmask PRIVATE ../src)
target_link_libraries(tst_stemmask PRIVATE Qt6::Test Qt6::Core driftengine driftcore)
add_test(NAME StemMask COMMAND tst_stemmask)

qt_add_executable(tst_stft tst_stft.cpp)
target_include_directories(tst_stft PRIVATE ../src)
target_link_libraries(tst_stft PRIVATE Qt6::Test Qt6::Core driftengine driftcore)
add_test(NAME Stft COMMAND tst_stft)

qt_add_executable(tst_facemask tst_facemask.cpp)
target_include_directories(tst_facemask PRIVATE ../src)
target_link_libraries(tst_facemask PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftengine driftcore)
add_test(NAME FaceMask COMMAND tst_facemask)

qt_add_executable(tst_trackeroverlay tst_trackeroverlay.cpp)
target_include_directories(tst_trackeroverlay PRIVATE ../src)
target_link_libraries(tst_trackeroverlay PRIVATE Qt6::Test Qt6::Core Qt6::Gui)
add_test(NAME TrackerOverlay COMMAND tst_trackeroverlay)

qt_add_executable(tst_audioducking tst_audioducking.cpp)
target_include_directories(tst_audioducking PRIVATE ../src)
target_link_libraries(tst_audioducking PRIVATE Qt6::Test Qt6::Core driftengine driftcore)
add_test(NAME AudioDucking COMMAND tst_audioducking)

qt_add_executable(tst_beatsync tst_beatsync.cpp)
target_include_directories(tst_beatsync PRIVATE ../src)
target_link_libraries(tst_beatsync PRIVATE Qt6::Test Qt6::Core driftengine driftcore)
add_test(NAME BeatSync COMMAND tst_beatsync)

qt_add_executable(tst_input
    tst_input.cpp
    ../src/app/platform/Gamepad.h
    ../src/app/platform/Gamepad.cpp
    ../src/app/editor/keymap/Keymap.h
    ../src/app/editor/keymap/Keymap.cpp
    ../src/app/editor/keymap/KeymapCatalog.h
    ../src/app/editor/keymap/KeymapCatalog.cpp
    ../src/app/editor/keymap/KeymapPresets.h
    ../src/app/editor/sessions/KeyframePointView.h
    ../src/app/editor/sessions/KeyframeViews.h
    ../src/app/editor/keymap/KeymapPresets.cpp)
target_include_directories(tst_input PRIVATE ../src)
target_link_libraries(tst_input PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftcore)
add_test(NAME Input COMMAND tst_input)

qt_add_executable(tst_titletemplates tst_titletemplates.cpp)
target_include_directories(tst_titletemplates PRIVATE ../src)
target_link_libraries(tst_titletemplates PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftcore)
add_test(NAME TitleTemplates COMMAND tst_titletemplates)

qt_add_executable(tst_curveedit
    tst_curveedit.cpp
    ../src/ui/color/CurveEdit.cpp)
target_include_directories(tst_curveedit PRIVATE ../src)
target_link_libraries(tst_curveedit PRIVATE Qt6::Test Qt6::Core driftengine)
add_test(NAME CurveEdit COMMAND tst_curveedit)

qt_add_executable(tst_manip
    tst_manip.cpp
    ../src/ui/manip/ManipModifiers.h
    ../src/ui/manip/SnapService.cpp
    ../src/ui/manip/DragSession.cpp
    ../src/ui/manip/PathEditCore.cpp
    ../src/ui/manip/StrokeSmoother.cpp
    ../src/ui/manip/CurveGraphModel.cpp
    ../src/ui/manip/ClipFrameMapper.cpp)
target_include_directories(tst_manip PRIVATE ../src)
target_link_libraries(tst_manip PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftengine driftcore)
add_test(NAME Manip COMMAND tst_manip)

qt_add_executable(tst_colorwheel tst_colorwheel.cpp)
target_include_directories(tst_colorwheel PRIVATE ../src)
target_link_libraries(tst_colorwheel PRIVATE Qt6::Test Qt6::Core Qt6::Gui)
add_test(NAME ColorWheel COMMAND tst_colorwheel)

qt_add_executable(tst_pdfsource tst_pdfsource.cpp)
target_include_directories(tst_pdfsource PRIVATE ../src)
target_link_libraries(tst_pdfsource PRIVATE Qt6::Test driftcore)
add_test(NAME PdfSource COMMAND tst_pdfsource)

qt_add_executable(tst_editorstate
    tst_editorstate.cpp
    # Compiled here rather than in driftapp: they read the DRIFT_VERSION/endpoint defines, which
    # the app sets to release values and this test pins to its own, or they carry QML_ELEMENT.
    ../src/app/online/addons/AddonManager.cpp
    ../src/app/mcp/protocol/McpProtocol.cpp
    ../src/ui/theme/ThemeManager.cpp
    ${DRIFT_THEME_TOKEN_SOURCES}
    ../src/app/online/marketplace/MarketSourceBrowser.cpp
    ../src/app/online/marketplace/MarketTransport.cpp
    ../src/app/online/market/MarketIdentity.cpp
)
target_include_directories(tst_editorstate PRIVATE ../src)
# driftapp holds the multicam provider too, not just the store: the id QML addresses a tile by is
# parsed there. Costs a Qt6::Quick link, but needs no QML engine — requestImage is called directly.
target_link_libraries(tst_editorstate PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network driftapp driftcore driftengine)
target_compile_definitions(tst_editorstate PRIVATE
    DRIFT_TEST_ANIMATIONS_DIR="${CMAKE_SOURCE_DIR}/animations"
    DRIFT_TEST_DENOISE_MODEL_DIR="${CMAKE_SOURCE_DIR}/models/deepfilternet3"
    DRIFT_VERSION="${PROJECT_VERSION}")
if(DRIFT_WITH_SKIA)
    target_compile_definitions(tst_editorstate PRIVATE DRIFT_WITH_SKIA)
endif()
add_test(NAME EditorState COMMAND tst_editorstate)
drift_copy_effects(tst_editorstate)
drift_copy_audio_effects(tst_editorstate)
drift_copy_transitions(tst_editorstate)

qt_add_executable(tst_playback
    tst_playback.cpp
    ../src/playback/PlaybackClock.cpp
    ../src/playback/AudioOutputChannel.cpp
)
target_include_directories(tst_playback PRIVATE ../src)
target_link_libraries(tst_playback PRIVATE Qt6::Test Qt6::Multimedia driftcore)
add_test(NAME Playback COMMAND tst_playback)

qt_add_executable(tst_layoutstore tst_layoutstore.cpp ../src/app/editor/LayoutStore.cpp)
target_include_directories(tst_layoutstore PRIVATE ../src)
# Qt6::Gui for QScreen: restoring a window means checking it against the displays
# that are actually attached now.
target_link_libraries(tst_layoutstore PRIVATE Qt6::Test Qt6::Gui)
add_test(NAME LayoutStore COMMAND tst_layoutstore)
# Screen-dependent assertions, and saveWindowState deliberately drops the window
# position under Wayland (the compositor owns it there). Pin the platform so the
# test means the same thing on a dev machine as it does headless in CI.
set_tests_properties(LayoutStore PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_updateasset tst_updateasset.cpp ../src/app/online/updates/UpdateAsset.cpp)
target_include_directories(tst_updateasset PRIVATE ../src)
target_link_libraries(tst_updateasset PRIVATE Qt6::Test)
add_test(NAME UpdateAsset COMMAND tst_updateasset)

qt_add_executable(tst_uifont tst_uifont.cpp)
target_link_libraries(tst_uifont PRIVATE Qt6::Test Qt6::Gui)
target_compile_definitions(tst_uifont PRIVATE
    DRIFT_TEST_UI_FONT_DIR="${CMAKE_SOURCE_DIR}/resources/fonts")
add_test(NAME UiFont COMMAND tst_uifont)
# Font matching only, no window: offscreen keeps the result the same on a dev machine as in CI.
set_tests_properties(UiFont PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_addonpackage tst_addonpackage.cpp)
target_include_directories(tst_addonpackage PRIVATE ../src)
target_link_libraries(tst_addonpackage PRIVATE Qt6::Test driftengine)
target_compile_definitions(tst_addonpackage PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME AddonPackage COMMAND tst_addonpackage)

qt_add_executable(tst_addoncatalog
    tst_addoncatalog.cpp
    ../src/app/online/addons/AddonCatalog.cpp
)
target_include_directories(tst_addoncatalog PRIVATE ../src)
target_link_libraries(tst_addoncatalog PRIVATE Qt6::Test Qt6::Core)
add_test(NAME AddonCatalog COMMAND tst_addoncatalog)

qt_add_executable(tst_marketidentity
    tst_marketidentity.cpp
    ../src/app/online/market/MarketIdentity.cpp
)
target_include_directories(tst_marketidentity PRIVATE ../src)
target_link_libraries(tst_marketidentity PRIVATE Qt6::Test Qt6::Core)
target_compile_definitions(tst_marketidentity PRIVATE
    DRIFT_MARKET_API_URL=""
    # Valid hex on purpose: it is the shape that used to be silently decoded.
    DRIFT_MARKET_CLIENT_KEY="0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
    DRIFT_VERSION="0")
add_test(NAME MarketIdentity COMMAND tst_marketidentity)

qt_add_executable(tst_marketplace
    tst_marketplace.cpp
    ../src/app/online/market/MarketIdentity.cpp
    ../src/app/online/marketplace/MarketTransport.cpp
    ../src/app/online/marketplace/MarketplaceManifest.cpp
    ../src/app/online/marketplace/MarketItem.cpp
    ../src/app/qmldata/KeyValueEntry.h
    ../src/app/online/marketplace/MarketSourceBrowser.cpp
    ../src/app/online/marketplace/MarketInstall.cpp
    ../src/app/online/marketplace/StockInstaller.cpp
    ../src/app/online/marketplace/CommunityInstaller.cpp
    ../src/app/online/marketplace/MarketInstallRouter.cpp
    ../src/app/online/assets/DriftAssetStore.cpp
    ../src/app/online/assets/SfxLibrary.cpp
    ../src/app/online/downloads/DownloadCenter.cpp
)
target_include_directories(tst_marketplace PRIVATE ../src)
target_link_libraries(tst_marketplace PRIVATE Qt6::Test Qt6::Core Qt6::Network Qt6::Qml)
target_compile_definitions(tst_marketplace PRIVATE
    DRIFT_MARKET_API_URL=""
    DRIFT_MARKET_CLIENT_KEY="0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
    DRIFT_VERSION="0")
qt_add_resources(tst_marketplace "marketplace_default"
    PREFIX "/"
    BASE ../resources
    FILES ../resources/marketplace/default-manifest.json
)
add_test(NAME Marketplace COMMAND tst_marketplace)

qt_add_executable(tst_downloads
    tst_downloads.cpp
    ../src/app/online/downloads/DownloadCenter.cpp
)
target_include_directories(tst_downloads PRIVATE ../src)
target_link_libraries(tst_downloads PRIVATE Qt6::Test Qt6::Core)
add_test(NAME Downloads COMMAND tst_downloads)

qt_add_executable(tst_projectbundle tst_projectbundle.cpp)
target_include_directories(tst_projectbundle PRIVATE ../src)
# zstd directly: the test forges a manifest to exercise the format version gate.
target_link_libraries(tst_projectbundle PRIVATE Qt6::Test driftengine ${DRIFT_ZSTD_TARGET})
add_test(NAME ProjectBundle COMMAND tst_projectbundle)

qt_add_executable(tst_engine
    tst_engine.cpp
    # Diagnostics live in the playback layer but are engine-shaped: a collector plus a
    # plain-text rendering, exactly like DebugReport, and tested alongside it.
    ../src/playback/stats/PlaybackStats.cpp
    ../src/playback/stats/PlaybackDiagnostics.cpp
)
target_include_directories(tst_engine PRIVATE ../src)
target_link_libraries(tst_engine PRIVATE Qt6::Test Qt6::Gui Qt6::OpenGL driftengine driftcore)
target_compile_definitions(tst_engine PRIVATE
    DRIFT_TEST_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/effects"
    # Beauty / makeup packages live in the effects.core addon (drift-addons staging), not the
    # bundled VideoEd/effects tree. Optional so a checkout without the sibling repo still builds.
    DRIFT_TEST_ADDON_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/../drift-addons/staging/effects-core/effects"
    DRIFT_TEST_TRENDING_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/../drift-addons/staging/effects-trending/effects"
    DRIFT_TEST_TRANSITIONS_DIR="${CMAKE_SOURCE_DIR}/transitions"
    DRIFT_TEST_ANIMATIONS_DIR="${CMAKE_SOURCE_DIR}/animations"
    DRIFT_TEST_FONTS_DIR="${CMAKE_SOURCE_DIR}/fonts"
    DRIFT_TEST_EMOJI_FONT_DIR="${CMAKE_SOURCE_DIR}/emoji-fonts"
    DRIFT_TEST_AUDIO_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/audio-effects"
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    # Not committed (models/ is gitignored). The denoise tests skip when it is absent so a
    # checkout without the model still passes.
    DRIFT_TEST_DENOISE_MODEL_DIR="${CMAKE_SOURCE_DIR}/models/deepfilternet3"
    # Staged by drift-addons/recipes/fetch-*.py; the model tests skip when absent.
    DRIFT_TEST_VAD_MODEL_DIR="${CMAKE_SOURCE_DIR}/../drift-addons/staging/silero-vad/models/silero-vad"
)
if(DRIFT_WITH_SKIA)
    target_compile_definitions(tst_engine PRIVATE DRIFT_WITH_SKIA)
endif()
add_test(NAME Engine COMMAND tst_engine)
drift_copy_effects(tst_engine)
drift_copy_transitions(tst_engine)

qt_add_executable(tst_effectshaders tst_effectshaders.cpp)
target_include_directories(tst_effectshaders PRIVATE ../src)
target_link_libraries(tst_effectshaders PRIVATE Qt6::Test Qt6::Gui Qt6::OpenGL driftengine driftcore)
target_compile_definitions(tst_effectshaders PRIVATE
    DRIFT_TEST_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/effects"
    DRIFT_TEST_TRANSITIONS_DIR="${CMAKE_SOURCE_DIR}/transitions")
add_test(NAME EffectShaders COMMAND tst_effectshaders)

if(DRIFT_WITH_SKIA)
    qt_add_executable(tst_skia tst_skia.cpp)
    target_include_directories(tst_skia PRIVATE ../src)
    # Skia::Skia directly: the test's painters draw with SkCanvas themselves.
    target_link_libraries(tst_skia PRIVATE Qt6::Test Qt6::Gui Qt6::OpenGL driftengine Skia::Skia)
    target_compile_definitions(tst_skia PRIVATE
        DRIFT_TEST_FONTS_DIR="${CMAKE_SOURCE_DIR}/fonts"
        DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
        DRIFT_TEST_EMOJI_FONT_DIR="${CMAKE_SOURCE_DIR}/emoji-fonts")
    add_test(NAME Skia COMMAND tst_skia)

    qt_add_executable(tst_vector tst_vector.cpp)
    target_include_directories(tst_vector PRIVATE ../src)
    target_link_libraries(tst_vector PRIVATE Qt6::Test Qt6::Gui Qt6::OpenGL driftengine driftcore)
    target_compile_definitions(tst_vector PRIVATE DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
    add_test(NAME Vector COMMAND tst_vector)
endif()

qt_add_executable(tst_mcp
    tst_mcp.cpp
    ../src/app/mcp/protocol/McpSession.cpp
    ../src/app/platform/RunningInstances.cpp
    ../src/app/platform/ProcessMemory.cpp
    ../src/app/mcp/tools/McpCatalog.cpp
    ../src/app/mcp/protocol/McpProtocol.cpp
    ../src/app/mcp/transport/McpHttp.cpp
    ../src/ui/imageproviders/segment/SegmentImageStore.cpp
    ../src/playback/preview/ClipPreviewImageStore.cpp
    ../src/ui/imageproviders/slipframe/SlipFrameUrl.cpp
    ../src/ui/imageproviders/multicam/MulticamImageStore.cpp
    ../src/app/editor/AppController.cpp
    ../src/app/editor/GuideViews.h
    ../src/app/editor/EffectCatalogViews.h
    ../src/app/editor/EffectViews.h
    ../src/app/editor/TimelineViews.h
    ../src/app/mcp/GadgetJson.cpp
    ../src/app/surfaces/EditorSurfaceTargets.cpp
    ../src/app/editor/appcontroller/AppControllerClipModel.cpp
    ../src/app/editor/appcontroller/AppControllerInternal.cpp
    ../src/app/editor/appcontroller/AppControllerTimeline.cpp
    ../src/app/editor/appcontroller/AppControllerSubtitleMulticam.cpp
    ../src/app/editor/appcontroller/AppControllerAdjustments.cpp
    ../src/app/editor/appcontroller/AppControllerClipProps.cpp
    ../src/app/editor/appcontroller/AppControllerComposite.cpp
    ../src/app/editor/appcontroller/AppControllerVector.cpp
    ../src/app/editor/appcontroller/AppControllerShapeEdit.cpp
    ../src/app/editor/appcontroller/AppControllerKeyframes.cpp
    ../src/app/editor/appcontroller/AppControllerEffects.cpp
    ../src/app/editor/appcontroller/AppControllerTracks.cpp
    ../src/app/editor/appcontroller/AppControllerTitleTemplates.cpp
    ../src/app/editor/TextCatalogViews.h
    ../src/app/editor/TextStyleViews.h
    ../src/app/editor/keymap/Keymap.h
    ../src/app/editor/keymap/Keymap.cpp
    ../src/app/editor/keymap/KeymapCatalog.h
    ../src/app/editor/keymap/KeymapCatalog.cpp
    ../src/app/editor/keymap/KeymapPresets.h
    ../src/app/editor/keymap/KeymapPresets.cpp
    ../src/app/editor/appcontroller/AppControllerProject.cpp
    ../src/app/editor/appcontroller/AppControllerTextLayers.cpp
    ../src/app/mcp/McpController.cpp
    ../src/app/mcp/AgentImageLog.cpp
    ../src/app/editor/PreferencesController.cpp
    ../src/app/GraphicsApiChoice.cpp
    ../src/app/editor/InterchangeController.cpp
    ../src/app/editor/ProjectFileController.cpp
    ../src/app/editor/ProjectFolderController.cpp
    ../src/app/bin/AssetPreviewController.cpp
    ../src/app/editor/sessions/SpeedCurveController.cpp
    ../src/app/editor/sessions/CurveEditorController.cpp
    ../src/app/editor/sessions/KeyframeController.cpp
    ../src/app/editor/sessions/KeyframeCurves.cpp
    ../src/app/editor/sessions/KeyframeCurvesModel.cpp
    ../src/app/editor/sessions/KeyframeRows.cpp
    ../src/app/editor/sessions/KeyframeRowsModel.cpp
    ../src/app/editor/sessions/KeyframeSelection.cpp
    ../src/app/editor/sessions/KeyframeTimeView.cpp
    ../src/app/editor/sessions/MaskEditSession.cpp
    ../src/app/editor/sessions/PathEditSession.cpp
    ../src/app/editor/sessions/MaskStackModel.cpp
    ../src/app/editor/sessions/MaskSelection.cpp
    ../src/app/editor/sessions/MaskingController.cpp
    ../src/app/editor/sessions/SubtitleController.cpp
    ../src/app/editor/sessions/CaptionStyleController.cpp
    ../src/app/editor/sessions/TeleprompterController.cpp
    ../src/app/editor/sessions/SubtitleCueModel.cpp
    ../src/app/editor/sessions/SubtitleCueFilterModel.cpp
    ../src/app/jobs/vision/SegmentationController.cpp
    ../src/app/jobs/vision/SceneDetectController.cpp
    ../src/app/jobs/vision/DepthController.cpp
    ../src/app/jobs/render/BakeController.cpp
    ../src/app/jobs/render/BakeFingerprint.cpp
    ../src/app/jobs/audio/DenoiseController.cpp
    ../src/app/jobs/capture/CaptureController.cpp
    ../src/app/jobs/audio/AudioAlignController.cpp
    ../src/app/color/ColorController.cpp
    ../src/app/color/ScopesController.cpp
    ../src/app/color/LookThumbnailService.cpp
    ../src/app/editor/BlendPreviewController.cpp
    ../src/ui/imageproviders/color/ColorImageProvider.cpp
    ../src/app/jobs/vision/RestoreController.cpp
    ../src/app/jobs/vision/FaceTrackingController.cpp
    ../src/app/jobs/vision/StabilizeController.cpp
    ../src/app/commandbar/CommandBarController.cpp
    ../src/app/commandbar/CommandCatalog.cpp
    ../src/app/commandbar/CommandPrompt.cpp
    ../src/app/commandbar/CommandRetriever.cpp
    ../src/app/jobs/vision/TrackingController.cpp
    ../src/app/jobs/vision/TrackerListModel.cpp
    ../src/app/bin/MediaBinController.cpp
    ../src/app/bin/SourceLabController.cpp
    ../src/app/jobs/audio/TtsController.cpp
    ../src/app/jobs/audio/VoiceLibrary.cpp
    ../src/ui/preview/Outliner3dModel.cpp
    ../src/ui/preview/PreviewController.cpp
    ../src/ui/manip/SnapService.cpp
    ../src/ui/manip/DragSession.cpp
    ../src/ui/manip/PathEditCore.cpp
    ../src/app/online/addons/AddonCatalog.cpp
    ../src/app/online/addons/AddonManager.cpp
    ../src/app/jobs/JobRegistry.cpp
    ../src/app/online/CloudProviders.cpp
    ../src/app/bin/AssetLibrary.cpp
    ../src/app/bin/BinFolderListModel.cpp
    ../src/app/editor/TimelineClipsModel.cpp
    ../src/ui/timeline/ClipThumbnailStore.cpp
    ../src/ui/timeline/TimelineCursors.cpp
    ../src/playback/PlaybackEngine.cpp
    ../src/playback/PlaybackClock.cpp
    ../src/playback/AudioOutputChannel.cpp
    ../src/playback/preview/CompositorService.cpp
    ../src/playback/stats/PerfLog.cpp
    ../src/playback/stats/PlaybackStats.cpp
    ../src/playback/stats/PlaybackDiagnostics.cpp
    ../src/playback/preview/ClipPreviewPlayer.cpp
    ../src/app/mcp/tools/McpDispatcher.cpp
    ../src/app/mcp/tools/McpDispatcherExtended.cpp
    ../src/ui/theme/ThemeManager.cpp
    ${DRIFT_THEME_TOKEN_SOURCES}
    ../src/app/forge/PackageInstaller.cpp
    ../src/app/mcp/tools/McpEffectAuthoring.cpp
    ../src/app/mcp/tools/McpProceduralAuthoring.cpp
    ../src/app/mcp/tools/McpProjectFolder.cpp
    ../src/app/mcp/tools/McpWorkspace.cpp
    ../src/app/procedural/ProceduralAuthoringService.cpp
    ../src/app/mcp/protocol/McpValidate.cpp
    ../src/app/mcp/tools/McpMarket.cpp
    ../src/app/online/marketplace/MarketInstall.cpp
    ../src/app/online/marketplace/StockInstaller.cpp
    ../src/app/online/marketplace/MarketSourceBrowser.cpp
    ../src/app/online/marketplace/MarketplaceManifest.cpp
    ../src/app/online/marketplace/CommunityInstaller.cpp
    ../src/app/online/marketplace/MarketItem.cpp
    ../src/app/online/marketplace/MarketInstallRouter.cpp
    ../src/app/online/assets/SfxLibrary.cpp
    ../src/app/online/downloads/DownloadCenter.cpp
    ../src/app/online/marketplace/MarketTransport.cpp
    ../src/app/online/assets/DriftAssetStore.cpp
    ../src/app/online/market/MarketIdentity.cpp
    ../src/app/mcp/transport/McpServer.cpp
    ../src/app/mcp/transport/McpStdio.cpp
    ../src/app/mcp/transport/McpBridge.cpp
    ../src/app/mcp/transport/McpStdioServer.cpp
    ../src/app/editor/MaskView.h
    ../src/ui/preview/PreviewBox.h
    ../src/app/qmldata/EasingViews.h
    ../src/app/mcp/ToolLogEntry.h
    ../src/app/mcp/AudioResultViews.h
    ../src/app/jobs/vision/TrackingValues.h
    ../src/app/jobs/vision/SceneValues.h
    ../src/app/jobs/render/BakeValues.h
    ../src/app/jobs/audio/DuckValues.h
    ../src/app/editor/sessions/KeyframeViews.h
    ../src/app/editor/sessions/KeyframePointView.h
    ../src/app/editor/WaveformChannelPeaks.h
    ../src/app/editor/LoudnessOutcome.h
    ../src/app/editor/ExportGadgets.h
    ../src/app/editor/CameraState.h
    ../src/app/editor/AudioDeviceGadgets.h
    ../src/app/editor/AssetDropViews.h
    ../src/app/bin/MediaBinHealth.h
    ../src/app/bin/ImageSequenceView.h
    ../src/app/bin/AssetView.h
    ../src/app/editor/CatalogViews.h
    ../src/app/editor/GraphicClipViews.h
    ../src/app/editor/ClipRefView.h
    ../src/app/editor/ClipViews.h
)
target_include_directories(tst_mcp PRIVATE ../src)
target_link_libraries(tst_mcp PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Network Qt6::Multimedia Qt6::Concurrent driftcore driftengine driftsurfaces)
target_compile_definitions(tst_mcp PRIVATE DRIFT_VERSION="${PROJECT_VERSION}"
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
qt_add_resources(tst_mcp "procedural_docs"
    PREFIX "/docs"
    BASE "${CMAKE_SOURCE_DIR}/docs"
    FILES "${CMAKE_SOURCE_DIR}/docs/procedural.md" "${CMAKE_SOURCE_DIR}/docs/project-folder.md"
)
# lupdate parses a source it has no parser for as C++. The exclusion is compared against the
# source path as written, so the resource is named without "..".
set_property(TARGET tst_mcp APPEND PROPERTY QT_EXCLUDE_SOURCES_FROM_TRANSLATION
    "${CMAKE_SOURCE_DIR}/docs/procedural.md" "${CMAKE_SOURCE_DIR}/docs/project-folder.md")
add_test(NAME Mcp COMMAND tst_mcp)
drift_copy_effects(tst_mcp)
drift_copy_transitions(tst_mcp)

qt_add_executable(tst_gadgetjson tst_gadgetjson.cpp ../src/app/mcp/GadgetJson.cpp ../src/app/qmldata/KeyValueEntry.h)
target_include_directories(tst_gadgetjson PRIVATE ../src)
target_link_libraries(tst_gadgetjson PRIVATE Qt6::Test Qt6::Gui)
add_test(NAME GadgetJson COMMAND tst_gadgetjson)

# MCP JSON pinned byte for byte (tests/data/mcp-golden). Links driftapp like tst_editorstate, so
# every app controller (and the tst_mcp source list's dispatcher and MCP controller) is already in.
qt_add_executable(tst_mcp_golden
    tst_mcp_golden.cpp
    # Compiled here rather than in driftapp, as for tst_editorstate: they read the DRIFT_VERSION/
    # endpoint defines or carry QML_ELEMENT.
    ../src/app/online/addons/AddonManager.cpp
    ../src/app/mcp/protocol/McpProtocol.cpp
    ../src/ui/theme/ThemeManager.cpp
    ${DRIFT_THEME_TOKEN_SOURCES}
    ../src/app/online/marketplace/MarketSourceBrowser.cpp
    ../src/app/online/marketplace/MarketTransport.cpp
    ../src/app/online/market/MarketIdentity.cpp
)
target_include_directories(tst_mcp_golden PRIVATE ../src)
target_link_libraries(tst_mcp_golden PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network driftapp driftcore driftengine)
target_compile_definitions(tst_mcp_golden PRIVATE DRIFT_VERSION="${PROJECT_VERSION}"
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME McpGolden COMMAND tst_mcp_golden)
drift_copy_effects(tst_mcp_golden)
drift_copy_audio_effects(tst_mcp_golden)
drift_copy_transitions(tst_mcp_golden)

qt_add_executable(tst_thememanager
    tst_thememanager.cpp
    ../src/ui/theme/ThemeManager.cpp
    ${DRIFT_THEME_TOKEN_SOURCES}
    ../src/core/base/ZipArchive.cpp
    ../src/engine/platform/AndroidUri.cpp)
target_include_directories(tst_thememanager PRIVATE ../src)
target_compile_definitions(tst_thememanager PRIVATE
    "DRIFT_MAIN_CPP=\"${CMAKE_SOURCE_DIR}/src/app/main.cpp\""
)
target_link_libraries(tst_thememanager PRIVATE Qt6::Test Qt6::Qml Qt6::Quick ZLIB::ZLIB)
qt_add_resources(tst_thememanager "drift_themes"
    PREFIX "/themes"
    BASE "${CMAKE_SOURCE_DIR}/resources/themes"
    FILES
        "${CMAKE_SOURCE_DIR}/resources/themes/dark.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/light.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/graphite.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/frost.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/theme.schema.json"
)
add_test(NAME ThemeManager COMMAND tst_thememanager)
set_tests_properties(ThemeManager PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Runs lupdate and fails if i18n/*.ts would change — i.e. someone added qsTr/tr and
# did not run `cmake --build build --target update_translations`. Skipped where lupdate cannot
# parse QML: there the test would rewrite the checkout's catalogs without their QML strings
# before failing on the diff it caused itself (#167).
if(DRIFT_LUPDATE_HAS_QML)
    add_test(NAME Translations
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
            -DBINARY_DIR=${CMAKE_BINARY_DIR}
            -DCONFIG=$<CONFIG>
            -P ${CMAKE_SOURCE_DIR}/cmake/CheckTranslations.cmake
    )
else()
    message(STATUS "lupdate has no QML support; skipping the Translations test.")
endif()

set(_drift_windowbackdrop_platform)
foreach(_src ${DRIFT_BACKDROP_PLATFORM_SOURCES})
    list(APPEND _drift_windowbackdrop_platform "${CMAKE_SOURCE_DIR}/${_src}")
endforeach()
qt_add_executable(tst_windowbackdrop
    tst_windowbackdrop.cpp
    ../src/ui/theme/backdrop/WindowBackdrop.cpp
    ../src/ui/theme/ThemeManager.cpp
    ${DRIFT_THEME_TOKEN_SOURCES}
    ../src/core/base/ZipArchive.cpp
    ../src/engine/platform/AndroidUri.cpp
    ${_drift_windowbackdrop_platform}
)
target_include_directories(tst_windowbackdrop PRIVATE ../src)
target_compile_definitions(tst_windowbackdrop PRIVATE
    "DRIFT_MAIN_CPP=\"${CMAKE_SOURCE_DIR}/src/app/main.cpp\""
    ${DRIFT_BACKDROP_PLATFORM_DEFS}
)
target_link_libraries(tst_windowbackdrop PRIVATE Qt6::Test Qt6::Qml Qt6::Quick ZLIB::ZLIB ${DRIFT_BACKDROP_PLATFORM_LIBS})
qt_add_resources(tst_windowbackdrop "drift_themes"
    PREFIX "/themes"
    BASE "${CMAKE_SOURCE_DIR}/resources/themes"
    FILES
        "${CMAKE_SOURCE_DIR}/resources/themes/dark.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/light.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/graphite.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/frost.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/theme.schema.json"
)
add_test(NAME WindowBackdrop COMMAND tst_windowbackdrop)
set_tests_properties(WindowBackdrop PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_workspacestore tst_workspacestore.cpp ../src/app/editor/WorkspaceStore.cpp)
target_include_directories(tst_workspacestore PRIVATE ../src)
target_link_libraries(tst_workspacestore PRIVATE Qt6::Test Qt6::Core)
qt_add_resources(tst_workspacestore "workspace_presets"
    PREFIX "/workspaces"
    BASE ../resources/workspaces
    FILES
        ../resources/workspaces/edit.json
        ../resources/workspaces/edit-portrait.json
        ../resources/workspaces/source-lab.json
        ../resources/workspaces/audio.json
        ../resources/workspaces/record.json
        ../resources/workspaces/subtitles.json
        ../resources/workspaces/ai.json
        ../resources/workspaces/color.json
        ../resources/workspaces/keyframes.json
        ../resources/workspaces/masking-tracking.json
        ../resources/workspaces/3d.json
        ../resources/workspaces/procedural.json
)
add_test(NAME WorkspaceStore COMMAND tst_workspacestore)

find_program(DRIFT_QMLTESTRUNNER NAMES qmltestrunner
    HINTS "${QT_HOST_PATH}/bin" "${Qt6_DIR}/../../../bin")
if(DRIFT_QMLTESTRUNNER)
    add_test(NAME MarkerNameInput COMMAND "${DRIFT_QMLTESTRUNNER}"
        -input "${CMAKE_CURRENT_SOURCE_DIR}/qml/markers")
    set_tests_properties(MarkerNameInput PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# The catalog view headers are sources so moc generates the staticMetaObject of the gadgets
# SearchIndex reads from the editor's catalogs.
qt_add_executable(tst_searchindex tst_searchindex.cpp ../src/app/editor/SearchIndex.cpp ../src/app/mcp/GadgetJson.cpp
    ../src/app/editor/EffectCatalogViews.h ../src/app/editor/CatalogViews.h)
target_include_directories(tst_searchindex PRIVATE ../src)
target_link_libraries(tst_searchindex PRIVATE Qt6::Test Qt6::Core)
target_compile_definitions(tst_searchindex PRIVATE DRIFT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME SearchIndex COMMAND tst_searchindex)

qt_add_executable(tst_tracking tst_tracking.cpp ../src/engine/tracking/MotionTracking.cpp)
target_include_directories(tst_tracking PRIVATE ../src)
target_link_libraries(tst_tracking PRIVATE Qt6::Test Qt6::Core Qt6::Gui)
add_test(NAME Tracking COMMAND tst_tracking)

qt_add_executable(tst_generators tst_generators.cpp)
target_include_directories(tst_generators PRIVATE ../src)
target_link_libraries(tst_generators PRIVATE Qt6::Test Qt6::Gui driftengine driftcore driftprocedural)
if(DRIFT_WITH_SKIA)
    target_link_libraries(tst_generators PRIVATE Skia::Skia)
    target_compile_definitions(tst_generators PRIVATE DRIFT_WITH_SKIA)
endif()
add_test(NAME Generators COMMAND tst_generators)

qt_add_executable(tst_procedural tst_procedural.cpp)
target_include_directories(tst_procedural PRIVATE ../src)
target_link_libraries(tst_procedural PRIVATE Qt6::Test driftprocedural)
if(DRIFT_SYSTEM_LUA)
    target_compile_definitions(tst_procedural PRIVATE DRIFT_SYSTEM_LUA=1)
endif()
add_test(NAME Procedural COMMAND tst_procedural)

qt_add_executable(tst_proceduralpackages tst_proceduralpackages.cpp)
target_include_directories(tst_proceduralpackages PRIVATE ../src)
target_link_libraries(tst_proceduralpackages PRIVATE Qt6::Test driftengine driftcore)
add_test(NAME ProceduralPackages COMMAND tst_proceduralpackages)

qt_add_executable(tst_animationpackage tst_animationpackage.cpp)
target_include_directories(tst_animationpackage PRIVATE ../src)
target_link_libraries(tst_animationpackage PRIVATE Qt6::Test driftengine driftcore)
target_compile_definitions(tst_animationpackage PRIVATE
    DRIFT_TEST_ANIMATIONS_DIR="${CMAKE_SOURCE_DIR}/animations")
add_test(NAME AnimationPackage COMMAND tst_animationpackage)

qt_add_executable(tst_forgedraft tst_forgedraft.cpp
    ../src/app/forge/ForgeDraft.cpp
    ../src/app/forge/ForgePreview.cpp)
target_include_directories(tst_forgedraft PRIVATE ../src)
target_link_libraries(tst_forgedraft PRIVATE Qt6::Test driftengine driftcore)
add_test(NAME ForgeDraft COMMAND tst_forgedraft)

qt_add_executable(tst_forgedoc tst_forgedoc.cpp)
target_include_directories(tst_forgedoc PRIVATE ../src)
target_link_libraries(tst_forgedoc PRIVATE Qt6::Test driftforge)
target_compile_definitions(tst_forgedoc PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME ForgeDoc COMMAND tst_forgedoc)

qt_add_executable(tst_nodegraphmodels tst_nodegraphmodels.cpp
    ../src/ui/nodes/NodeListModel.cpp
    ../src/ui/nodes/EdgeListModel.cpp
    ../src/ui/nodes/NodeGraphController.cpp)
target_include_directories(tst_nodegraphmodels PRIVATE ../src)
target_link_libraries(tst_nodegraphmodels PRIVATE Qt6::Test Qt6::Core Qt6::Qml)
add_test(NAME NodeGraphModels COMMAND tst_nodegraphmodels)

qt_add_executable(tst_forgecompiler tst_forgecompiler.cpp)
target_include_directories(tst_forgecompiler PRIVATE ../src)
target_link_libraries(tst_forgecompiler PRIVATE Qt6::Test driftforge)
target_compile_definitions(tst_forgecompiler PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME ForgeCompiler COMMAND tst_forgecompiler)

qt_add_executable(tst_forgeexport tst_forgeexport.cpp)
target_include_directories(tst_forgeexport PRIVATE ../src)
target_link_libraries(tst_forgeexport PRIVATE Qt6::Test driftforge)
target_compile_definitions(tst_forgeexport PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME ForgeExport COMMAND tst_forgeexport)

qt_add_executable(tst_audioforge tst_audioforge.cpp)
target_include_directories(tst_audioforge PRIVATE ../src)
target_link_libraries(tst_audioforge PRIVATE Qt6::Test driftforge)
target_compile_definitions(tst_audioforge PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME AudioForge COMMAND tst_audioforge)

qt_add_executable(tst_forgegraphmapping tst_forgegraphmapping.cpp
    ../src/app/forge/ForgeGraphMapping.cpp
    ../src/ui/nodes/NodeListModel.cpp
    ../src/ui/nodes/EdgeListModel.cpp
    ../src/ui/nodes/NodeGraphController.cpp)
target_include_directories(tst_forgegraphmapping PRIVATE ../src)
target_link_libraries(tst_forgegraphmapping PRIVATE Qt6::Test Qt6::Gui Qt6::Qml driftforge)
add_test(NAME ForgeGraphMapping COMMAND tst_forgegraphmapping)

qt_add_executable(tst_audioforgemapping tst_audioforgemapping.cpp
    ../src/app/forge/audio/RackGraphMapping.cpp
    ../src/ui/nodes/NodeListModel.cpp
    ../src/ui/nodes/EdgeListModel.cpp
    ../src/ui/nodes/NodeGraphController.cpp)
target_include_directories(tst_audioforgemapping PRIVATE ../src)
target_link_libraries(tst_audioforgemapping PRIVATE Qt6::Test Qt6::Gui Qt6::Qml driftforge)
target_compile_definitions(tst_audioforgemapping PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME AudioForgeMapping COMMAND tst_audioforgemapping)

qt_add_executable(tst_transform3d tst_transform3d.cpp)
target_include_directories(tst_transform3d PRIVATE ../src)
target_link_libraries(tst_transform3d PRIVATE Qt6::Test Qt6::Gui driftengine driftcore)
add_test(NAME Transform3d COMMAND tst_transform3d)

qt_add_executable(tst_crashreport
    tst_crashreport.cpp
    ../src/app/crash/CrashBundle.cpp
    ../src/app/crash/CrashMeta.cpp
    ../src/app/crash/CrashReason.cpp
    ../src/app/crash/CrashStore.cpp
    ../src/app/crash/LogScrubber.cpp)
target_include_directories(tst_crashreport PRIVATE ../src)
target_link_libraries(tst_crashreport PRIVATE Qt6::Test Qt6::Core driftcore ${DRIFT_ZSTD_TARGET})
add_test(NAME CrashReport COMMAND tst_crashreport)

if(UNIX AND NOT ANDROID AND NOT EMSCRIPTEN)
    qt_add_executable(tst_crashhandler_posix
        tst_crashhandler_posix.cpp
        ../src/app/platform/CrashHandler_posix.cpp)
    target_include_directories(tst_crashhandler_posix PRIVATE ../src)
    target_link_libraries(tst_crashhandler_posix PRIVATE Qt6::Test Qt6::Core)
    add_test(NAME CrashHandlerPosix COMMAND tst_crashhandler_posix)
endif()

# MSVC caps an object file at 65,535 sections and the big test translation units reach it: every
# QStringLiteral is its own COMDAT, and the MCP tests hold thousands. Over the cap the compiler
# stops with "fatal error C1128: number of sections exceeded object file format limit", so no
# further test can be added to these files without /bigobj. The flag only widens a field in the
# object header — the linker output is unchanged — and GCC and Clang have no such limit.
if(MSVC)
    foreach(target tst_mcp tst_engine tst_editorstate tst_core)
        target_compile_options(${target} PRIVATE /bigobj)
    endforeach()
endif()

# The command bar's prompt builder and retriever are checked against fixtures generated by the Python
# that produced the model's training data (cactus-research/scripts/make_cpp_fixtures.py). Linked
# against driftapp for the live McpCatalog comparison.
qt_add_executable(tst_commandbar tst_commandbar.cpp)
target_include_directories(tst_commandbar PRIVATE ../src)
target_link_libraries(tst_commandbar PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network driftapp driftcore driftengine)
target_compile_definitions(tst_commandbar PRIVATE DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data" DRIFT_VERSION="${PROJECT_VERSION}")
add_test(NAME CommandBar COMMAND tst_commandbar)

qt_add_executable(tst_controlsurfaces tst_controlsurfaces.cpp)
target_include_directories(tst_controlsurfaces PRIVATE ../src)
target_link_libraries(tst_controlsurfaces PRIVATE Qt6::Test Qt6::Core driftsurfaces)
add_test(NAME ControlSurfaces COMMAND tst_controlsurfaces)

qt_add_executable(tst_midisurfaces tst_midisurfaces.cpp)
target_include_directories(tst_midisurfaces PRIVATE ../src)
target_link_libraries(tst_midisurfaces PRIVATE Qt6::Test Qt6::Core driftsurfaces)
add_test(NAME MidiSurfaces COMMAND tst_midisurfaces)

qt_add_executable(tst_osc tst_osc.cpp)
target_include_directories(tst_osc PRIVATE ../src)
target_link_libraries(tst_osc PRIVATE Qt6::Test Qt6::Core Qt6::Network driftsurfaces)
add_test(NAME Osc COMMAND tst_osc)

qt_add_executable(tst_remote tst_remote.cpp)
target_include_directories(tst_remote PRIVATE ../src)
target_link_libraries(tst_remote PRIVATE Qt6::Test Qt6::Core Qt6::Network driftsurfaces)
add_test(NAME Remote COMMAND tst_remote)

qt_add_executable(tst_projectfolder tst_projectfolder.cpp)
target_include_directories(tst_projectfolder PRIVATE ../src)
target_link_libraries(tst_projectfolder PRIVATE Qt6::Test driftcore driftengine)
target_compile_definitions(tst_projectfolder PRIVATE DRIFT_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
add_test(NAME ProjectFolder COMMAND tst_projectfolder)

if(NOT ANDROID AND NOT EMSCRIPTEN)
    # The extra sources are what driftapp's MCP and marketplace objects need once RenderTask pulls them in.
    qt_add_executable(tst_farm
        tst_farm.cpp
        ../src/app/online/addons/AddonManager.cpp
        ../src/app/mcp/protocol/McpProtocol.cpp
        ../src/ui/theme/ThemeManager.cpp
        ${DRIFT_THEME_TOKEN_SOURCES}
        ../src/app/online/marketplace/MarketSourceBrowser.cpp
        ../src/app/online/marketplace/MarketTransport.cpp
        ../src/app/online/market/MarketIdentity.cpp
    )
    target_include_directories(tst_farm PRIVATE ../src)
    target_link_libraries(tst_farm PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network driftapp driftcore driftengine)
    target_compile_definitions(tst_farm PRIVATE DRIFT_VERSION="${PROJECT_VERSION}")
    add_test(NAME Farm COMMAND tst_farm)
endif()

if(DRIFT_FUZZ)
    add_subdirectory(fuzz)
endif()

drift_directory_warnings()
